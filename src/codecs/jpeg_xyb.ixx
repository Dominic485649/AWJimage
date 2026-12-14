module;
#include "../compat/stdlib_compat.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include <hwy/aligned_allocator.h>
#include <lcms2.h>
#include <lib/cms/color_encoding_internal.h>
#include <lib/extras/simd_util.h>
#include <lib/extras/xyb_transform.h>

export module awj.jpeg_xyb;

import awj.image;

export namespace awj::jpeg_xyb {

// Match cjpegli's scaled XYB representation and its perceptual A2B profile.
// The profile describes the three JPEG components even when metadata is stripped.
std::span<const std::byte> profile() {
  static const auto encoding = [] {
    jpegli::ColorEncoding color;
    color.SetColorSpace(jpegli::ColorSpace::kXYB);
    color.SetRenderingIntent(jpegli::RenderingIntent::kPerceptual);
    if (!color.CreateICC()) return jpegli::ColorEncoding{};
    return color;
  }();
  return std::as_bytes(std::span{encoding.ICC()});
}

class Scanline {
 public:
  bool prepare(std::size_t width) {
    // Both Highway transforms use full aligned vectors, including the last
    // partial vector. Keep the padding initialized for odd image widths.
    const auto lanes = jpegli::MaxVectorSize() / sizeof(float);
    stride_ = (width + lanes - 1) / lanes * lanes;
    storage_ = hwy::AllocateAligned<float>(6 * stride_ + 12 * lanes);
    if (!storage_) return false;
    std::fill_n(storage_.get(), 3 * stride_, 0.0f);
    jpegli::ComputePremulAbsorb(255.0f, storage_.get() + 6 * stride_);
    return true;
  }

  float* convert(const std::byte* rgb, std::size_t width) {
    static const auto linear = [] {
      std::array<float, 256> table{};
      for (std::size_t i = 0; i < table.size(); ++i) {
        const float v = static_cast<float>(i) / 255.0f;
        table[i] = v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
      }
      return table;
    }();
    auto* x = storage_.get();
    auto* y = x + stride_;
    auto* b = y + stride_;
    for (std::size_t i = 0; i < width; ++i) {
      x[i] = linear[std::to_integer<unsigned>(rgb[3 * i])];
      y[i] = linear[std::to_integer<unsigned>(rgb[3 * i + 1])];
      b[i] = linear[std::to_integer<unsigned>(rgb[3 * i + 2])];
    }
    jpegli::LinearRGBRowToXYB(x, y, b, storage_.get() + 6 * stride_, width);
    jpegli::ScaleXYBRow(x, y, b, width);
    auto* out = storage_.get() + 3 * stride_;
    for (std::size_t i = 0; i < width; ++i) {
      out[3 * i] = x[i];
      out[3 * i + 1] = y[i];
      out[3 * i + 2] = b[i];
    }
    return out;
  }

 private:
  std::size_t stride_{};
  hwy::AlignedFreeUniquePtr<float[]> storage_;
};

// Both JPEG decoders expose the scaled components as RGB. Consume only the
// exact encoder profile, never infer XYB from the component IDs or a text tag.
awj::compat::expected<void, std::string> restore_srgb(
    ImageBuffer& image, std::vector<std::byte>& icc, awj::compat::stop_token stop) {
  if (icc.empty() || !image.source_info || image.source_info->pixel_format != PixelFormat::rgb ||
      !awj::compat::ranges::equal(icc, profile())) return {};
  std::unique_ptr<std::remove_pointer_t<cmsContext>, decltype(&cmsDeleteContext)> context{
      cmsCreateContext(nullptr, nullptr), &cmsDeleteContext};
  if (!context) return awj::compat::unexpected{"无法创建 JPEG XYB 色彩管理上下文。"};
  using Profile = std::unique_ptr<void, decltype(&cmsCloseProfile)>;
  Profile input{cmsOpenProfileFromMemTHR(context.get(), icc.data(), static_cast<cmsUInt32Number>(icc.size())), &cmsCloseProfile};
  Profile output{cmsCreate_sRGBProfileTHR(context.get()), &cmsCloseProfile};
  if (!input || !output) return awj::compat::unexpected{"无法打开 JPEG XYB 或 sRGB ICC。"};
  // This profile decodes scaled XYB samples. Perceptual intent forces ICC v4
  // black point compensation in LittleCMS, crushing shadows in the SDR base
  // and inflating the per-channel gains seen by other JPEG viewers.
  std::unique_ptr<void, decltype(&cmsDeleteTransform)> transform{
      cmsCreateTransformTHR(context.get(), input.get(), TYPE_RGBA_8, output.get(), TYPE_RGBA_8,
                            INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_COPY_ALPHA | cmsFLAGS_NOOPTIMIZE), &cmsDeleteTransform};
  if (!transform) return awj::compat::unexpected{"无法创建 JPEG XYB 到 sRGB 的色彩变换。"};
  auto& plane = image.planes.front();
  for (std::size_t y = 0; y < image.height; ++y) {
    if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
    auto* row = plane.bytes.data() + y * plane.stride;
    cmsDoTransform(transform.get(), row, row, static_cast<cmsUInt32Number>(image.width));
  }
  icc.clear();
  auto& info = *image.source_info;
  info.color_primaries = 1;
  info.transfer_characteristics = 13;
  info.matrix_coefficients = 0;
  info.color_range = 1;
  info.source_xyb = true;
  info.color_metadata_source = "jpeg-xyb-icc-to-srgb";
  return {};
}

}  // namespace awj::jpeg_xyb
