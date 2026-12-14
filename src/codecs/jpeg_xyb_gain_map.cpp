module;
#include "../compat/stdlib_compat.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <ultrahdr_api.h>
#include <ultrahdr/ultrahdrcommon.h>
#include <ultrahdr/icc.h>

module awj.gain_map;
import awj.codec;
import awj.decoder_common;
import awj.encoding_defaults;
import awj.hdr_tonemap;
import awj.image;
import awj.jpeg_codec;
import awj.jpegli_codec;

namespace awj::gain_map_detail {

// The MP offset is relative to the TIFF header, not the JPEG SOI. Check it
// against the two independently scanned codestreams before decoding either.
static bool matches_index(std::span<const std::byte> bytes, const JpegLayer& base, const JpegLayer& gain) {
  const auto* mpf = reinterpret_cast<const unsigned char*>(base.mpf.data());
  const auto count = jpeg_detail::parse_mpf_image_count(mpf, base.mpf.size());
  if (!count || *count != 2) return false;
  const auto* tiff = mpf + 4;
  const auto size = base.mpf.size() - 4;
  const bool le = tiff[0] == 'I';
  const auto* ifd = tiff + jpeg_detail::read_marker_u32(tiff + 4, le);
  const auto entries = jpeg_detail::read_marker_u16(ifd, le);
  bool matched = false;
  for (unsigned i = 0; i < entries; ++i) {
    const auto* tag = ifd + 2 + i * 12;
    if (jpeg_detail::read_marker_u16(tag, le) != 0xb002) continue;
    const auto offset = jpeg_detail::read_marker_u32(tag + 8, le);
    if (matched || jpeg_detail::read_marker_u16(tag + 2, le) != 7 ||
        jpeg_detail::read_marker_u32(tag + 4, le) != 32 || offset > size || size - offset < 32) return false;
    const auto* table = tiff + offset;
    const auto origin = static_cast<std::size_t>(base.mpf.data() - bytes.data()) + 4;
    if (jpeg_detail::read_marker_u32(table + 4, le) != base.end ||
        jpeg_detail::read_marker_u32(table + 8, le) != 0 ||
        jpeg_detail::read_marker_u32(table + 20, le) != gain.end - gain.start ||
        jpeg_detail::read_marker_u32(table + 24, le) != gain.start - origin) return false;
    matched = true;
  }
  return matched;
}

awj::compat::expected<ProbedJpeg, std::string> probe_xyb(
    std::span<const std::byte> bytes, const JpegGainMapMarkers& markers, GainMapDecodeMode mode) try {
  if (bytes.size() > encoding_defaults::effective_max_input_file_bytes())
    return awj::compat::unexpected{"Gain Map: ISO 21496-1: XYB JPEG 超过输入大小限制。"};
  const auto& base = markers.layers[0];
  const auto& gain = markers.layers[1];
  constexpr std::string_view urn{"urn:iso:std:iso:ts:21496:-1\0", 28};
  auto valid_iso = [&](auto data) {
    return data.size() >= urn.size() + 4 && std::memcmp(data.data(), urn.data(), urn.size()) == 0 &&
        data[urn.size()] == std::byte{} && data[urn.size() + 1] == std::byte{};
  };
  auto valid_frame = [](const JpegLayer& layer) {
    return !layer.duplicate && layer.sos > layer.start && layer.end > layer.sos &&
        layer.sof.size() == 15 && layer.sof[0] == std::byte{8} && layer.sof[5] == std::byte{3};
  };
  if (!valid_frame(base) || !valid_frame(gain) || base.end > gain.start || gain.end != bytes.size() ||
      !base.xyb() || gain.xyb() || base.sof[6] != std::byte{'R'} || base.sof[9] != std::byte{'G'} ||
      base.sof[12] != std::byte{'B'} || !valid_iso(base.iso) || !valid_iso(gain.iso) ||
      !matches_index(bytes, base, gain))
    return awj::compat::unexpected{"Gain Map: ISO 21496-1: XYB 双层 JPEG 的图层、ISO 标记或 MPF 索引无效。"};
  auto dimension = [](const JpegLayer& layer, std::size_t pos) {
    return std::to_integer<unsigned>(layer.sof[pos]) * 256 + std::to_integer<unsigned>(layer.sof[pos + 1]);
  };
  const auto w = dimension(base, 3), h = dimension(base, 1);
  const auto gw = dimension(gain, 3), gh = dimension(gain, 1);
  if (!gw || !gh || gw > w || gh > h || w > static_cast<unsigned>(ultrahdr::kMaxWidth) ||
      h > static_cast<unsigned>(ultrahdr::kMaxHeight))
    return awj::compat::unexpected{"Gain Map: ISO 21496-1: XYB JPEG 图层尺寸超限。"};
  auto dims = decoder_common::make_image_dimensions_checked(w, h, "ISO 21496-1 XYB");
  if (!dims) return awj::compat::unexpected{dims.error()};

  ultrahdr::uhdr_gainmap_metadata_ext_t meta{ultrahdr::kJpegrVersion};
  ultrahdr::UltraHdr engine;
  auto status = engine.parseGainMapMetadata(reinterpret_cast<uint8_t*>(const_cast<std::byte*>(gain.iso.data())),
      gain.iso.size(), nullptr, 0, nullptr, 0, &meta);
  if (status.error_code == UHDR_CODEC_OK) status = ultrahdr::uhdr_validate_gainmap_metadata_descriptor(&meta);
  if (status.error_code != UHDR_CODEC_OK) return awj::compat::unexpected{uhdr_error(status)};
  auto pair = std::make_unique<XybPair>();
  pair->metadata = meta;
  pair->gain_gamut = ultrahdr::IccHelper::readIccColorGamut(
      const_cast<std::byte*>(gain.icc.data()), gain.icc.size());
  if (pair->gain_gamut == UHDR_CG_UNSPECIFIED && (!gain.icc.empty() || !meta.use_base_cg))
    return awj::compat::unexpected{"Gain Map: ISO 21496-1: 无法确认 XYB JPEG 增益图的运算色域。"};
  pair->base.assign(bytes.begin(), bytes.begin() + base.end);
  pair->gain.assign(bytes.begin() + gain.start, bytes.end());
  if (!base.exif.empty()) pair->exif.assign(base.exif.begin() + 6, base.exif.end());
  const float headroom = std::log2(meta.hdr_capacity_max);
  if (headroom == 0) mode = GainMapDecodeMode::sdr_only;
  dims->source_bit_depth = headroom > 0 ? 16 : 8;
  dims->source_dynamic_range = headroom > 0 ? ImageDynamicRangeHint::hdr : ImageDynamicRangeHint::sdr;
  dims->source_has_gain_map = true;
  dims->gain_map_width = gw;
  dims->gain_map_height = gh;
  dims->decoded_storage_bytes = static_cast<std::uint64_t>(w) * h * 8;
  return ProbedJpeg{.dimensions = *dims, .mode = mode, .hdr_headroom_log2 = headroom, .xyb = std::move(pair)};
} catch (const std::bad_alloc&) {
  return awj::compat::unexpected{"Gain Map: ISO 21496-1: XYB JPEG 探测内存不足。"};
} catch (const std::length_error&) {
  return awj::compat::unexpected{"Gain Map: ISO 21496-1: XYB JPEG 图层数据过大。"};
}

awj::compat::expected<ImageDecodeResult, std::string> decode_xyb(ProbedJpeg& descriptor, awj::compat::stop_token stop) {
  if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
  auto& pair = *descriptor.xyb;
  auto base = jpegli_detail::decode_component(pair.base, "XYB SDR", false, false, stop);
  if (!base) return awj::compat::unexpected{base.error()};
  auto& sdr = base->image;
  const auto& dims = descriptor.dimensions;
  if (!sdr.source_info || sdr.source_info->color_primaries != 1 || sdr.source_info->transfer_characteristics != 13 ||
      sdr.width != dims.width || sdr.height != dims.height)
    return awj::compat::unexpected{"Gain Map: ISO 21496-1: XYB 底图未正确还原为 sRGB。"};
  sdr.source_info->source_has_gain_map = true;
  sdr.source_info->color_metadata_source = "gain-map-iso21496-1-sdr-rendition";
  sdr.source_info->rendition_origin = RenditionOrigin::gain_map_base;
  auto orient = [&](ImageBuffer& image) {
    if (!pair.exif.empty()) image.metadata.push_back({MetadataKind::exif, pair.exif});
    return apply_exif_orientation(image);
  };
  if (descriptor.mode == GainMapDecodeMode::sdr_only) {
    if (auto ok = orient(sdr); !ok) return awj::compat::unexpected{ok.error()};
    base->decoder_id = "iso21496-1-jpeg-gain-map-sdr";
    return std::move(*base);
  }
  // The map carries numeric gains. Its ICC selects the alternate gamut, it
  // must never be used to colour-convert the sample values.
  auto gain = jpegli_detail::decode_component(pair.gain, "ISO Gain Map", false, false, stop);
  if (!gain) return awj::compat::unexpected{gain.error()};
  if (gain->image.width != dims.gain_map_width || gain->image.height != dims.gain_map_height)
    return awj::compat::unexpected{"Gain Map: ISO 21496-1: 增益图尺寸与探测结果不一致。"};
  auto raw = [](ImageBuffer& image, uhdr_color_gamut_t gamut) {
    uhdr_raw_image_t result{};
    result.fmt = UHDR_IMG_FMT_32bppRGBA8888;
    result.cg = gamut;
    result.ct = UHDR_CT_SRGB;
    result.range = UHDR_CR_FULL_RANGE;
    result.w = static_cast<unsigned>(image.width);
    result.h = static_cast<unsigned>(image.height);
    result.planes[0] = image.planes.front().bytes.data();
    result.stride[0] = static_cast<unsigned>(image.planes.front().stride / 4);
    return result;
  };
  auto reference = raw(sdr, UHDR_CG_BT_709);
  auto map = raw(gain->image, pair.gain_gamut);
  auto pixels = hdr::hdr_detail::make_rgba_bytes(sdr.width, sdr.height, 2, "ISO 21496-1 XYB");
  if (!pixels) return awj::compat::unexpected{pixels.error()};
  uhdr_raw_image_t dest{};
  dest.w = dest.stride[0] = reference.w;
  dest.h = reference.h;
  dest.fmt = UHDR_IMG_FMT_64bppRGBAHalfFloat;
  dest.ct = UHDR_CT_LINEAR;
  dest.range = UHDR_CR_FULL_RANGE;
  dest.planes[0] = pixels->data();
  ultrahdr::uhdr_gainmap_metadata_ext_t meta(pair.metadata, ultrahdr::kJpegrVersion);
  ultrahdr::UltraHdr engine;
  if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
  const auto status = engine.applyGainMap(&reference, &map, &meta, dest.ct, dest.fmt, meta.hdr_capacity_max, &dest);
  if (status.error_code != UHDR_CODEC_OK) return awj::compat::unexpected{uhdr_error(status)};
  if (stop.stop_requested()) return awj::compat::unexpected{"任务已取消。"};
  const int primaries = dest.cg == UHDR_CG_BT_2100 ? 9 : dest.cg == UHDR_CG_DISPLAY_P3 ? 12 :
                        dest.cg == UHDR_CG_BT_709 ? 1 : 0;
  if (!primaries) return awj::compat::unexpected{"Gain Map: ISO 21496-1: XYB HDR 输出原色无效。"};
  ImageSourceInfo info{.pixel_format = PixelFormat::rgba, .bit_depth = 16,
      .color_primaries = primaries, .transfer_characteristics = 8, .matrix_coefficients = 0,
      .color_range = 1, .has_hdr_metadata = true, .color_metadata_source = "gain-map-iso21496-1-linear",
      .source_has_gain_map = true, .rendition_origin = RenditionOrigin::gain_map_reconstructed};
  info.linear_reference_white_nits = 203.0F;
  info.source_xyb = true;
  auto output = hdr::hdr_detail::make_rgba_image(sdr.width, sdr.height, std::move(*pixels),
      AlphaMode::none, 16, SampleRepresentation::ieee_half_float, std::move(info), "ISO 21496-1 XYB");
  if (!output) return awj::compat::unexpected{output.error()};
  if (auto ok = orient(*output); !ok) return awj::compat::unexpected{ok.error()};
  ImageDecodeResult decoded{.image = std::move(*output), .decoder_id = "iso21496-1-jpeg-gain-map-enhanced"};
  if (descriptor.mode == GainMapDecodeMode::preserve_both) {
    if (auto ok = orient(sdr); !ok) return awj::compat::unexpected{ok.error()};
    decoded.gain_map_alternative = GainMapAlternative{std::move(sdr), descriptor.hdr_headroom_log2, 0.0F};
  }
  return decoded;
}

} // namespace awj::gain_map_detail
