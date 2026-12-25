// Included in awj.avif_aom_codec. Let the pinned libaom parse its own option
// vocabulary, including enum spellings. This probe never submits an image.
awj::compat::expected<void, std::string> validate_aom_params(const AppConfig& config) {
  if (config.output_format != OutputFormat::avif || config.aom_params.empty()) return {};
  aom_codec_enc_cfg_t cfg{};
  auto* iface = aom_codec_av1_cx();
  if (aom_codec_enc_config_default(iface, &cfg, AOM_USAGE_GOOD_QUALITY) != AOM_CODEC_OK)
    return awj::compat::unexpected{"AOM encoder configuration unavailable"};
  cfg.g_w = cfg.g_h = 64;
  cfg.g_threads = 1;
  cfg.g_lag_in_frames = 0;
  cfg.rc_end_usage = AOM_Q;
  aom_codec_ctx_t codec{};
  if (aom_codec_enc_init(&codec, iface, &cfg, 0) != AOM_CODEC_OK)
    return awj::compat::unexpected{"AOM option validation initialization failed"};
  struct Cleanup {
    aom_codec_ctx_t* codec;
    ~Cleanup() { aom_codec_destroy(codec); }
  } cleanup{&codec};
  for (const auto& [key, value] : config.aom_params) {
    // libavif consumes end-usage before aom_codec_enc_init.
    if (key == "end-usage") {
      if (value == "q" || value == "cq" || value == "vbr" || value == "cbr" ||
          value == "0" || value == "1" || value == "2" || value == "3") continue;
      return awj::compat::unexpected{"Invalid AOM end-usage=" + value};
    }
    if (aom_codec_set_option(&codec, key.c_str(), value.c_str()) != AOM_CODEC_OK) {
      const auto* detail = aom_codec_error_detail(&codec);
      return awj::compat::unexpected{message_format("AOM 参数 {}={} 无效，{}",
          "Invalid AOM option {}={}. {}", key, value, detail ? detail : aom_codec_error(&codec))};
    }
  }
  return {};
}

struct AomOptions {
  AomParams params;
  std::string warning;

  void ignore(const char* key, const char* reason) {
    auto it = params.find(key);
    if (it == params.end()) return;
    if (!warning.empty()) warning += " ";
    warning += message_format("已忽略 AOM 参数 {}={}（{}）。", "Ignored AOM {}={} ({}).",
                              key, it->second, reason);
    params.erase(it);
  }

  awj::compat::expected<void, std::string> apply(avifEncoder* encoder) const {
    // tune initializes a bundle of options (including deltaq-mode). Write
    // it first, independently of the order of CLI tokens or JSON members.
    const auto set = [&](const auto& entry) -> awj::compat::expected<void, std::string> {
      const auto& [key, value] = entry;
      const auto status = avifEncoderSetCodecSpecificOption(encoder, key.c_str(), value.c_str());
      if (status != AVIF_RESULT_OK)
        return awj::compat::unexpected{awj::compat::format("AVIF AOM {}={} ({})",
            key, value, avif_error(status, encoder))};
      return {};
    };
    auto tune = params.find("tune");
    if (tune == params.end()) tune = params.find("color:tune");
    if (tune != params.end()) {
      if (auto ok = set(*tune); !ok) return ok;
    }
    for (auto it = params.begin(); it != params.end(); ++it) {
      if (it != tune) {
        if (auto ok = set(*it); !ok) return ok;
      }
    }
    return {};
  }
};

AomOptions resolve_aom_options(const NativeEncodeSettings& settings, bool lossless, bool animation) {
  AomOptions result{settings.aom_params, {}};
  auto& params = result.params;
  const auto* managed = message("AWJ 显式设置优先", "explicit AWJ setting");
  const auto* invariant = message("与 AVIF 输出配置冲突", "incompatible with the AVIF output");
  if (settings.speed_explicit) result.ignore("cpu-used", managed);
  if (settings.quality_explicit || lossless) result.ignore("cq-level", managed);
  // Keep the container, coded pixels, resource plan and lossless contract in sync.
  for (auto key : {"end-usage", "lossless", "resize-mode", "color-primaries",
                   "transfer-characteristics", "matrix-coefficients", "chroma-sample-position",
                   "color-range", "monochrome", "chroma-subsampling-x", "chroma-subsampling-y"})
    result.ignore(key, invariant);
  if (lossless) {
    for (auto key : {"aq-mode", "deltaq-mode", "deltaq-strength", "delta-lf-mode", "sb-qp-sweep",
                     "denoise-noise-level", "noise-sensitivity", "film-grain-test", "enable-chroma-deltaq"})
      result.ignore(key, message("无损编码", "lossless encoding"));
  }
  // libaom d05298bb writes delta LF with a grid index into the smaller
  // mi_alloc array when the minimum partition is larger than 4x4.
  if (auto lf = params.find("delta-lf-mode"); lf != params.end() && lf->second != "0")
    result.ignore("delta-lf-mode", message("当前 libaom 开启此项可能导致大图编码崩溃",
                                         "the bundled libaom can crash on large images with this option enabled"));
  if (!animation) {
    const bool threaded = codec_thread_count(per_file_thread_budget(settings.resources)) > 1;
    if (!threaded && params.contains("row-mt") && params.at("row-mt") != "0")
      result.ignore("row-mt", invariant);
    params.try_emplace("row-mt", threaded ? "1" : "0");
    if (!lossless) {
      if (settings.avif_tune_iq && !params.contains("tune")) params.emplace("color:tune", "iq");
      params.try_emplace("deltaq-strength", "125");
    }
  } else if (!lossless && settings.avif_animation_tune != AvifAnimationTune::automatic) {
    result.ignore("tune", managed);
    params.emplace("color:tune", settings.avif_animation_tune == AvifAnimationTune::ssim ? "ssim" : "psnr");
  }

  // AV1's explicit 128 setting bypasses libaom's automatic 64x64 choice.
  // Variance Boost asserts 64x64 even at zero strength.
  if (params.contains("sb-size") && params.at("sb-size") == "128") {
    const auto tune = params.contains("tune") ? params.at("tune") :
        params.contains("color:tune") ? params.at("color:tune") : "";
    const auto numeric_tune = std::strtol(tune.c_str(), nullptr, 10);
    const bool iq = tune == "iq" || tune == "ssimulacra2" || numeric_tune == 10 || numeric_tune == 11;
    const bool variance_boost = params.contains("deltaq-mode") ?
        std::strtol(params.at("deltaq-mode").c_str(), nullptr, 10) == 6 : iq;
    if (variance_boost)
      result.ignore("sb-size", message("方差增强仅支持 64×64", "Variance Boost requires 64x64"));
  }
  return result;
}
