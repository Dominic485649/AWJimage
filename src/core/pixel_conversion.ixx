module;
#include "../compat/stdlib_compat.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include "spline36_resample.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <avif/avif.h>
#include <lcms2.h>
#include <avif/internal.h>
#include <libplacebo/colorspace.h>
#include "hdr_cost.h"
#include "parallel_rows.h"

export module awj.pixel_conversion;

import awj.config;
import awj.decoder_common;
import awj.encoding_defaults;
import awj.hdr_tonemap;
import awj.image;
import awj.resource_planner;

export namespace awj {

struct GeometryTransformDiagnostics {
  int workers{};
  std::uint64_t scratch_bytes{};
  std::uint64_t working_set_bytes{}; // 包含调用方仍持有的存储，不是实测 RSS。
};

struct PixelConversionRequest {
  PixelFormat format{PixelFormat::rgba};
  int bit_depth{8};
  int matrix_coefficients{6};
  int color_range{1};
  bool preserve_alpha{true};
  // Transfer used by SharpYUV's filter only. This does not request tone mapping.
  std::optional<int> sharp_yuv_transfer{};
  bool grid_conversion{};
  bool tone_map_to_sdr{};
  std::optional<int> color_primaries{};
  std::optional<int> transfer_characteristics{};
};

bool is_yuv_format(PixelFormat format) noexcept {
  return format == PixelFormat::yuv444 || format == PixelFormat::yuv422 ||
         format == PixelFormat::yuv420 || format == PixelFormat::gray;
}

bool pixels_match(const ImageBuffer& image, const PixelConversionRequest& request) noexcept {
  return image.pixel_format == request.format && image.bit_depth == request.bit_depth &&
      image.sample_representation == SampleRepresentation::unorm && !request.tone_map_to_sdr && !image.geometry &&
      image.alpha_mode != AlphaMode::premultiplied &&
      (request.preserve_alpha || image.alpha_mode == AlphaMode::none) &&
      (!request.color_primaries || (image.source_info && image.source_info->color_primaries == request.color_primaries)) &&
      (!request.transfer_characteristics || (image.source_info && image.source_info->transfer_characteristics == request.transfer_characteristics)) &&
      (!is_yuv_format(request.format) || (image.source_info &&
       image.source_info->matrix_coefficients.value_or(6) == request.matrix_coefficients &&
       image.source_info->color_range.value_or(1) == request.color_range));
}

namespace pixel_detail {

bool sharp_yuv_transfer_supported(int tc) noexcept {
  // libavif maps unspecified (2) to sRGB. libsharpyuv rejects reserved CICP codes.
  return tc == 1 || tc == 2 || (tc >= 4 && tc <= 18);
}

inline constexpr std::size_t grid_band_rows = 64;
inline constexpr std::size_t sharp_overlap = 8; // Four iterations, one chroma row per side.

// SharpYUV decides when to stop iterating across its whole input. Use the
// same windows even when the disk writer requests smaller slices.
avifResult sharp_yuv_bands(const ImageBuffer& source, avifRGBImage rgb, avifImage& dst,
                           std::size_t first, std::size_t band_rows, awj::compat::stop_token stop) {
  const auto end = first + dst.height;
  auto* pixels = rgb.pixels - first * rgb.rowBytes;
  for (auto y = first - first % band_rows; y < end; y += band_rows) {
    if (stop.stop_requested()) break;
    const auto top = y > sharp_overlap ? y - sharp_overlap : 0;
    const auto bottom = std::min<std::size_t>(source.height, y + band_rows + sharp_overlap);
    avifImage part{};
    part.width = dst.width;
    part.height = rgb.height = static_cast<std::uint32_t>(bottom - top);
    part.depth = dst.depth;
    part.yuvFormat = dst.yuvFormat;
    part.yuvRange = dst.yuvRange;
    part.colorPrimaries = dst.colorPrimaries;
    part.transferCharacteristics = dst.transferCharacteristics;
    part.matrixCoefficients = dst.matrixCoefficients;
    rgb.pixels = pixels + top * rgb.rowBytes;
    const auto status = avifImageRGBToYUV(&part, &rgb);
    if (status == AVIF_RESULT_OK) {
      const auto begin = std::max(y, first);
      const auto limit = std::min(y + band_rows, end);
      for (int c = AVIF_CHAN_Y; c <= AVIF_CHAN_A; ++c) {
        auto* out = avifImagePlane(&dst, c);
        if (!out) continue;
        const auto step = c == AVIF_CHAN_U || c == AVIF_CHAN_V ? 2u : 1u;
        const auto stride = avifImagePlaneRowBytes(&dst, c);
        const auto* in = avifImagePlane(&part, c);
        for (auto row = begin; row < limit; row += step)
          std::memcpy(out + (row - first) / step * stride,
                      in + (row - top) / step * avifImagePlaneRowBytes(&part, c), stride);
      }
    }
    avifImageFreePlanes(&part, AVIF_PLANES_ALL);
    if (status != AVIF_RESULT_OK) return status;
  }
  return AVIF_RESULT_OK;
}

// 几何准入与常规内存估算共用；bytes 为空时仍计入借用存储。
// 平面同时拥有及借用存储时保守计入两者，因为 lease 可能对应另一块分配。
std::uint64_t resident_image_bytes(const ImageBuffer& image) noexcept {
  auto bytes = hdr_cost::add(hdr_cost::multiply(image.planes.capacity(), sizeof(ImagePlane)),
      hdr_cost::multiply(image.metadata.capacity(), sizeof(MetadataBlock)));
  for (const auto& plane : image.planes) {
    bytes = hdr_cost::add(bytes, plane.bytes.capacity());
    bytes = hdr_cost::add(bytes, plane.borrowed.size());
  }
  for (const auto& block : image.metadata) bytes = hdr_cost::add(bytes, block.bytes.capacity());
  if (image.source_info) bytes = hdr_cost::add(bytes, hdr_cost::add(image.source_info->color_metadata_source.capacity(), 1));
  return bytes;
}

std::uint64_t geometry_resident_bytes(const ImageBuffer& image, std::uint64_t output_bytes) noexcept {
  auto bytes = hdr_cost::add(resident_image_bytes(image), hdr_cost::add(output_bytes, sizeof(ImagePlane)));
  bytes = hdr_cost::add(bytes, hdr_cost::multiply(image.metadata.size(), sizeof(MetadataBlock)));
  for (const auto& block : image.metadata) bytes = hdr_cost::add(bytes, block.bytes.capacity());
  if (image.source_info) bytes = hdr_cost::add(bytes, hdr_cost::add(image.source_info->color_metadata_source.capacity(), 1));
  return bytes;
}

int geometry_worker_budget(const ResourcePlan& resources) noexcept {
  return per_file_thread_budget(resources);
}

parallel_rows_detail::RunOptions row_options(const ResourcePlan& resources,
                                             std::uint64_t resident) noexcept {
  auto limit = resource_memory_budget(resources);
  if (resources.memory_reservation_bytes) limit = std::min(limit, resources.memory_reservation_bytes);
  if (encoding_defaults::memory_limits_unlocked()) limit = UINT64_MAX;
  return {.worker_budget = per_file_thread_budget(resources),
      .scratch_limit_bytes = resident < limit ? limit - resident : 0};
}

avifPixelFormat avif_format(PixelFormat format) noexcept {
  switch (format) {
    case PixelFormat::yuv444: return AVIF_PIXEL_FORMAT_YUV444;
    case PixelFormat::yuv422: return AVIF_PIXEL_FORMAT_YUV422;
    case PixelFormat::yuv420: return AVIF_PIXEL_FORMAT_YUV420;
    case PixelFormat::gray: return AVIF_PIXEL_FORMAT_YUV400;
    default: return AVIF_PIXEL_FORMAT_NONE;
  }
}

std::array<std::size_t, 2> subsampling(PixelFormat format) noexcept {
  return {format == PixelFormat::yuv420 || format == PixelFormat::yuv422 ? 2u : 1u,
          format == PixelFormat::yuv420 ? 2u : 1u};
}

std::array<std::size_t, 2> plane_size(const ImageBuffer& image, std::size_t channel) noexcept {
  const auto storage = image_storage_dimensions(image);
  if (channel == 0 || channel == 3 || !is_yuv_format(image.pixel_format))
    return storage;
  const auto factor = subsampling(image.pixel_format);
  return {(storage[0] + factor[0] - 1) / factor[0],
          (storage[1] + factor[1] - 1) / factor[1]};
}

std::uint64_t destination_pixel_bytes(std::size_t width, std::size_t height,
    const PixelConversionRequest& request, AlphaMode source_alpha) noexcept {
  const auto pixels = hdr_cost::multiply(width, height);
  const auto sample_bytes = request.bit_depth > 8 ? 2u : 1u;
  if (request.format == PixelFormat::rgba) return hdr_cost::multiply(pixels, 4 * sample_bytes);
  if (!is_yuv_format(request.format)) return UINT64_MAX;
  auto samples = pixels;
  if (request.format != PixelFormat::gray) {
    const auto factor = subsampling(request.format);
    // Overflow-safe ceil division, including odd dimensions.
    const auto chroma_width = width / factor[0] + (width % factor[0] != 0);
    const auto chroma_height = height / factor[1] + (height % factor[1] != 0);
    samples = hdr_cost::add(samples, hdr_cost::multiply(hdr_cost::multiply(chroma_width, chroma_height), 2));
  }
  if (request.preserve_alpha && source_alpha != AlphaMode::none) samples = hdr_cost::add(samples, pixels);
  return hdr_cost::multiply(samples, sample_bytes);
}

std::uint64_t grid_filter_bytes(const ImageBuffer& source, const PixelConversionRequest& request) noexcept {
  if (request.format != PixelFormat::yuv420 || !request.sharp_yuv_transfer ||
      !sharp_yuv_transfer_supported(*request.sharp_yuv_transfer) || source.geometry ||
      source.pixel_format != PixelFormat::rgba || source.alpha_mode == AlphaMode::premultiplied ||
      source.sample_representation != SampleRepresentation::unorm) return 0;
  // libsharpyuv keeps two luma and two RGB residual buffers, plus row scratch.
  const auto rows = std::min<std::size_t>(source.height, grid_band_rows + 2 * sharp_overlap);
  const auto scratch = hdr_cost::multiply(source.width + source.width % 2, 7 * (rows + rows % 2) + 19);
  return hdr_cost::add(scratch, destination_pixel_bytes(source.width, rows, request, source.alpha_mode));
}

awj::compat::expected<void, std::string> validate(const ImageBuffer& image) {
  if (image.width == 0 || image.height == 0 || image.planes.empty() ||
      image.width > UINT32_MAX || image.height > UINT32_MAX || !valid_image_geometry(image) ||
      (image.bit_depth != 8 && image.bit_depth != 10 && image.bit_depth != 12 && image.bit_depth != 16))
    return awj::compat::unexpected{"像素转换输入尺寸或位深无效。"};
  if (image.sample_representation == SampleRepresentation::ieee_half_float &&
      (image.pixel_format != PixelFormat::rgba || image.bit_depth != 16))
    return awj::compat::unexpected{"浮点像素转换需要 16-bit RGBA。"};
  const bool yuv = is_yuv_format(image.pixel_format);
  if (!yuv && image.pixel_format != PixelFormat::rgba && image.pixel_format != PixelFormat::rgb)
    return awj::compat::unexpected{"像素转换输入布局不受支持。"};
  const auto channels = image.pixel_format == PixelFormat::rgb ? 3u : 4u;
  const auto count = yuv ? (image.alpha_mode == AlphaMode::none ? 3u : 4u) : 1u;
  if (image.planes.size() < count) return awj::compat::unexpected{"像素转换输入缺少平面。"};
  for (std::size_t c = 0; c < count; ++c) {
    if (image.pixel_format == PixelFormat::gray && (c == 1 || c == 2)) continue;
    const auto size = plane_size(image, c);
    const auto samples = yuv ? 1u : channels;
    const auto bytes = image.bit_depth > 8 ? 2u : 1u;
    if (size[0] > std::numeric_limits<std::size_t>::max() / samples / bytes)
      return awj::compat::unexpected{"像素转换平面宽度溢出。"};
    const auto& plane = image.planes[c];
    if (!plane.contains_rows(size[1], size[0] * samples * bytes))
      return awj::compat::unexpected{"像素转换输入平面尺寸无效。"};
  }
  return {};
}

float sample(const ImageBuffer& image, std::size_t channel, std::size_t x, std::size_t y) noexcept {
  const auto* row = image.planes[channel].read_bytes().data() + y * image.planes[channel].stride;
  if (image.bit_depth == 8) return static_cast<float>(std::to_integer<unsigned char>(row[x]));
  std::uint16_t value{};
  std::memcpy(&value, row + x * 2, 2);
  return static_cast<float>(value);
}

float chroma(const ImageBuffer& image, std::size_t channel, std::size_t x, std::size_t y) noexcept {
  const auto factors = subsampling(image.pixel_format);
  const auto size = plane_size(image, channel);
  const int location = image.source_info ? image.source_info->chroma_location.value_or(2) : 2;
  const bool left = location == 1 || location == 3 || location == 5;
  const float center_x = factors[0] == 1 || left ? 0.0F : 0.5F;
  const float center_y = factors[1] == 1 || location == 3 || location == 4 ? 0.0F
      : location == 5 || location == 6 ? 1.0F : 0.5F;
  const float fx = (static_cast<float>(x) - center_x) / static_cast<float>(factors[0]);
  const float fy = (static_cast<float>(y) - center_y) / static_cast<float>(factors[1]);
  const auto x0 = static_cast<std::ptrdiff_t>(std::floor(fx));
  const auto y0 = static_cast<std::ptrdiff_t>(std::floor(fy));
  const auto at = [&](std::ptrdiff_t px, std::ptrdiff_t py) {
    return sample(image, channel,
        static_cast<std::size_t>(std::clamp(px, std::ptrdiff_t{0}, static_cast<std::ptrdiff_t>(size[0] - 1))),
        static_cast<std::size_t>(std::clamp(py, std::ptrdiff_t{0}, static_cast<std::ptrdiff_t>(size[1] - 1))));
  };
  const float dx = fx - static_cast<float>(x0), dy = fy - static_cast<float>(y0);
  return std::lerp(std::lerp(at(x0, y0), at(x0 + 1, y0), dx),
                   std::lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), dx), dy);
}

avifImage description(const ImageBuffer& image) noexcept {
  avifImage result{};
  result.width = static_cast<std::uint32_t>(image.width);
  result.height = static_cast<std::uint32_t>(image.height);
  result.depth = static_cast<std::uint32_t>(image.bit_depth);
  result.yuvFormat = avif_format(image.pixel_format);
  result.yuvRange = image.source_info && image.source_info->color_range == 0 ? AVIF_RANGE_LIMITED : AVIF_RANGE_FULL;
  result.colorPrimaries = static_cast<avifColorPrimaries>(image.source_info ? image.source_info->color_primaries.value_or(2) : 2);
  result.matrixCoefficients = static_cast<avifMatrixCoefficients>(image.source_info ? image.source_info->matrix_coefficients.value_or(6) : 6);
  return result;
}

struct Reader {
  const ImageBuffer& image;
  avifYUVColorSpaceInfo color{};

  std::array<float, 4> operator()(std::size_t x, std::size_t y) const noexcept {
    const auto coordinate = image_sample_coordinates(image, x, y);
    x = coordinate[0]; y = coordinate[1];
    std::array<float, 4> rgba{0, 0, 0, 1};
    const float maximum = static_cast<float>((1u << image.bit_depth) - 1);
    if (!is_yuv_format(image.pixel_format)) {
      const auto channels = image.pixel_format == PixelFormat::rgb ? 3u : 4u;
      const auto* row = image.planes[0].read_bytes().data() + y * image.planes[0].stride;
      for (std::size_t c = 0; c < channels; ++c) {
        if (image.sample_representation == SampleRepresentation::ieee_half_float)
          rgba[c] = hdr::hdr_detail::read_sample(image, row, x * channels + c);
        else rgba[c] = sample(image, 0, x * channels + c, y) / maximum;
      }
    } else {
      const float luma = (sample(image, 0, x, y) - color.biasY) / color.rangeY;
      if (image.pixel_format == PixelFormat::gray) rgba[0] = rgba[1] = rgba[2] = luma;
      else if (image.source_info && image.source_info->matrix_coefficients == 0) {
        rgba[0] = chroma(image, 2, x, y) / maximum;
        rgba[1] = luma;
        rgba[2] = chroma(image, 1, x, y) / maximum;
      } else {
        const float u = (chroma(image, 1, x, y) - color.biasUV) / color.rangeUV;
        const float v = (chroma(image, 2, x, y) - color.biasUV) / color.rangeUV;
        if (image.source_info && image.source_info->matrix_coefficients == 8) {
          rgba[0] = luma - u + v; rgba[1] = luma + u; rgba[2] = luma - u - v;
        } else {
          rgba[0] = luma + 2 * (1 - color.kr) * v;
          rgba[2] = luma + 2 * (1 - color.kb) * u;
          rgba[1] = (luma - color.kr * rgba[0] - color.kb * rgba[2]) / color.kg;
        }
      }
      if (image.alpha_mode != AlphaMode::none) rgba[3] = sample(image, 3, x, y) / maximum;
    }
    if (image.alpha_mode == AlphaMode::none) rgba[3] = 1;
    if (image.alpha_mode == AlphaMode::premultiplied) {
      // Do not hide a non-finite source component behind transparent alpha.
      for (const auto value : rgba) if (!std::isfinite(value)) return rgba;
      for (std::size_t c = 0; c < 3; ++c) rgba[c] = rgba[3] > 0 ? rgba[c] / rgba[3] : 0;
    }
    return rgba;
  }
};

// 仅在要求真实颜色转换或物化FP16时启用；普通布局／位深转换不改变传递函数。
struct HdrMap {
  hdr::hdr_detail::SourceTransform source{};
  pl_matrix3x3 matrix{};
  pl_color_space output_space{};
  float (*to_linear)(float){};
  float (*from_linear)(float){};
  int primaries{9};
  int transfer{16};
  bool enabled{};
  bool source_hdr{};
  bool target_hdr{};

  awj::compat::expected<std::array<float, 4>, std::string> operator()(std::array<float, 4> rgba) const {
    for (float value : rgba) if (!std::isfinite(value)) return awj::compat::unexpected{"像素输入含非有限值。"};
    if (!enabled) return rgba;
    std::array<float, 3> rgb{rgba[0], rgba[1], rgba[2]};
    if (source_hdr) {
      auto nits = hdr::hdr_detail::linear_nits(rgb, source);
      if (!nits) return awj::compat::unexpected{nits.error()};
      rgb = *nits;
    } else for (auto& value : rgb) value = to_linear(value) * 203.0F;
    pl_matrix3x3_apply(&matrix, rgb.data());
    if (!hdr::hdr_detail::finite_rgb(rgb)) return awj::compat::unexpected{"颜色转换矩阵产生了非有限值。"};
    if (target_hdr && transfer == 18) {
      for (auto& value : rgb) value = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_NORM, std::max(value, 0.0F));
      // 锁定 libplacebo 的逆 HLG OOTF 在零亮度会产生 inf*0；使用黑点的连续极限。
      if (rgb[0] == 0.0F && rgb[1] == 0.0F && rgb[2] == 0.0F) rgb.fill(0.0F);
      else pl_color_delinearize(&output_space, rgb.data());
    } else for (auto& value : rgb) value = target_hdr
        ? pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, value) : from_linear(value / 203.0F);
    if (!hdr::hdr_detail::finite_rgb(rgb)) return awj::compat::unexpected{"目标传递函数产生了非有限值。"};
    std::copy(rgb.begin(), rgb.end(), rgba.begin());
    return rgba;
  }
};

awj::compat::expected<HdrMap, std::string> hdr_map(const Reader& reader,
    const PixelConversionRequest& request, awj::compat::stop_token stop) {
  if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
  HdrMap result{};
  const bool floating = reader.image.sample_representation == SampleRepresentation::ieee_half_float;
  const auto info = reader.image.source_info;
  const bool changed = (request.color_primaries && (!info || info->color_primaries != request.color_primaries)) ||
      (request.transfer_characteristics && (!info || info->transfer_characteristics != request.transfer_characteristics));
  if (!floating && !changed) return result;
  auto signal = hdr::has_explicit_hdr_signal(reader.image);
  if (!signal) return awj::compat::unexpected{signal.error()};
  result.source_hdr = *signal;
  const pl_raw_primaries* input = nullptr;
  if (*signal) {
    auto source = hdr::hdr_detail::make_source_transform(reader.image);
    if (!source) return awj::compat::unexpected{source.error()};
    result.source = *source;
    input = source->primaries;
  } else {
    if (!info || !info->color_primaries || !info->transfer_characteristics)
      return awj::compat::unexpected{"颜色转换缺少明确的源原色／传递函数，拒绝只重标标签。"};
    const int tc = *info->transfer_characteristics;
    if (!(tc == 1 || (tc >= 4 && tc <= 15) || tc == 17))
      return awj::compat::unexpected{"颜色转换不支持该 SDR 传递函数。"};
    result.to_linear = avifTransferCharacteristicsGetGammaToLinearFunction(static_cast<avifTransferCharacteristics>(tc));
    input = hdr::hdr_detail::primaries_from_cicp(*info->color_primaries);
  }
  result.primaries = request.color_primaries.value_or(floating ? 9 : info->color_primaries.value_or(0));
  result.transfer = request.transfer_characteristics.value_or(floating ? 16 : info->transfer_characteristics.value_or(0));
  const auto* output = hdr::hdr_detail::primaries_from_cicp(result.primaries);
  if (!input || !output) return awj::compat::unexpected{"颜色转换不支持该源／目标原色。"};
  result.target_hdr = result.transfer == 16 || result.transfer == 18;
  if (!result.target_hdr && *signal) return awj::compat::unexpected{"HDR 转 SDR 需要明确的 tone-map，不能仅覆盖传递函数。"};
  if (!result.target_hdr) {
    if (!(result.transfer == 1 || (result.transfer >= 4 && result.transfer <= 15) || result.transfer == 17))
      return awj::compat::unexpected{"颜色转换不支持该目标传递函数。"};
    result.from_linear = avifTransferCharacteristicsGetLinearToGammaFunction(static_cast<avifTransferCharacteristics>(result.transfer));
  }
  result.output_space.primaries = result.primaries == 9 ? PL_COLOR_PRIM_BT_2020
      : result.primaries == 12 ? PL_COLOR_PRIM_DISPLAY_P3 : PL_COLOR_PRIM_BT_709;
  result.output_space.transfer = PL_COLOR_TRC_HLG;
  result.output_space.hdr.max_luma = PL_COLOR_HLG_PEAK;
  result.enabled = true;
  result.matrix = pl_raw_primaries_equal(input, output)
      ? pl_matrix3x3{.m = {{1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}}}
      : pl_get_color_mapping_matrix(input, output, PL_INTENT_RELATIVE_COLORIMETRIC);
  if (!hdr::hdr_detail::finite_matrix(result.matrix)) return awj::compat::unexpected{"颜色矩阵包含非有限值。"};
  return result;
}

void write_sample(ImageBuffer& output, std::size_t c, std::size_t x, std::size_t y, float value) noexcept {
  auto* row = output.planes[c].bytes.data() + y * output.planes[c].stride;
  const float maximum = static_cast<float>((1u << output.bit_depth) - 1);
  const auto encoded = static_cast<std::uint16_t>(std::clamp(std::floor(value + 0.5F), 0.0F, maximum));
  if (output.bit_depth == 8) row[x] = std::byte{static_cast<unsigned char>(encoded)};
  else std::memcpy(row + x * 2, &encoded, 2);
}

} // namespace pixel_detail

std::array<std::size_t, 2> image_logical_dimensions(const ImageBuffer& image) noexcept {
  if (!image.geometry) return {image.width, image.height};
  const auto& g = *image.geometry;
  return g.rotation % 2 ? std::array{g.crop_height, g.crop_width} : std::array{g.crop_width, g.crop_height};
}

struct GeometryScratchRequirements {
  std::uint64_t minimum_bytes{UINT64_MAX};
  std::uint64_t preferred_bytes{UINT64_MAX};
  std::uint64_t selected_bytes{UINT64_MAX};
  int workers{};
};

GeometryScratchRequirements geometry_scratch_requirements(std::size_t width, std::size_t height,
    std::size_t target_width, std::size_t target_height, int workers,
    std::uint64_t available = UINT64_MAX) noexcept {
  using namespace spline36_detail;
  if (!valid_axis(width, target_width) || !valid_axis(height, target_height)) return {};
  const auto minimum = hdr_cost::add(hdr_cost::add(axis_bytes(width, target_width), axis_bytes(height, target_height)),
      hdr_cost::add(shared_control_bytes, worker_bytes(width, target_width, 1, false)));
  const auto preferred = scratch_bytes(width, height, target_width, target_height, workers);
  const auto selected = make_plan(width, height, target_width, target_height, workers, available);
  // 最低需求超预算时仍向准入暴露真实数值，不用零计划隐藏不足，也不因可选满缓存而拒绝。
  return {minimum, preferred, selected.workers ? selected.bytes : minimum, selected.workers};
}

// 返回每文件计划，不得让 scratch 超过 ticket；只有必要增长才非阻塞地扩大已有预约。
// 未带 ticket 的直接调用先预约预算内合适的首选/最低计划。
awj::compat::expected<ResourcePlan, std::string> admit_image_geometry(const ImageBuffer& source,
    const ImageGeometryPlan& geometry, ResourcePlan resources,
    const std::function<bool(std::uint64_t)>& reserve = {}) {
  const auto workers = per_file_thread_budget(resources);
  const auto output = hdr_cost::multiply(hdr_cost::multiply(geometry.canvas_width, geometry.canvas_height),
      source.bit_depth > 8 ? 8u : 4u);
  const auto resident = hdr_cost::add(pixel_detail::geometry_resident_bytes(source, output), resources.geometry_retained_bytes);
  const auto logical = image_logical_dimensions(source);
  const auto scratch = geometry.resamples()
      ? geometry_scratch_requirements(logical[0], logical[1], geometry.content_width, geometry.content_height, workers)
      : GeometryScratchRequirements{0, 0, 0, 1};
  const auto minimum = hdr_cost::add(resident, scratch.minimum_bytes);
  if (minimum == UINT64_MAX) return awj::compat::unexpected{"Spline36 工作集尺寸溢出。"};
  const bool limited = !encoding_defaults::current_memory_policy().unrestricted_memory && resources.memory_limit_bytes;
  auto budget = limited ? resource_memory_budget(resources) : UINT64_MAX;
  const auto ceiling = limited && reserve ? resources.memory_limit_bytes : budget;
  if (minimum > ceiling) return awj::compat::unexpected{"Spline36 必要工作区超过内存预算。"};
  if (limited && reserve && (!resources.memory_reservation_bytes || minimum > budget)) {
    auto requested = minimum;
    if (!resources.memory_reservation_bytes && geometry.resamples()) {
      const auto selected = geometry_scratch_requirements(logical[0], logical[1], geometry.content_width,
          geometry.content_height, workers, ceiling - resident);
      requested = hdr_cost::add(resident, selected.selected_bytes);
    }
    if (!reserve(requested)) {
      if (requested == minimum || !reserve(minimum))
        return awj::compat::unexpected{"Spline36 必要工作区无法取得预约；未持有像素阻塞等待。"};
      requested = minimum;
    }
    budget = requested;
  }
  if (minimum > budget) return awj::compat::unexpected{"Spline36 必要工作区超过持有预约。"};
  // 将字节计划归一为本文件之前，先保留原始 global/files CPU 配额。
  resources.encoder_threads_per_file = workers;
  resources.file_parallelism = 1;
  resources.memory_limit_bytes = limited ? budget : 0;
  resources.memory_reservation_bytes = 0;
  return resources;
}

awj::compat::expected<void, std::string> validate_image_pixels(const ImageBuffer& image) {
  return pixel_detail::validate(image);
}

std::uint16_t geometry_binary16(float value) noexcept {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  const auto sign = static_cast<std::uint16_t>((bits >> 16) & 0x8000);
  const int exponent = static_cast<int>((bits >> 23) & 255) - 127 + 15;
  auto mantissa = bits & 0x7fffff;
  if (exponent <= 0) {
    if (exponent < -10) return sign;
    mantissa |= 0x800000;
    const auto shift = static_cast<unsigned>(14 - exponent);
    const auto rounded = (mantissa + ((1u << (shift - 1)) - 1) + ((mantissa >> shift) & 1)) >> shift;
    return static_cast<std::uint16_t>(sign | rounded);
  }
  const auto rounded = (mantissa + 0xfff + ((mantissa >> 13) & 1)) >> 13;
  return static_cast<std::uint16_t>(sign | ((static_cast<unsigned>(exponent) << 10) + rounded));
}

awj::compat::expected<ImageBuffer, std::string> apply_image_geometry(const ImageBuffer& source,
    const ImageGeometryPlan& plan, bool keep_alpha, awj::compat::stop_token stop = {}, const ResourcePlan& resources = {},
    GeometryTransformDiagnostics* diagnostics = nullptr) {
  if (diagnostics) *diagnostics = {};
  GeometryTransformDiagnostics completed;
  try {
    if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
    // 调用线程只捕获一次；新 worker 继承该精确策略，不重新解析默认值或恢复过时的有限预算。
    const auto policy = encoding_defaults::current_memory_policy();
    if (auto valid = pixel_detail::validate(source); !valid) return awj::compat::unexpected{valid.error()};
    const auto logical = image_logical_dimensions(source);
    if (logical[0] != plan.source_width || logical[1] != plan.source_height ||
        !plan.content_width || !plan.content_height || !plan.canvas_width || !plan.canvas_height ||
        plan.canvas_width > UINT32_MAX || plan.canvas_height > UINT32_MAX ||
        plan.content_width > plan.canvas_width || plan.content_height > plan.canvas_height ||
        plan.offset_x > plan.canvas_width - plan.content_width || plan.offset_y > plan.canvas_height - plan.content_height)
      return awj::compat::unexpected{"Spline36 几何计划无效。"};
    const auto sample_bytes = source.bit_depth > 8 ? 2u : 1u;
    if (plan.canvas_width > SIZE_MAX / 4 / sample_bytes) return awj::compat::unexpected{"目标画布宽度溢出。"};
    const auto stride = plan.canvas_width * 4 * sample_bytes;
    auto count = decoder_common::checked_image_bytes(stride, plan.canvas_height, "Spline36");
    if (!count) return awj::compat::unexpected{count.error()};
    auto needed = hdr_cost::add(pixel_detail::geometry_resident_bytes(source, *count), resources.geometry_retained_bytes);
    const bool limited = !policy.unrestricted_memory && resources.memory_limit_bytes != 0;
    const auto budget = resource_memory_budget(resources);
    if (needed == UINT64_MAX || (limited && needed > budget)) return awj::compat::unexpected{"Spline36 工作区超过内存预算。"};
    const auto workers = pixel_detail::geometry_worker_budget(resources);
    auto available = (limited ? budget : UINT64_MAX) - needed;
    if (plan.resamples() && !spline36_detail::make_plan(logical[0], logical[1], plan.content_width,
        plan.content_height, workers, available).workers)
      return awj::compat::unexpected{"Spline36 必要工作区超过内存预算。"};
    auto bytes = decoder_common::make_byte_buffer(*count, "Spline36");
    if (!bytes) return awj::compat::unexpected{bytes.error()};
    needed = hdr_cost::add(pixel_detail::geometry_resident_bytes(source, bytes->capacity()), resources.geometry_retained_bytes);
    if (needed == UINT64_MAX || (limited && needed > budget)) return awj::compat::unexpected{"Spline36 工作区超过内存预算。"};
    available = (limited ? budget : UINT64_MAX) - needed;
    const bool alpha = keep_alpha && (source.alpha_mode != AlphaMode::none || plan.pads());
    const bool floating = source.sample_representation == SampleRepresentation::ieee_half_float;
    const auto opaque = floating ? std::uint16_t{0x3c00} : static_cast<std::uint16_t>((1u << source.bit_depth) - 1);
    if (!alpha) for (std::size_t y = 0; y < plan.canvas_height; ++y) {
      if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
      for (std::size_t x = 0; x < plan.canvas_width; ++x) {
        auto* a = bytes->data() + y * stride + (x * 4 + 3) * sample_bytes;
        if (sample_bytes == 1) *a = std::byte{255}; else std::memcpy(a, &opaque, 2);
      }
    }
    pixel_detail::Reader reader{source};
    if (is_yuv_format(source.pixel_format)) {
      const auto view = pixel_detail::description(source);
      if (!avifGetYUVColorSpaceInfo(&view, &reader.color)) return awj::compat::unexpected{"Spline36 源 YUV 色彩矩阵不受支持。"};
    }
    const auto write = [&](std::size_t x, std::size_t y, std::array<double, 4> rgba) -> awj::compat::expected<void, std::string> {
      auto* row = bytes->data() + (y + plan.offset_y) * stride;
      for (std::size_t c = 0; c < 4; ++c) {
        auto value = c == 3 ? (alpha ? rgba[3] : 1.0) : rgba[c] * (keep_alpha ? 1.0 : rgba[3]);
        if (!std::isfinite(value) || (floating && std::abs(value) > 65504))
          return awj::compat::unexpected{"Spline36 输出像素无法表示。"};
        const auto sample = (x + plan.offset_x) * 4 + c;
        if (floating) {
          const auto encoded = geometry_binary16(static_cast<float>(value));
          std::memcpy(row + sample * 2, &encoded, 2);
        } else {
          value = std::clamp(value, 0.0, 1.0);
          const auto encoded = static_cast<std::uint16_t>(std::floor(value * opaque + 0.5));
          if (sample_bytes == 1) row[sample] = std::byte{static_cast<unsigned char>(encoded)};
          else std::memcpy(row + sample * 2, &encoded, 2);
        }
      }
      return {};
    };
    if (plan.resamples()) {
      spline36_detail::FilterDiagnostics filtered_diagnostics;
      auto filtered = spline36_detail::filter(logical[0], logical[1], plan.content_width, plan.content_height,
          [&](std::size_t x, std::size_t y) { return reader(x, y); }, write, stop,
          {.worker_budget = workers, .scratch_limit_bytes = available, .policy = policy}, &filtered_diagnostics);
      if (!filtered) return awj::compat::unexpected{filtered.error()};
      completed = {filtered_diagnostics.workers, filtered_diagnostics.scratch_bytes};
    } else if (!source.geometry && source.pixel_format == PixelFormat::rgba &&
        source.alpha_mode != AlphaMode::premultiplied && (keep_alpha || source.alpha_mode == AlphaMode::none) &&
        !(alpha && source.alpha_mode == AlphaMode::none)) {
      for (std::size_t y = 0; y < logical[1]; ++y) {
        if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
        std::memcpy(bytes->data() + (y + plan.offset_y) * stride + plan.offset_x * 4 * sample_bytes,
            source.planes[0].read_bytes().data() + y * source.planes[0].stride, logical[0] * 4 * sample_bytes);
      }
    } else for (std::size_t y = 0; y < logical[1]; ++y) {
      if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
      for (std::size_t x = 0; x < logical[0]; ++x) {
        const auto rgba = reader(x, y);
        if (auto result = write(x, y, {rgba[0], rgba[1], rgba[2], rgba[3]}); !result)
          return awj::compat::unexpected{result.error()};
      }
    }
    ImageBuffer output{.width = plan.canvas_width, .height = plan.canvas_height, .pixel_format = PixelFormat::rgba,
        .alpha_mode = alpha ? AlphaMode::straight : AlphaMode::none, .bit_depth = source.bit_depth,
        .sample_representation = source.sample_representation, .source_info = source.source_info,
        .significant_bits = plan.resamples() ? std::nullopt : source.significant_bits, .metadata = source.metadata};
    if (output.source_info) { output.source_info->matrix_coefficients = 0; output.source_info->color_range = 1; }
    output.planes.push_back({.bytes = std::move(*bytes), .stride = stride});
    if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
    if (!plan.resamples()) completed.workers = plan.changes() || source.geometry ? 1 : 0;
    completed.working_set_bytes = hdr_cost::add(needed, completed.scratch_bytes);
    if (diagnostics) *diagnostics = completed;
    return output;
  } catch (const std::bad_alloc&) { return awj::compat::unexpected{"Spline36 工作区内存不足。"}; }
    catch (const std::length_error&) { return awj::compat::unexpected{"Spline36 工作区超过限制。"}; }
    catch (const std::exception&) { return awj::compat::unexpected{"Spline36 几何处理失败。"}; }
}

awj::compat::expected<ImageBuffer, std::string> resize_native_pixels(
    const ImageBuffer& source, std::size_t width, std::size_t height, awj::compat::stop_token stop = {},
    const ResourcePlan& resources = {}, GeometryTransformDiagnostics* diagnostics = nullptr) {
  const auto logical = image_logical_dimensions(source);
  const ImageGeometryPlan plan{.source_width = logical[0], .source_height = logical[1],
      .content_width = width, .content_height = height, .canvas_width = width, .canvas_height = height};
  return apply_image_geometry(source, plan, true, stop, resources, diagnostics);
}

awj::compat::expected<avifImage, std::string> yuv_plane_view(const ImageBuffer& image) {
  if (image.geometry) return awj::compat::unexpected{"原生 YUV 视图需要先应用几何变换。"};
  if (!is_yuv_format(image.pixel_format)) return awj::compat::unexpected{"需要原生 YUV 平面。"};
  if (auto valid = pixel_detail::validate(image); !valid) return awj::compat::unexpected{valid.error()};
  if (image.width > UINT32_MAX || image.height > UINT32_MAX) return awj::compat::unexpected{"YUV 尺寸超过 API 限制。"};
  auto view = pixel_detail::description(image);
  for (std::size_t c = 0; c < image.planes.size() && c < 4; ++c) {
    if (image.planes[c].stride > UINT32_MAX) return awj::compat::unexpected{"YUV stride 超过 API 限制。"};
    auto* data = reinterpret_cast<std::uint8_t*>(const_cast<std::byte*>(image.planes[c].read_bytes().data()));
    if (c == 3) { view.alphaPlane = data; view.alphaRowBytes = static_cast<std::uint32_t>(image.planes[c].stride); }
    else { view.yuvPlanes[c] = image.planes[c].read_bytes().empty() ? nullptr : data; view.yuvRowBytes[c] = static_cast<std::uint32_t>(image.planes[c].stride); }
  }
  view.alphaPremultiplied = image.alpha_mode == AlphaMode::premultiplied ? AVIF_TRUE : AVIF_FALSE;
  return view;
}

awj::compat::expected<ImageBuffer, std::string> copy_yuv_pixels(const avifImage& source,
    awj::compat::stop_token stop = {}, const ResourcePlan& resources = {}) {
  try {
    if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
    PixelFormat format = source.yuvFormat == AVIF_PIXEL_FORMAT_YUV444 ? PixelFormat::yuv444
        : source.yuvFormat == AVIF_PIXEL_FORMAT_YUV422 ? PixelFormat::yuv422
        : source.yuvFormat == AVIF_PIXEL_FORMAT_YUV420 ? PixelFormat::yuv420 : PixelFormat::gray;
    ImageBuffer output{.width = source.width, .height = source.height, .pixel_format = format,
        .alpha_mode = source.alphaPlane ? (source.alphaPremultiplied ? AlphaMode::premultiplied : AlphaMode::straight) : AlphaMode::none,
        .bit_depth = static_cast<int>(source.depth), .source_info = ImageSourceInfo{
            .pixel_format = format, .bit_depth = static_cast<int>(source.depth),
            .color_primaries = static_cast<int>(source.colorPrimaries),
            .transfer_characteristics = static_cast<int>(source.transferCharacteristics),
            .matrix_coefficients = static_cast<int>(source.matrixCoefficients), .color_range = source.yuvRange == AVIF_RANGE_FULL ? 1 : 0}};
    output.planes.resize(source.alphaPlane ? 4 : 3);
    std::uint64_t source_bytes{};
    for (std::size_t c = 0; c < output.planes.size(); ++c) {
      if (format == PixelFormat::gray && (c == 1 || c == 2)) continue;
      source_bytes = hdr_cost::add(source_bytes, hdr_cost::multiply(
          c == 3 ? source.alphaRowBytes : source.yuvRowBytes[c], pixel_detail::plane_size(output, c)[1]));
    }
    for (std::size_t c = 0; c < output.planes.size(); ++c) {
      if (format == PixelFormat::gray && (c == 1 || c == 2)) continue;
      const auto size = pixel_detail::plane_size(output, c);
      const auto stride = size[0] * (source.depth > 8 ? 2u : 1u);
      const auto* data = c == 3 ? source.alphaPlane : source.yuvPlanes[c];
      const auto source_stride = c == 3 ? source.alphaRowBytes : source.yuvRowBytes[c];
      if (!data || source_stride < stride) return awj::compat::unexpected{"解码器 YUV 平面无效。"};
      auto bytes = decoder_common::checked_image_bytes(stride, size[1], "native YUV");
      if (!bytes) return awj::compat::unexpected{bytes.error()};
      auto storage = decoder_common::make_byte_buffer(*bytes, "native YUV");
      if (!storage) return awj::compat::unexpected{storage.error()};
      const auto options = pixel_detail::row_options(resources, hdr_cost::add(source_bytes,
          hdr_cost::add(pixel_detail::resident_image_bytes(output), storage->capacity())));
      auto copied = parallel_rows_detail::for_each(size[1], size[0], options, stop,
          [&](std::size_t y) -> awj::compat::expected<void, std::string> {
            std::memcpy(storage->data() + y * stride, data + y * source_stride, stride);
            return {};
          });
      if (!copied) return awj::compat::unexpected{copied.error()};
      output.planes[c] = ImagePlane{.bytes = std::move(*storage), .stride = stride};
    }
    if (auto valid = pixel_detail::validate(output); !valid) return awj::compat::unexpected{valid.error()};
    return output;
  } catch (const std::bad_alloc&) { return awj::compat::unexpected{"YUV 平面内存不足。"}; }
    catch (const std::length_error&) { return awj::compat::unexpected{"YUV 平面尺寸超过限制。"}; }
}

awj::compat::expected<ImageBuffer, std::string> convert_image_pixels(
    const ImageBuffer& source, const PixelConversionRequest& request, awj::compat::stop_token stop = {},
    const ResourcePlan& resources = {}, bool* out_of_memory = nullptr,
    std::size_t first_row = 0, std::size_t rows = 0) {
  try {
    if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
    if (auto valid = pixel_detail::validate(source); !valid) return awj::compat::unexpected{valid.error()};
    if ((request.bit_depth != 8 && request.bit_depth != 10 && request.bit_depth != 12 && request.bit_depth != 16) ||
        (!is_yuv_format(request.format) && request.format != PixelFormat::rgba) ||
        (request.color_range != 0 && request.color_range != 1)) return awj::compat::unexpected{"目标像素布局无效。"};
    pixel_detail::Reader reader{source};
    if (is_yuv_format(source.pixel_format)) {
      const auto view = pixel_detail::description(source);
      if (!avifGetYUVColorSpaceInfo(&view, &reader.color)) return awj::compat::unexpected{"源 YUV 色彩矩阵不受支持。"};
    }
    if (request.tone_map_to_sdr) {
      auto signal = hdr::has_explicit_hdr_signal(source);
      if (!signal) return awj::compat::unexpected{signal.error()};
      if (*signal) {
        if (reader.color.depth && source.source_info &&
            (source.source_info->matrix_coefficients == AVIF_MATRIX_COEFFICIENTS_YCGCO_RE ||
             source.source_info->matrix_coefficients == AVIF_MATRIX_COEFFICIENTS_YCGCO_RO)) {
          return awj::compat::unexpected{"可逆 YCgCo 的 HDR 色调映射需要相匹配的整数转换。"};
        }
        // Native YUV destinations retain a 16-bit SDR RGB intermediate; do not
        // quantize/dither RGB to 8-bit before the final YUV transform.
        const int depth = request.format == PixelFormat::rgba && request.bit_depth == 8 ? 8 : 16;
        auto tone_resources = resources;
        if (request.format != PixelFormat::rgba || request.bit_depth != depth) {
          // The recursive call cannot release its caller's original source.
          // Reserve the final destination (including its metadata copy) before
          // tone chooses its LUT/workers from the remaining finite budget.
          auto target = pixel_detail::destination_pixel_bytes(source.width, source.height, request, source.alpha_mode);
          auto resident = hdr_cost::multiply(hdr_cost::multiply(source.width, source.height), 4 * (depth / 8));
          for (const auto& plane : source.planes) resident = hdr_cost::add(resident, plane.read_bytes().size());
          for (const auto& block : source.metadata) {
            resident = hdr_cost::add(resident, hdr_cost::multiply(block.bytes.size(), 2));
            if (block.kind == MetadataKind::exif || block.kind == MetadataKind::xmp)
              target = hdr_cost::add(target, block.bytes.size());
          }
          // At least one scalar IPT slot plus control state must fit. Larger
          // tone scratch is bounded by the reduced plan and dies before the
          // destination conversion, whose 16-bit RGB path uses a fixed 2x2 block.
          const auto minimum_scratch = hdr_cost::tone_scratch_bytes(1, false, 1);
          const auto required = hdr_cost::add(resident, hdr_cost::add(target, minimum_scratch));
          if (required == UINT64_MAX) return awj::compat::unexpected{"HDR 递归转换工作集尺寸溢出。"};
          if (resources.memory_limit_bytes) {
            if (required > resources.memory_limit_bytes || target >= resources.memory_limit_bytes)
              return awj::compat::unexpected{"HDR 递归转换的 source、SDR、目标及 scratch 同时工作集超出内存预算。"};
            // A finite exhausted remainder must never be passed as zero:
            // ResourcePlan's zero means unlimited, not no available capacity.
            tone_resources.memory_limit_bytes = resources.memory_limit_bytes - target;
          }
        }
        // Reader applies geometry and unpremultiplication once, in the source
        // signal space. The borrowed callback remains alive until tone workers
        // have joined; negative scRGB never passes through a clipped HDR10 copy.
        const hdr::hdr_detail::RgbaPixelReader pixels{.context = &reader,
            .read = [](const void* context, std::size_t x, std::size_t y) noexcept {
              return (*static_cast<const pixel_detail::Reader*>(context))(x, y);
            }};
        auto prepared = hdr::hdr_detail::prepare_tone_context(source, stop, pixels, tone_resources);
        if (!prepared) return awj::compat::unexpected{prepared.error()};
        auto mapped = hdr::tone_map_to_sdr_srgb(source, *prepared, depth, stop, tone_resources);
        if (!mapped) return awj::compat::unexpected{mapped.error()};
        const bool remaining_color_conversion =
            (request.color_primaries && mapped->source_info->color_primaries != request.color_primaries) ||
            (request.transfer_characteristics && mapped->source_info->transfer_characteristics != request.transfer_characteristics);
        if (request.format == PixelFormat::rgba && request.bit_depth == depth && !remaining_color_conversion) {
          if (!request.preserve_alpha) {
            mapped->alpha_mode = AlphaMode::none;
            const auto options = pixel_detail::row_options(resources, hdr_cost::add(
                pixel_detail::resident_image_bytes(source), pixel_detail::resident_image_bytes(*mapped)));
            auto opaque = parallel_rows_detail::for_each(mapped->height, mapped->width, options, stop,
                [&](std::size_t y) -> awj::compat::expected<void, std::string> {
                  auto* row = mapped->planes[0].bytes.data() + y * mapped->planes[0].stride;
                  for (std::size_t x = 0; x < mapped->width; ++x) {
                    if (x % 1024 == 0 && stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
                    if (depth == 8) row[x * 4 + 3] = std::byte{255};
                    else hdr::hdr_detail::write_unorm16(row, x * 4 + 3, 1.0F);
                  }
                  return {};
                });
            if (!opaque) return awj::compat::unexpected{opaque.error()};
          }
          mapped->source_info->color_range = request.color_range;
          return mapped;
        }
        auto destination = request;
        destination.tone_map_to_sdr = false;
        return convert_image_pixels(*mapped, destination, stop, resources);
      }
    }
    auto mapping = pixel_detail::hdr_map(reader, request, stop);
    if (!mapping) return awj::compat::unexpected{mapping.error()};
    if (!rows) rows = source.height;
    if (rows > source.height || first_row > source.height - rows ||
        (rows != source.height && (!is_yuv_format(request.format) || first_row % 2)))
      return awj::compat::unexpected{"无效的 YUV 条带范围。"};
    ImageBuffer output{.width = source.width, .height = rows, .pixel_format = request.format,
        .alpha_mode = request.preserve_alpha && source.alpha_mode != AlphaMode::none ? AlphaMode::straight : AlphaMode::none,
        .bit_depth = request.bit_depth, .source_info = source.source_info, .metadata = source.metadata};
    if (!output.source_info) output.source_info = ImageSourceInfo{};
    output.source_info->matrix_coefficients = is_yuv_format(request.format) ? request.matrix_coefficients : 0;
    output.source_info->color_range = request.color_range;
    if (mapping->enabled) {
      output.source_info->color_primaries = mapping->primaries;
      output.source_info->transfer_characteristics = mapping->transfer;
      output.source_info->has_hdr_metadata = mapping->target_hdr;
      output.source_info->content_light.reset();
      output.source_info->color_metadata_source = source.sample_representation == SampleRepresentation::ieee_half_float
          ? "scrgb-linear-to-bt2020-pq" : "converted-cicp-pixels";
      std::erase_if(output.metadata, [](const MetadataBlock& block) { return block.kind == MetadataKind::icc; });
    }
    const bool yuv = is_yuv_format(request.format);
    output.planes.resize(yuv ? (output.alpha_mode == AlphaMode::none ? 3u : 4u) : 1u);
    std::uint64_t allocation{};
    for (std::size_t c = 0; c < output.planes.size(); ++c) {
      if (request.format == PixelFormat::gray && (c == 1 || c == 2)) continue;
      const auto size = pixel_detail::plane_size(output, c);
      const auto channels = yuv ? 1u : 4u;
      if (size[0] > SIZE_MAX / channels / (request.bit_depth > 8 ? 2u : 1u)) return awj::compat::unexpected{"目标像素宽度溢出。"};
      const auto stride = size[0] * channels * (request.bit_depth > 8 ? 2u : 1u);
      auto count = decoder_common::checked_image_bytes(stride, size[1], "pixel conversion");
      if (!count) return awj::compat::unexpected{count.error()};
      if (!encoding_defaults::byte_sum_fits(allocation, *count, encoding_defaults::effective_max_input_file_bytes())) {
        if (out_of_memory) *out_of_memory = true;
        return awj::compat::unexpected{"目标像素超过内存上限。"};
      }
      allocation += *count;
      auto bytes = decoder_common::make_byte_buffer(*count, "pixel conversion");
      if (!bytes) {
        if (out_of_memory) *out_of_memory = true;
        return awj::compat::unexpected{bytes.error()};
      }
      output.planes[c] = ImagePlane{.bytes = std::move(*bytes), .stride = stride};
    }
    const auto row_options = pixel_detail::row_options(resources, hdr_cost::add(
        pixel_detail::resident_image_bytes(source), pixel_detail::resident_image_bytes(output)));
    const float maximum = static_cast<float>((1u << request.bit_depth) - 1);
    avifYUVColorSpaceInfo target{};
    if (yuv) {
      const auto view = pixel_detail::description(output);
      if (!avifGetYUVColorSpaceInfo(&view, &target)) return awj::compat::unexpected{"目标 YUV 色彩矩阵不受支持。"};
    }
    const bool neutral = request.format == PixelFormat::yuv420 &&
        (source.pixel_format == PixelFormat::gray || (source.source_info && source.source_info->pixel_format == PixelFormat::gray));
    if (!neutral && !mapping->enabled && !source.geometry && source.pixel_format == PixelFormat::rgba && yuv &&
        source.sample_representation == SampleRepresentation::unorm) {
      auto view = yuv_plane_view(output);
      if (!view) return awj::compat::unexpected{view.error()};
      avifRGBImage rgb{};
      avifRGBImageSetDefaults(&rgb, &*view);
      rgb.format = AVIF_RGB_FORMAT_RGBA; rgb.depth = source.bit_depth;
      rgb.pixels = reinterpret_cast<std::uint8_t*>(const_cast<std::byte*>(source.planes[0].read_bytes().data() + first_row * source.planes[0].stride));
      if (source.planes[0].stride > UINT32_MAX) return awj::compat::unexpected{"RGBA stride 超过 API 限制。"};
      rgb.rowBytes = static_cast<std::uint32_t>(source.planes[0].stride);
      rgb.alphaPremultiplied = source.alpha_mode == AlphaMode::premultiplied ? AVIF_TRUE : AVIF_FALSE;
      rgb.ignoreAlpha = output.alpha_mode == AlphaMode::none ? AVIF_TRUE : AVIF_FALSE;
      // SharpYUV bypasses libavif's unpremultiply step.
      const bool sharp = request.format == PixelFormat::yuv420 && !rgb.alphaPremultiplied &&
          request.sharp_yuv_transfer && pixel_detail::sharp_yuv_transfer_supported(*request.sharp_yuv_transfer);
      if (sharp) view->transferCharacteristics = static_cast<avifTransferCharacteristics>(*request.sharp_yuv_transfer);
      rgb.chromaDownsampling = sharp
          ? AVIF_CHROMA_DOWNSAMPLING_SHARP_YUV : AVIF_CHROMA_DOWNSAMPLING_AVERAGE;
      // libavif documents maxThreads as YUV -> RGB only. RGB -> YUV ignores
      // that field; keep this library path explicit rather than claiming it is parallel.
      // Bound the filter's full-frame scratch for large stills. Grid always
      // follows the same partitioning in memory and on disk.
      const auto band_rows = request.grid_conversion ? pixel_detail::grid_band_rows : 256u;
      const bool bands = sharp && (rows != source.height || (source.height > band_rows &&
          (request.grid_conversion || source.height > 8u * 1024u * 1024u / source.width)));
      const auto converted = bands
          ? pixel_detail::sharp_yuv_bands(source, rgb, *view, first_row, band_rows, stop)
          : avifImageRGBToYUV(&*view, &rgb);
      if (converted == AVIF_RESULT_OUT_OF_MEMORY && out_of_memory) *out_of_memory = true;
      if (converted != AVIF_RESULT_OK) return awj::compat::unexpected{std::string{"RGB 转 YUV 失败: "} + avifResultToString(converted)};
      if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
      return output;
    }
    if (!mapping->enabled && !source.geometry && is_yuv_format(source.pixel_format) && !yuv &&
        (!source.source_info || !source.source_info->chroma_location || source.source_info->chroma_location == 2)) {
      auto view = yuv_plane_view(source);
      if (!view) return awj::compat::unexpected{view.error()};
      avifRGBImage rgb{};
      avifRGBImageSetDefaults(&rgb, &*view);
      rgb.format = AVIF_RGB_FORMAT_RGBA; rgb.depth = request.bit_depth;
      rgb.pixels = reinterpret_cast<std::uint8_t*>(output.planes[0].bytes.data());
      if (output.planes[0].stride > UINT32_MAX) return awj::compat::unexpected{"RGBA stride 超过 API 限制。"};
      rgb.rowBytes = static_cast<std::uint32_t>(output.planes[0].stride);
      rgb.alphaPremultiplied = AVIF_FALSE;
      rgb.ignoreAlpha = output.alpha_mode == AlphaMode::none ? AVIF_TRUE : AVIF_FALSE;
      // maxThreads applies to this direction only. v1.4.2 uses at most eight
      // tasks (caller included), and preserves serial 420 bilinear boundaries.
      // Each generic task can allocate two depth-sized float LUTs. Charge all
      // parallel tasks to existing headroom instead of counting descriptors only.
      const auto per_task = parallel_rows_detail::worker_control_bytes +
          2ull * (std::uint64_t{1} << source.bit_depth) * sizeof(float);
      rgb.maxThreads = static_cast<int>(std::max<std::uint64_t>(1, std::min<std::uint64_t>(
          {8, static_cast<std::uint64_t>(parallel_rows_detail::worker_count(source.height, source.width, row_options)),
           row_options.scratch_limit_bytes / per_task})));
      const auto converted = avifImageYUVToRGB(&*view, &rgb);
      if (converted != AVIF_RESULT_OK) return awj::compat::unexpected{std::string{"YUV 转 RGB 失败: "} + avifResultToString(converted)};
      if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
      return output;
    }
    if (!mapping->enabled && !source.geometry && is_yuv_format(source.pixel_format) && yuv &&
        source.source_info && source.source_info->matrix_coefficients == request.matrix_coefficients &&
        source.alpha_mode != AlphaMode::premultiplied) {
      const auto factors = pixel_detail::subsampling(output.pixel_format);
      for (std::size_t c = 0; c < output.planes.size(); ++c) {
        if (output.pixel_format == PixelFormat::gray && (c == 1 || c == 2)) continue;
        const auto size = pixel_detail::plane_size(output, c);
        auto converted = parallel_rows_detail::for_each(size[1], size[0], row_options, stop,
            [&](std::size_t y) -> awj::compat::expected<void, std::string> {
              for (std::size_t x = 0; x < size[0]; ++x) {
                if (x % 1024 == 0 && stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
                const auto sy = y + first_row / ((c == 1 || c == 2) ? factors[1] : 1);
                float value{};
                if (c == 3) value = pixel_detail::sample(source, 3, x, sy) /
                    static_cast<float>((1u << source.bit_depth) - 1) * maximum;
                else if (c == 0) value = (pixel_detail::sample(source, 0, x, sy) - reader.color.biasY) /
                    reader.color.rangeY * target.rangeY + target.biasY;
                else {
                  if (neutral || source.pixel_format == PixelFormat::gray) value = reader.color.biasUV;
                  else if (source.pixel_format == output.pixel_format) value = pixel_detail::sample(source, c, x, sy);
                  else {
                    std::size_t count{};
                    for (std::size_t py = sy * factors[1]; py < std::min((sy + 1) * factors[1], source.height); ++py)
                      for (std::size_t px = x * factors[0]; px < std::min((x + 1) * factors[0], source.width); ++px) {
                        value += pixel_detail::chroma(source, c, px, py); ++count;
                      }
                    value /= static_cast<float>(count);
                  }
                  const bool identity = request.matrix_coefficients == 0;
                  value = (value - (identity ? 0 : reader.color.biasUV)) / reader.color.rangeUV *
                      target.rangeUV + (identity ? 0 : target.biasUV);
                }
                pixel_detail::write_sample(output, c, x, y, value);
              }
              return {};
            });
        if (!converted) return awj::compat::unexpected{converted.error()};
      }
      return output;
    }
    if (reader.color.depth && source.source_info &&
        (source.source_info->matrix_coefficients == AVIF_MATRIX_COEFFICIENTS_YCGCO_RE ||
         source.source_info->matrix_coefficients == AVIF_MATRIX_COEFFICIENTS_YCGCO_RO))
      return awj::compat::unexpected{"可逆 YCgCo 的矩阵转换需要相匹配的整数位深。"};
    if (request.matrix_coefficients == AVIF_MATRIX_COEFFICIENTS_YCGCO_RE ||
        request.matrix_coefficients == AVIF_MATRIX_COEFFICIENTS_YCGCO_RO)
      return awj::compat::unexpected{"可逆 YCgCo 的矩阵转换需要相匹配的整数位深。"};
    if (!mapping->enabled && source.pixel_format == PixelFormat::rgba && request.format == PixelFormat::rgba &&
        source.bit_depth == request.bit_depth && source.alpha_mode != AlphaMode::premultiplied)
      output.significant_bits = source.significant_bits;
    const auto factors = yuv ? pixel_detail::subsampling(request.format) : std::array<std::size_t, 2>{1, 1};
    // A unit owns the entire chroma row and its 1/2 luma rows. Splitting an
    // odd 420 edge between workers would race the shared U/V output samples.
    const auto block_rows = rows / factors[1] + (rows % factors[1] != 0);
    auto converted = parallel_rows_detail::for_each(block_rows,
        source.width * factors[1], row_options, stop,
        [&](std::size_t block_row) -> awj::compat::expected<void, std::string> {
          const auto by = block_row * factors[1];
          for (std::size_t bx = 0; bx < source.width; bx += factors[0]) {
            if (bx % 1024 == 0 && stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
            float sum_u{}, sum_v{}; std::size_t count{};
            for (std::size_t y = by; y < std::min(by + factors[1], rows); ++y) {
              for (std::size_t x = bx; x < std::min(bx + factors[0], source.width); ++x) {
                auto rgba = (*mapping)(reader(x, y + first_row));
                if (!rgba) return awj::compat::unexpected{rgba.error()};
                if (!yuv) {
                  for (std::size_t c = 0; c < 4; ++c) {
                    const float value = c == 3 && output.alpha_mode == AlphaMode::none ? 1 : (*rgba)[c];
                    pixel_detail::write_sample(output, 0, x * 4 + c, y, value * maximum);
                  }
                  continue;
                }
                const float r = std::clamp((*rgba)[0], 0.0F, 1.0F), g = std::clamp((*rgba)[1], 0.0F, 1.0F), b = std::clamp((*rgba)[2], 0.0F, 1.0F);
                float luma{}, u{}, v{};
                if (request.matrix_coefficients == 0) { luma = g; u = b; v = r; }
                else if (request.matrix_coefficients == 8) { luma = (r + 2 * g + b) / 4; u = (-r + 2 * g - b) / 4; v = (r - b) / 2; }
                else { luma = target.kr * r + target.kg * g + target.kb * b; u = (b - luma) / (2 * (1 - target.kb)); v = (r - luma) / (2 * (1 - target.kr)); }
                pixel_detail::write_sample(output, 0, x, y, luma * target.rangeY + target.biasY);
                sum_u += u; sum_v += v; ++count;
                if (output.alpha_mode != AlphaMode::none) pixel_detail::write_sample(output, 3, x, y, (*rgba)[3] * maximum);
              }
            }
            if (yuv && request.format != PixelFormat::gray) {
              const float bias = request.matrix_coefficients == 0 ? 0 : target.biasUV;
              pixel_detail::write_sample(output, 1, bx / factors[0], by / factors[1], neutral ? target.biasUV : sum_u / count * target.rangeUV + bias);
              pixel_detail::write_sample(output, 2, bx / factors[0], by / factors[1], neutral ? target.biasUV : sum_v / count * target.rangeUV + bias);
            }
          }
          return {};
        });
    if (!converted) return awj::compat::unexpected{converted.error()};
    return output;
  } catch (const std::bad_alloc&) {
    if (out_of_memory) *out_of_memory = true;
    return awj::compat::unexpected{"像素转换内存不足。"};
  }
    catch (const std::length_error&) { return awj::compat::unexpected{"像素转换尺寸超过限制。"}; }
}

#include "scrgb.inc"

} // namespace awj
