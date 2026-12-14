// The interchange buffer is always packed, straight-alpha linear BT.709.
// Linear samples are normalized only when writing an SDR image to an integer codec.
awj::compat::expected<ImageBuffer, std::string> render_scrgb(
    const ImageBuffer& source, bool hdr_input, bool hdr_output, bool integer_sdr,
    awj::compat::stop_token stop, const ResourcePlan& resources) {
  if (auto valid = pixel_detail::validate(source); !valid) return awj::compat::unexpected{valid.error()};
  if (hdr_input && !hdr_output) {
    auto mapped = convert_image_pixels(source, {.format = PixelFormat::rgba, .bit_depth = 16,
        .preserve_alpha = true, .tone_map_to_sdr = true}, stop, resources);
    if (!mapped || integer_sdr) return mapped;
    return render_scrgb(*mapped, false, false, false, stop, resources);
  }
  const auto dims = image_logical_dimensions(source);
  const auto limit = resource_memory_budget(resources);
  if (!dims[0] || !dims[1] || dims[0] > SIZE_MAX / 8 / dims[1] ||
      (limit && dims[0] > limit / 16 / dims[1]))
    return awj::compat::unexpected{awj::message("scRGB 图像超过内存上限。", "scRGB image exceeds memory limit.")};
  pixel_detail::Reader reader{source};
  if (is_yuv_format(source.pixel_format)) {
    const auto view = pixel_detail::description(source);
    if (!avifGetYUVColorSpaceInfo(&view, &reader.color))
      return awj::compat::unexpected{awj::message("源 YUV 色彩矩阵不受支持。", "Unsupported YUV matrix.")};
  }
  const bool floating = source.sample_representation == SampleRepresentation::ieee_half_float;
  hdr::hdr_detail::SourceTransform transform{};
  const auto* bt709 = pl_raw_primaries_get(PL_COLOR_PRIM_BT_709);
  const auto* primaries = bt709;
  int transfer = 13;
  struct ProfileTransform {
    cmsHTRANSFORM handle{};
    ~ProfileTransform() { if (handle) cmsDeleteTransform(handle); }
  } profile;
  if (hdr_input) {
    auto context = hdr::hdr_detail::make_source_transform(source);
    if (!context) return awj::compat::unexpected{context.error()};
    transform = *context;
    primaries = transform.primaries;
  } else if (!floating) {
    for (const auto& block : source.metadata) {
      if (block.kind != MetadataKind::icc || block.bytes.empty()) continue;
      if (block.bytes.size() > UINT32_MAX || profile.handle)
        return awj::compat::unexpected{awj::message("scRGB 输入的 ICC 配置无效。", "Invalid input ICC profile.")};
      auto input = cmsOpenProfileFromMem(block.bytes.data(), static_cast<cmsUInt32Number>(block.bytes.size()));
      auto output = cmsCreate_sRGBProfile();
      if (input && output && cmsGetColorSpace(input) == cmsSigRgbData)
        profile.handle = cmsCreateTransform(input, TYPE_RGB_FLT, output, TYPE_RGB_FLT,
            INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOCACHE | cmsFLAGS_NOOPTIMIZE);
      if (input) cmsCloseProfile(input);
      if (output) cmsCloseProfile(output);
      if (!profile.handle) return awj::compat::unexpected{awj::message("scRGB 无法转换输入 ICC 配置。", "Cannot convert the input ICC profile to scRGB.")};
    }
    if (!profile.handle && source.source_info) {
      const auto& info = *source.source_info;
      if (const auto* cp = hdr::hdr_detail::primaries_from_cicp(info.color_primaries.value_or(1))) primaries = cp;
      if (info.transfer_characteristics.value_or(2) > 2 || info.transfer_characteristics == 1)
        transfer = *info.transfer_characteristics;
    }
  }
  auto linearize = avifTransferCharacteristicsGetGammaToLinearFunction(static_cast<avifTransferCharacteristics>(transfer));
  auto to_srgb = avifTransferCharacteristicsGetLinearToGammaFunction(AVIF_TRANSFER_CHARACTERISTICS_SRGB);
  if (!linearize || !to_srgb || !primaries || !bt709)
    return awj::compat::unexpected{awj::message("scRGB 无法解析源色彩空间。", "Cannot resolve source color space.")};
  const bool change_gamut = !pl_raw_primaries_equal(primaries, bt709);
  const auto matrix = pl_get_color_mapping_matrix(primaries, bt709, PL_INTENT_RELATIVE_COLORIMETRIC);
  ImageBuffer result;
  result.width = dims[0]; result.height = dims[1]; result.pixel_format = PixelFormat::rgba;
  result.bit_depth = 16;
  result.alpha_mode = source.alpha_mode == AlphaMode::none ? AlphaMode::none : AlphaMode::straight;
  result.sample_representation = integer_sdr ? SampleRepresentation::unorm : SampleRepresentation::ieee_half_float;
  result.source_info = ImageSourceInfo{.pixel_format = PixelFormat::rgba, .bit_depth = 16,
      .color_primaries = 1, .transfer_characteristics = integer_sdr ? 13 : 8, .matrix_coefficients = 0,
      .color_range = 1, .has_hdr_metadata = hdr_output, .color_metadata_source = integer_sdr ? "srgb" : "scrgb-linear"};
  if (!integer_sdr) result.source_info->linear_reference_white_nits = 80.0f;
  auto& plane = result.planes.emplace_back();
  plane.stride = result.width * 8;
  plane.bytes.resize(result.height * plane.stride);
  for (std::size_t y = 0; y < result.height; ++y) {
    auto* row = plane.bytes.data() + y * plane.stride;
    for (std::size_t x = 0; x < result.width; ++x) {
      if ((x & 1023) == 0 && stop.stop_requested()) return awj::compat::unexpected{awj::message("任务已取消。", "Canceled.")};
      const auto pixel = reader(x, y);
      std::array<float, 3> rgb{pixel[0], pixel[1], pixel[2]};
      if (!std::isfinite(pixel[3]) || !hdr::hdr_detail::finite_rgb(rgb))
        return awj::compat::unexpected{awj::message("scRGB 包含非有限值。", "Nonfinite scRGB sample.")};
      if (hdr_input) {
        auto nits = hdr::hdr_detail::linear_nits(rgb, transform);
        if (!nits) return awj::compat::unexpected{nits.error()};
        for (std::size_t c = 0; c < 3; ++c) rgb[c] = (*nits)[c] / 80.0f;
      } else {
        if (profile.handle) cmsDoTransform(profile.handle, rgb.data(), rgb.data(), 1);
        for (auto& v : rgb) {
          if (!floating) v = linearize(v);
          if (hdr_output) v *= 203.0f / 80.0f;
        }
      }
      if (change_gamut) pl_matrix3x3_apply(&matrix, rgb.data());
      for (std::size_t c = 0; c < 4; ++c) {
        float v = c == 3 ? pixel[3] : rgb[c];
        if (!std::isfinite(v) || std::abs(v) > 65504.0f) return awj::compat::unexpected{awj::message("scRGB 超出 FP16 范围。", "scRGB sample exceeds FP16 range.")};
        if (integer_sdr) {
          if (c < 3) v = to_srgb(v);
          hdr::hdr_detail::write_unorm16(row, x * 4 + c, std::clamp(v, 0.0f, 1.0f));
        } else {
          auto bits = geometry_binary16(v);
          row[x * 8 + c * 2] = static_cast<std::byte>(bits & 255);
          row[x * 8 + c * 2 + 1] = static_cast<std::byte>(bits >> 8);
        }
      }
    }
  }
  return result;
}
