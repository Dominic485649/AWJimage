#include "../src/compat/stdlib_compat.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <ultrahdr_api.h>
#include <ultrahdr/ultrahdrcommon.h>
#include <ultrahdr/gainmapmath.h>
#include "../src/core/hdr_cost.h"

import awj.codec;
import awj.config;
import awj.gain_map;
import awj.hdr_tonemap;
import awj.image;
import awj.jpeg_codec;
import awj.jpeg_hdr_codec;
import awj.resource_planner;

namespace {

int fail(std::string_view text) { std::cerr << text << '\n'; return 1; }

float half_reference(std::uint16_t bits) {
  const auto exponent = (bits >> 10) & 31u, mantissa = bits & 1023u;
  const auto sign = bits & 0x8000u ? -1.0F : 1.0F;
  return exponent == 0 ? sign * std::ldexp(static_cast<float>(mantissa), -24)
      : exponent == 31 ? (mantissa ? std::numeric_limits<float>::quiet_NaN() : sign * std::numeric_limits<float>::infinity())
      : sign * std::ldexp(1.0F + mantissa / 1024.0F, static_cast<int>(exponent) - 15);
}

awj::ImageBuffer fixture(float peak_nits, std::array<float, 3> rgb = {1, 1, 1},
                         std::size_t width = 17, std::size_t height = 13) {
  awj::ImageBuffer image{.width = width, .height = height, .pixel_format = awj::PixelFormat::rgba,
      .bit_depth = 16, .sample_representation = awj::SampleRepresentation::ieee_half_float,
      .source_info = awj::ImageSourceInfo{.pixel_format = awj::PixelFormat::rgba, .bit_depth = 16,
          .color_primaries = 9, .transfer_characteristics = 8, .matrix_coefficients = 0,
          .color_range = 1, .has_hdr_metadata = true, .color_metadata_source = "test-bt2020-linear",
          .linear_reference_white_nits = peak_nits > 0 ? peak_nits : 80.0F}};
  awj::ImagePlane plane{.stride = width * 8 + 16};
  plane.bytes.resize(plane.stride * height, std::byte{0xa5});
  for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
    for (std::size_t c = 0; c < 4; ++c) {
      const auto half = ultrahdr::floatToHalf(c == 3 ? 1.0F : peak_nits > 0 ? rgb[c] : 0.0F);
      std::memcpy(plane.bytes.data() + y * plane.stride + (x * 4 + c) * 2, &half, 2);
    }
  }
  image.planes.push_back(std::move(plane));
  return image;
}

using Decoder = std::unique_ptr<uhdr_codec_private_t, decltype(&uhdr_release_decoder)>;

awj::compat::expected<Decoder, std::string> probe(std::span<const std::byte> bytes) {
  Decoder decoder(uhdr_create_decoder(), uhdr_release_decoder);
  if (!decoder) return awj::compat::unexpected{"Cannot create ISO JPEG decoder."};
  uhdr_compressed_image_t data{const_cast<std::byte*>(bytes.data()), bytes.size(), bytes.size(),
      UHDR_CG_UNSPECIFIED, UHDR_CT_UNSPECIFIED, UHDR_CR_UNSPECIFIED};
  auto status = uhdr_dec_set_image(decoder.get(), &data);
  if (status.error_code == UHDR_CODEC_OK) status = uhdr_dec_probe(decoder.get());
  if (status.error_code != UHDR_CODEC_OK) return awj::compat::unexpected{std::string("Cannot probe ISO JPEG: ") + status.detail};
  return decoder;
}

awj::compat::expected<std::vector<float>, std::string> reconstruct(std::span<const std::byte> bytes, float display_boost) {
  // probe 会锁定输出 setter；使用新上下文，在 decode 内部 probe 之前完成配置。
  Decoder decoder(uhdr_create_decoder(), uhdr_release_decoder);
  if (!decoder) return awj::compat::unexpected{"Cannot create ISO JPEG decoder."};
  uhdr_compressed_image_t data{const_cast<std::byte*>(bytes.data()), bytes.size(), bytes.size(),
      UHDR_CG_UNSPECIFIED, UHDR_CT_UNSPECIFIED, UHDR_CR_UNSPECIFIED};
  auto status = uhdr_dec_set_image(decoder.get(), &data);
  if (status.error_code == UHDR_CODEC_OK) status = uhdr_dec_set_out_img_format(decoder.get(), UHDR_IMG_FMT_64bppRGBAHalfFloat);
  if (status.error_code == UHDR_CODEC_OK) status = uhdr_dec_set_out_color_transfer(decoder.get(), UHDR_CT_LINEAR);
  if (status.error_code == UHDR_CODEC_OK) status = uhdr_dec_set_out_max_display_boost(decoder.get(), display_boost);
  if (status.error_code == UHDR_CODEC_OK) status = uhdr_decode(decoder.get());
  if (status.error_code != UHDR_CODEC_OK) return awj::compat::unexpected{std::string("Cannot reconstruct ISO JPEG: ") + status.detail};
  const auto* image = uhdr_get_decoded_image(decoder.get());
  if (!image || !image->planes[0] || image->fmt != UHDR_IMG_FMT_64bppRGBAHalfFloat || image->stride[0] < image->w)
    return awj::compat::unexpected{"Invalid reconstructed HDR layout."};
  std::vector<float> rgb(static_cast<std::size_t>(image->w) * image->h * 3);
  for (unsigned y = 0; y < image->h; ++y) {
    const auto* row = static_cast<const std::uint16_t*>(image->planes[0]) + static_cast<std::size_t>(y) * image->stride[0] * 4;
    for (unsigned x = 0; x < image->w; ++x) for (unsigned c = 0; c < 3; ++c) {
      const auto value = half_reference(row[x * 4 + c]);
      if (!std::isfinite(value)) return awj::compat::unexpected{"Non-finite HDR reconstruction."};
      rgb[(static_cast<std::size_t>(y) * image->w + x) * 3 + c] = value;
    }
  }
  return rgb;
}

int check_reconstruction(std::span<const std::byte> bytes, const uhdr_gainmap_metadata_t& metadata) {
  auto full = reconstruct(bytes, std::numeric_limits<float>::max());
  auto at_capacity = reconstruct(bytes, metadata.hdr_capacity_max);
  auto beyond_capacity = reconstruct(bytes, metadata.hdr_capacity_max * 1.125F);
  if (!full || !at_capacity || !beyond_capacity) return fail(!full ? full.error() : !at_capacity ? at_capacity.error() : beyond_capacity.error());
  if (full->size() != at_capacity->size() || full->size() != beyond_capacity->size()) return fail("Display models changed reconstruction dimensions.");
  for (std::size_t i = 0; i < full->size(); ++i) {
    const auto tolerance = 1.0e-4F * std::max(1.0e-6F, std::abs((*full)[i]));
    if (std::abs((*full)[i] - (*at_capacity)[i]) > tolerance ||
        std::abs((*full)[i] - (*beyond_capacity)[i]) > tolerance) return fail("Display at/above written capacity differs from full HDR by more than relative 1e-4.");
  }
  // Also check the ISO display-headroom weight independently of the decoder's
  // lookup table. Lossy JPEG-vs-original error is deliberately not conflated
  // with the full-vs-limited display-model comparison above.
  auto model_metadata = metadata;
  ultrahdr::uhdr_gainmap_metadata_ext_t extended(model_metadata, ultrahdr::kJpegrVersion);
  const auto weight = std::clamp((std::log2(metadata.hdr_capacity_max) - std::log2(metadata.hdr_capacity_min)) /
      (std::log2(metadata.hdr_capacity_max) - std::log2(metadata.hdr_capacity_min)), 0.0F, 1.0F);
  if (!std::isfinite(weight) || weight != 1.0F) return fail("Written headroom has a zero/non-finite display denominator.");
  for (const float gain : {0.0F, 0.25F, 0.5F, 1.0F}) {
    const ultrahdr::Color base{{{0.02F, 0.18F, 0.7F}}}, map{{{gain, gain, gain}}};
    const auto full_model = ultrahdr::applyGain(base, map, &extended);
    const auto limited_model = ultrahdr::applyGain(base, map, &extended, weight);
    const std::array full_rgb{full_model.r, full_model.g, full_model.b};
    const std::array limited_rgb{limited_model.r, limited_model.g, limited_model.b};
    for (int c = 0; c < 3; ++c) {
      if (!std::isfinite(full_rgb[c]) || !std::isfinite(limited_rgb[c]) ||
          std::abs(full_rgb[c] - limited_rgb[c]) > 1.0e-4F * std::max(1.0e-6F, std::abs(full_rgb[c])))
        return fail("Analytic full/limited gain reconstruction differs at capacity.");
    }
  }
  return 0;
}

int check_image(const awj::ImageBuffer& image, awj::NativeEncodeSettings settings) {
  auto encoded = awj::encode_hdr_jpeg(image, settings);
  if (!encoded) return fail(encoded.error());
  if (encoded->encoded.codec_name != "jpegli-iso21496-1" || encoded->diagnostics.integration_mode != "jpegli-iso21496-1" ||
      encoded->diagnostics.applied_hdr_metadata != "iso21496-1-gain-map" ||
      encoded->diagnostics.applied_color_primaries != 1 || encoded->diagnostics.applied_transfer_characteristics != 13 ||
      encoded->diagnostics.applied_bit_depth != 8) return fail("ISO JPEG external name/base color contract differs.");
  auto parsed = awj::gain_map_detail::probe_jpeg(encoded->encoded.bytes, {});
  if (!parsed) return fail(parsed.error());
  if (!*parsed || static_cast<bool>((**parsed).xyb) != settings.jpegli_xyb ||
      encoded->diagnostics.jpegli_xyb != settings.jpegli_xyb ||
      encoded->diagnostics.applied_matrix_coefficients != (settings.jpegli_xyb ? 0 : 6) ||
      !encoded->diagnostics.rendition.gain_map_generated)
    return fail("HDR JPEG lost its requested base encoding or ISO gain map.");
  const auto* metadata = settings.jpegli_xyb ? &(**parsed).xyb->metadata :
      uhdr_dec_get_gainmap_metadata((**parsed).decoder.get());
  if (!metadata || !awj::jpeg_hdr_detail::valid_gain_metadata(*metadata) ||
      metadata->hdr_capacity_min != 1.0F || metadata->hdr_capacity_max <= 1.0F) return fail("Serialized ISO JPEG lacks finite, strictly positive headroom.");
  // Fixtures are BT.2020 already, so source->canonical is an exact identity.
  float actual_peak{};
  for (std::size_t y = 0; y < image.height; ++y) for (std::size_t x = 0; x < image.width; ++x) for (std::size_t c = 0; c < 3; ++c) {
    std::uint16_t half{}; std::memcpy(&half, image.planes[0].bytes.data() + y * image.planes[0].stride + (x * 4 + c) * 2, 2);
    const auto nits = std::max(half_reference(half) * *image.source_info->linear_reference_white_nits, 0.0F);
    actual_peak = std::max({actual_peak, nits, half_reference(ultrahdr::floatToHalf(nits / 203.0F)) * 203.0F});
  }
  const auto expected_target = std::max(actual_peak, 203.0F * std::exp2(1.0F / 1024.0F));
  if (std::abs(metadata->hdr_capacity_max - expected_target / 203.0F) > 1.0e-5F * (expected_target / 203.0F)) {
    return fail("Capacity follows metadata/Y/theoretical 10000 nits instead of the actual canonical RGB peak.");
  }
  if (!settings.jpegli_xyb) return check_reconstruction(encoded->encoded.bytes, *metadata);
  const auto& bytes = encoded->encoded.bytes;
  const auto markers = awj::gain_map_detail::jpeg_gain_map_markers(bytes);
  const auto& base = markers.layers[0];
  const auto& gain = markers.layers[1];
  const auto first = settings.chroma_mode == awj::ChromaMode::yuv444 ? 0x11 :
      settings.chroma_mode == awj::ChromaMode::yuv422 ? 0x21 : 0x22;
  if (!base.xyb() || gain.xyb() || gain.icc.empty() ||
      std::to_integer<int>(base.sof[7]) != first ||
      std::to_integer<int>(base.sof[10]) != (settings.chroma_mode == awj::ChromaMode::auto_keep ? 0x22 : 0x11) ||
      base.sof[13] != std::byte{0x11} || gain.sof[7] != std::byte{0x11} ||
      gain.sof[10] != std::byte{0x11} || gain.sof[13] != std::byte{0x11})
    return fail("XYB or gain map ICC/sampling factors differ from the requested layout.");
  auto both = awj::decode_jpeg_gain_map(bytes, {}, 1, awj::GainMapDecodeMode::preserve_both);
  if (!both) return fail(both.error());
  if (!*both || !(**both).gain_map_alternative || (**both).image.width != image.width ||
      (**both).image.height != image.height || (**both).image.bit_depth != 16 ||
      (**both).gain_map_alternative->image.bit_depth != 8)
    return fail("XYB ISO pair failed to decode both renditions.");
  // A 1000-nit uniform neutral image must reconstruct above SDR white.
  for (int c = 0; c < 3; ++c) {
    std::uint16_t half{};
    std::memcpy(&half, (**both).image.planes[0].bytes.data() + 2 * c, 2);
    const auto nits = half_reference(half) * 203.f;
    if (!std::isfinite(nits) || std::abs(nits - actual_peak) > 0.08f * actual_peak)
      return fail("XYB HDR reconstruction did not recover the original neutral luminance.");
  }
  auto damaged = bytes;
  damaged[base.mpf.data() - bytes.data() + base.mpf.size() - 5] ^= std::byte{1};
  if (awj::probe_jpeg_gain_map_dimensions(damaged)) return fail("Broken XYB MPF offset accepted.");
  damaged = bytes;
  damaged[gain.iso.data() - bytes.data() + 28] = std::byte{1};
  if (awj::decode_jpeg_gain_map(damaged)) return fail("Broken XYB ISO version accepted.");
  damaged = bytes;
  damaged.pop_back();
  if (awj::decode_jpeg_gain_map(damaged)) return fail("Truncated XYB gain map accepted.");
  return 0;
}

awj::GainMapAlternative independent_sdr(std::size_t width, std::size_t height) {
  awj::ImageBuffer image{.width = width, .height = height, .pixel_format = awj::PixelFormat::rgba,
      .bit_depth = 8, .source_info = awj::ImageSourceInfo{.pixel_format = awj::PixelFormat::rgba,
          .bit_depth = 8, .color_primaries = 1, .transfer_characteristics = 13,
          .matrix_coefficients = 0, .color_range = 1}};
  image.planes.push_back({std::vector<std::byte>(width * height * 4), width * 4});
  for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
    const auto rgb = x < width / 2 ? std::array{24u, 180u, 40u} : std::array{35u, 45u, 210u};
    auto* pixel = image.planes[0].bytes.data() + y * image.planes[0].stride + x * 4;
    for (std::size_t c = 0; c < 3; ++c) pixel[c] = std::byte(rgb[c]);
    pixel[3] = std::byte{255};
  }
  return {.image = std::move(image), .main_hdr_headroom_log2 = std::log2(1000.0F / 203.0F),
      .alternate_hdr_headroom_log2 = 0};
}
float rgb_distance(const awj::ImageBuffer& a, const awj::ImageBuffer& b) {
  if (a.width != b.width || a.height != b.height || a.bit_depth != 8 || b.bit_depth != 8 ||
      a.pixel_format != awj::PixelFormat::rgba || b.pixel_format != awj::PixelFormat::rgba)
    return std::numeric_limits<float>::infinity();
  float total{}; std::size_t count{};
  for (std::size_t y = 2; y + 2 < a.height; ++y) for (std::size_t x = 2; x + 2 < a.width; ++x) {
    if (x + 2 >= a.width / 2 && x < a.width / 2 + 2) continue;
    const auto* pa = a.planes[0].bytes.data() + y * a.planes[0].stride + x * 4;
    const auto* pb = b.planes[0].bytes.data() + y * b.planes[0].stride + x * 4;
    for (std::size_t c = 0; c < 3; ++c) {
      total += std::abs(std::to_integer<int>(pa[c]) - std::to_integer<int>(pb[c])); ++count;
    }
  }
  return count ? total / static_cast<float>(count) : std::numeric_limits<float>::infinity();
}
// Check the encoded gains independently of our HDR decoder. If both paths
// crush the same shadow values, a round trip can conceal an inflated gain.
int check_xyb_shadow_gains(awj::NativeEncodeSettings settings) {
  // Dark sRGB (16, 15, 10), with a small lift in the linear BT.2020 rendition.
  auto hdr = fixture(203, {0.0057F, 0.0054F, 0.0037F}, 32, 24);
  auto sdr = independent_sdr(hdr.width, hdr.height);
  auto& pixels = sdr.image.planes[0].bytes;
  for (std::size_t i = 0; i < pixels.size(); i += 4) {
    pixels[i] = std::byte{16};
    pixels[i + 1] = std::byte{15};
    pixels[i + 2] = std::byte{10};
  }
  settings.gain_map_alternative = &sdr;
  for (const auto mode : {awj::GainMapMode::auto16, awj::GainMapMode::auto4, awj::GainMapMode::auto_full}) {
    settings.gain_map = mode;
    auto encoded = awj::encode_hdr_jpeg(hdr, settings);
    if (!encoded) return fail(encoded.error());
    const auto& bytes = encoded->encoded.bytes;
    auto parsed = awj::gain_map_detail::probe_jpeg(bytes, {});
    if (!parsed || !*parsed || !(**parsed).xyb) return fail("Missing XYB shadow gain map.");
    const auto& meta = (**parsed).xyb->metadata;
    for (int c = 0; c < 3; ++c) {
      if (meta.min_content_boost[c] < 0.5F || meta.max_content_boost[c] > 2.0F)
        return fail("Near-unity shadow gain distorted by the XYB reference transform.");
    }
    auto base = awj::decode_jpeg_gain_map(bytes, {}, 1, awj::GainMapDecodeMode::sdr_only);
    if (!base || !*base || rgb_distance((**base).image, sdr.image) > 2.0F)
      return fail("XYB SDR decoding crushed near-black RGB values.");
  }
  return 0;
}

int check_existing_sdr_pair(awj::NativeEncodeSettings settings) {
  auto source = fixture(1000, {1, 1, 1}, 32, 24);
  auto alternative = independent_sdr(source.width, source.height);
  const auto source_bytes = source.planes[0].bytes, sdr_bytes = alternative.image.planes[0].bytes;
  auto prepared = awj::hdr::prepare_tone_map(source);
  if (!prepared) return fail(prepared.error());
  auto old_tone = awj::hdr::tone_map_to_sdr_srgb(source, *prepared, 8, {}, settings.resources);
  if (!old_tone) return fail(old_tone.error());
  if (rgb_distance(alternative.image, *old_tone) < 50)
    return fail("Existing-SDR fixture is too similar to a newly tone-mapped HDR base.");
  settings.quality = 100;
  settings.chroma_mode = awj::ChromaMode::yuv444;
  settings.gain_map_alternative = &alternative;
  awj::JpegImageDecoder decoder;
  for (const bool strip : {false, true}) {
    settings.strip_metadata = strip;
    auto encoded = awj::encode_hdr_jpeg(source, settings);
    if (!encoded) return fail(encoded.error());
    auto parsed = probe(encoded->encoded.bytes);
    if (!parsed || !uhdr_dec_get_gainmap_metadata(parsed->get()))
      return fail("Optional metadata stripping removed the necessary ISO JPEG pair.");
    auto low = decoder.decode_memory(encoded->encoded.bytes, "existing SDR JPEG base",
        {.copy_metadata_payloads = false, .gain_map_mode = awj::GainMapDecodeMode::sdr_only});
    auto high = decoder.decode_memory(encoded->encoded.bytes, "existing SDR JPEG HDR",
        {.copy_metadata_payloads = false, .gain_map_mode = awj::GainMapDecodeMode::hdr_only});
    auto both = decoder.decode_memory(encoded->encoded.bytes, "existing SDR JPEG pair",
        {.copy_metadata_payloads = false, .gain_map_mode = awj::GainMapDecodeMode::preserve_both});
    if (!low || !high || !both) return fail(!low ? low.error() : !high ? high.error() : both.error());
    if (low->gain_map_alternative || high->gain_map_alternative || !both->gain_map_alternative)
      return fail("JPEG rendition selection did not honor hdr_only/sdr_only/preserve_both.");
    if (!low->image.source_info || low->image.source_info->has_hdr_metadata ||
        low->image.source_info->color_primaries != 1 || low->image.source_info->transfer_characteristics != 13 ||
        !high->image.source_info || !high->image.source_info->has_hdr_metadata ||
        (high->image.source_info->color_primaries != 1 && high->image.source_info->color_primaries != 9 &&
         high->image.source_info->color_primaries != 12) || high->image.source_info->transfer_characteristics != 8 ||
        high->image.sample_representation != awj::SampleRepresentation::ieee_half_float)
      return fail("JPEG SDR-base/HDR-map CICP direction changed.");
    const auto& retained = *both->gain_map_alternative;
    if (retained.main_hdr_headroom_log2 <= retained.alternate_hdr_headroom_log2 ||
        retained.alternate_hdr_headroom_log2 != 0 ||
        retained.image.planes[0].bytes != low->image.planes[0].bytes ||
        both->image.planes[0].bytes != high->image.planes[0].bytes)
      return fail("JPEG preserve_both lost an endpoint or reversed ISO headroom.");
    if (rgb_distance(low->image, alternative.image) > 6 || rgb_distance(low->image, *old_tone) < 40)
      return fail("JPEG encoder replaced the source's green/blue SDR with a new gray tone map.");
    if (source.planes[0].bytes != source_bytes || alternative.image.planes[0].bytes != sdr_bytes)
      return fail("Borrowed HDR/SDR pair was modified by JPEG encoding.");
  }
  auto mismatched = alternative;
  --mismatched.image.width;
  settings.gain_map_alternative = &mismatched;
  if (awj::encode_hdr_jpeg(source, settings)) return fail("Mismatched source SDR was silently replaced by a new tone map.");
  return 0;
}

int check_threaded_canonical() {
  const awj::ResourcePlan serial{.file_parallelism = 1, .encoder_threads_per_file = 1, .global_thread_budget = 1};
  const awj::ResourcePlan parallel{.file_parallelism = 2, .encoder_threads_per_file = 7, .global_thread_budget = 8};
  auto image = fixture(1000, {1, 1, 1}, 257, 257);
  image.alpha_mode = awj::AlphaMode::straight;
  for (std::size_t y = 0; y < image.height; ++y) for (std::size_t x = 0; x < image.width; ++x)
    for (std::size_t c = 0; c < 4; ++c) {
      const float value = c == 3 ? static_cast<float>((x + y) % 3) * 0.5F :
          static_cast<float>(static_cast<int>((x * 7 + y * 13 + c * 11) % 79) - 3) * 0.125F;
      const auto half = ultrahdr::floatToHalf(value);
      std::memcpy(image.planes[0].bytes.data() + y * image.planes[0].stride + (x * 4 + c) * 2, &half, 2);
    }
  auto prepared = awj::hdr::prepare_tone_map(image, {}, parallel);
  if (!prepared) return fail(prepared.error());
  ultrahdr::uhdr_raw_image_ext_t a(UHDR_IMG_FMT_64bppRGBAHalfFloat, UHDR_CG_BT_2100,
      UHDR_CT_LINEAR, UHDR_CR_FULL_RANGE, 257, 257, 1);
  ultrahdr::uhdr_raw_image_ext_t b(UHDR_IMG_FMT_64bppRGBAHalfFloat, UHDR_CG_BT_2100,
      UHDR_CT_LINEAR, UHDR_CR_FULL_RANGE, 257, 257, 1);
  auto first = awj::jpeg_hdr_detail::fill_canonical_pixels(image, *prepared, a, {}, serial);
  auto second = awj::jpeg_hdr_detail::fill_canonical_pixels(image, *prepared, b, {}, parallel);
  if (!first || !second || first->component_peak != second->component_peak || first->y_peak != second->y_peak)
    return fail("Threaded canonical HDR JPEG changed raw/FP16 component or CIE Y peaks.");
  float expected_peak{};
  for (std::size_t y = 0; y < image.height; ++y) {
    const auto* ra = static_cast<const std::uint16_t*>(a.planes[0]) + y * static_cast<std::size_t>(a.stride[0]) * 4;
    const auto* rb = static_cast<const std::uint16_t*>(b.planes[0]) + y * static_cast<std::size_t>(b.stride[0]) * 4;
    if (std::memcmp(ra, rb, image.width * 8)) return fail("Threaded canonical changed FP16 samples at a block/odd row edge.");
    for (std::size_t x = 0; x < image.width; ++x) for (std::size_t c = 0; c < 4; ++c) {
      std::uint16_t sample{};
      std::memcpy(&sample, image.planes[0].bytes.data() + y * image.planes[0].stride + (x * 4 + c) * 2, 2);
      const float nits = std::max(half_reference(sample) * 1000.0F, 0.0F);
      const auto expected = ultrahdr::floatToHalf(c == 3 ? 1.0F : nits / 203.0F);
      if (ra[x * 4 + c] != expected) return fail("Canonical FP16/opaque-alpha semantics differ from the scalar formula.");
      if (c < 3) expected_peak = std::max({expected_peak, nits, half_reference(expected) * 203.0F});
    }
  }
  if (first->component_peak != expected_peak) return fail("Threaded canonical capacity missed pre-quantized or FP16 peaks.");
  auto tight = parallel; tight.memory_limit_bytes = image.planes[0].bytes.size() + image.width * image.height * 8;
  tight.memory_reservation_bytes = tight.memory_limit_bytes;
  auto bounded = awj::jpeg_hdr_detail::fill_canonical_pixels(image, *prepared, b, {}, tight);
  if (!bounded || bounded->component_peak != first->component_peak || bounded->y_peak != first->y_peak)
    return fail("Canonical control-memory fallback changed the final capacity.");

  awj::NativeEncodeSettings settings; settings.resources = serial;
  auto alternative = independent_sdr(257, 257);
  alternative.image.source_info->color_primaries = 12;
  alternative.image.source_info->transfer_characteristics = 1;
  auto sdr_serial = awj::jpeg_hdr_detail::source_sdr_base(alternative.image, settings, {});
  settings.resources = parallel;
  auto sdr_parallel = awj::jpeg_hdr_detail::source_sdr_base(alternative.image, settings, {});
  if (!sdr_serial || !sdr_parallel || sdr_serial->planes[0].bytes != sdr_parallel->planes[0].bytes)
    return fail("Threaded source-SDR CICP normalization changed JPEG base samples.");

  awj::compat::stop_source during;
  struct Progress {
    const awj::ImageBuffer* image;
    awj::compat::stop_source* stop;
    mutable std::atomic<unsigned> entered{}, completed{}, active{};
  } progress{&image, &during};
  prepared->reader = {.context = &progress,
      .read = [](const void* context, std::size_t x, std::size_t y) noexcept {
        const auto& state = *static_cast<const Progress*>(context);
        state.active.fetch_add(1); state.entered.fetch_add(1);
        const auto rgba = awj::hdr::hdr_detail::read_source_rgba(*state.image, {}, x, y);
        state.stop->request_stop(); state.completed.fetch_add(1); state.active.fetch_sub(1);
        return rgba;
      }};
  auto stopped = awj::jpeg_hdr_detail::fill_canonical_pixels(image, *prepared, b, during.get_token(), parallel);
  if (stopped || !progress.entered.load() || progress.active.load() || progress.entered.load() != progress.completed.load())
    return fail("Canonical conversion returned before canceled borrowed-reader workers joined.");
  if (awj::jpeg_hdr_detail::fill_canonical_pixels(image, *prepared, b, during.get_token(), parallel) ||
      awj::jpeg_hdr_detail::source_sdr_base(alternative.image, settings, during.get_token()))
    return fail("Canonical/source-SDR pre-cancellation was ignored.");
  return 0;
}

}  // namespace

int main() {
  if (const int result = check_threaded_canonical()) return result;
  awj::NativeEncodeSettings settings;
  settings.output_format = awj::OutputFormat::jpg;
  settings.quality = 90;
  settings.chroma_mode = awj::ChromaMode::auto_keep;
  settings.resources = {.file_parallelism = 1, .encoder_threads_per_file = 2, .global_thread_budget = 2,
      .memory_limit_bytes = 0}; // Unlimited is not a zero-byte allowance.
  awj::jpeg_hdr_detail::EngineThreadLimit test_threads(1);
  if (const auto result = check_existing_sdr_pair(settings)) return result;
  auto xyb = settings;
  xyb.jpegli_xyb = true;
  if (const auto result = check_existing_sdr_pair(xyb)) return result;
  if (const auto result = check_xyb_shadow_gains(xyb)) return result;
  for (const auto sampling : {awj::ChromaMode::auto_keep, awj::ChromaMode::yuv444,
                              awj::ChromaMode::yuv422, awj::ChromaMode::yuv420}) {
    xyb.chroma_mode = sampling;
    xyb.strip_metadata = true;
    if (const auto result = check_image(fixture(1000, {1, 1, 1}, 33, 25), xyb)) return result;
  }
  for (const float peak : {0.0F, 80.0F, 100.0F, 203.0F, 215.0F, 1000.0F, 10000.0F}) {
    if (const auto result = check_image(fixture(peak), settings)) return result;
  }
  // Very saturated channels have low CIE Y but must retain full RGB capacity.
  for (const auto color : {std::array{1.0F, 0.0F, 0.0F}, std::array{0.0F, 1.0F, 0.0F}, std::array{0.0F, 0.0F, 1.0F}}) {
    auto source = fixture(1000, color);
    source.source_info->content_light = awj::HdrContentLightMetadata{100, 80};
    if (const auto result = check_image(source, settings)) return result;
  }
  for (const auto cll : {awj::HdrContentLightMetadata{0, 100}, awj::HdrContentLightMetadata{20, 100}, awj::HdrContentLightMetadata{65535, 500}}) {
    auto source = fixture(215); source.source_info->content_light = cll;
    if (const auto result = check_image(source, settings)) return result;
  }
  auto gray = fixture(203); gray.source_info->pixel_format = awj::PixelFormat::gray;
  auto gray_encoded = awj::encode_hdr_jpeg(gray, settings);
  if (!gray_encoded || gray_encoded->diagnostics.applied_chroma != "444") return fail("HDR gray auto was not frozen to base 444 before RGBA relabeling.");
  auto source_422 = fixture(215); source_422.source_info->pixel_format = awj::PixelFormat::yuv422;
  auto encoded_422 = awj::encode_hdr_jpeg(source_422, settings);
  if (!encoded_422 || encoded_422->diagnostics.applied_chroma != "444" || !encoded_422->diagnostics.rendition.tone_mapped)
    return fail("Generated SDR JPEG base did not use its RGB/444 rendition instead of HDR-source 422.");

  auto over = awj::encode_hdr_jpeg(fixture(10001), settings);
  if (over || over.error().find("10000") == std::string::npos) return fail("Out-of-engine-range HDR JPEG did not explicitly reject 10000-nit overflow.");
  for (const float invalid : {-1.0F, 10001.0F, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
    if (awj::jpeg_hdr_detail::capacity_target_peak(invalid)) return fail("Invalid canonical capacity peak was accepted.");
  }
  auto bad = fixture(203); const std::uint16_t nan = 0x7e00u; std::memcpy(bad.planes[0].bytes.data(), &nan, 2);
  if (awj::encode_hdr_jpeg(bad, settings)) return fail("Non-finite canonical input was accepted.");
  awj::compat::stop_source stopped; stopped.request_stop();
  if (awj::encode_hdr_jpeg(fixture(203), settings, stopped.get_token())) return fail("HDR JPEG ignored cancellation.");

  // A dynamic admission ticket can reserve most of the global budget for one
  // image, even when file_parallelism is high. The old limit/parallelism gate
  // rejected this case despite the shared whole-plan reservation fitting.
  auto admitted = fixture(215, {1, 1, 1}, 128, 129);
  auto admitted_settings = settings;
  admitted_settings.resources = {.file_parallelism = 128, .encoder_threads_per_file = 1, .global_thread_budget = 128,
      .memory_limit_bytes = awj::hdr_cost::jpeg_working_set_bytes(admitted.width, admitted.height, 0, 1,
          admitted.planes[0].bytes.size())};
  if (const auto result = check_image(admitted, admitted_settings)) return result;
  auto tight = settings; tight.resources.memory_limit_bytes = 1;
  if (awj::encode_hdr_jpeg(fixture(203), tight)) return fail("Impossible HDR JPEG working-set limit was ignored.");

  uhdr_gainmap_metadata_t invalid{};
  std::fill_n(invalid.min_content_boost, 3, 1.0F); std::fill_n(invalid.max_content_boost, 3, 2.0F);
  std::fill_n(invalid.gamma, 3, 1.0F); invalid.hdr_capacity_min = 1.0F; invalid.hdr_capacity_max = 2.0F;
  if (!awj::jpeg_hdr_detail::valid_gain_metadata(invalid)) return fail("Valid metadata control rejected.");
  invalid.hdr_capacity_max = invalid.hdr_capacity_min;
  if (awj::jpeg_hdr_detail::valid_gain_metadata(invalid)) return fail("Degenerate capacity denominator was accepted.");
  invalid.hdr_capacity_max = std::numeric_limits<float>::infinity();
  if (awj::jpeg_hdr_detail::valid_gain_metadata(invalid)) return fail("Infinite capacity was accepted.");
  invalid.hdr_capacity_max = 2.0F; invalid.gamma[1] = 0;
  if (awj::jpeg_hdr_detail::valid_gain_metadata(invalid)) return fail("Zero metadata gamma denominator was accepted.");
  return 0;
}
