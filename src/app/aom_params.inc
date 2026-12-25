// Included in awj.config. Keep raw options until all preset/CLI layers have merged.
using AomParams = std::map<std::string, std::string>;

void merge_aom_params(AomParams& into, const AomParams& overrides) {
  for (const auto& [key, value] : overrides) into.insert_or_assign(key, value);
}

std::string format_aom_params(const AomParams& params) {
  std::string result;
  for (const auto& [key, value] : params) {
    if (!result.empty()) result += ':';
    result += key + "=" + value;
  }
  return result;
}

awj::compat::expected<AomParams, std::string> parse_aom_params(std::string_view text) {
  AomParams params;
  // Only accept unprefixed scalar options. No per-plane prefixes, external
  // files, rate guides or multi-pass logs, including in memory-only SDK calls.
  constexpr std::string_view file_options[]{
      "film-grain-table", "vmaf-model-path", "partition-info-path",
      "rate-distribution-info", "enable-rate-guide-deltaq", "two-pass-input",
      "two-pass-output", "second-pass-log", "passes", "fpf"};
  for (;;) {
    const auto end = text.find(':');
    const auto pair = text.substr(0, end);
    const auto eq = pair.find('=');
    const auto key = pair.substr(0, eq);
    const auto value = eq == std::string_view::npos ? std::string_view{} : pair.substr(eq + 1);
    if (key.empty() || key.front() < 'a' || key.front() > 'z' ||
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") != std::string_view::npos ||
        value.empty() || value.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_+.-") != std::string_view::npos) {
      return awj::compat::unexpected{message_format(
          "--aom-params 格式错误「{}」，请使用 key=value:key=value。",
          "Invalid --aom-params entry '{}'. Use key=value:key=value.", pair)};
    }
    for (auto blocked : file_options) {
      if (key == blocked) return awj::compat::unexpected{message_format(
          "--aom-params 不允许外部文件或多遍选项 {}。",
          "--aom-params does not allow file or multi-pass option {}.", key)};
    }
    if (key == "sb-size" && value != "64" && value != "128" && value != "dynamic")
      return awj::compat::unexpected{message("sb-size 只支持 64、128 或 dynamic。",
                                             "sb-size accepts 64, 128 or dynamic.")};
    params.insert_or_assign(std::string{key}, std::string{value});
    if (end == std::string_view::npos) break;
    text.remove_prefix(end + 1);
  }
  return params;
}
