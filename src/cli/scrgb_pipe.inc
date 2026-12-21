awj::compat::expected<std::uint32_t, std::string> parse_dimension(
    std::wstring_view value) {
  if (value.empty() || value.size() > 10) {
    return awj::compat::unexpected{awj::message("scRGB 尺寸必须是正整数。", "scRGB dimensions must be positive integers.")};
  }
  std::uint64_t parsed = 0;
  for (const wchar_t ch : value) {
    if (ch < L'0' || ch > L'9' ||
        parsed > (std::numeric_limits<std::uint32_t>::max() -
                  static_cast<std::uint32_t>(ch - L'0')) /
                     10u) {
      return awj::compat::unexpected{awj::message("scRGB 尺寸必须是 1 到 4294967295 的整数。", "scRGB dimensions must be between 1 and 4294967295.")};
    }
    parsed = parsed * 10u + static_cast<std::uint32_t>(ch - L'0');
  }
  if (parsed == 0) return awj::compat::unexpected{awj::message("scRGB 尺寸不能为零。", "scRGB dimensions cannot be zero.")};
  return static_cast<std::uint32_t>(parsed);
}

struct FrameSpec {
  std::uint32_t width{}, height{};
};
struct PipeOptions {
  std::optional<FrameSpec> input;
  bool raw_output{}, encoded_output{};
  std::optional<bool> input_hdr, output_hdr;
  bool active() const { return input || raw_output || encoded_output; }
};

std::optional<bool> primary_display_hdr() {
#ifdef _WIN32
  using Microsoft::WRL::ComPtr;
  ComPtr<IDXGIFactory1> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return {};
  const auto primary = MonitorFromPoint(POINT{}, MONITOR_DEFAULTTOPRIMARY);
  for (UINT a = 0;; ++a) {
    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(factory->EnumAdapters1(a, &adapter))) break;
    for (UINT i = 0;; ++i) {
      ComPtr<IDXGIOutput> output;
      if (FAILED(adapter->EnumOutputs(i, &output))) break;
      ComPtr<IDXGIOutput6> current;
      DXGI_OUTPUT_DESC1 desc{};
      if (SUCCEEDED(output.As(&current)) && SUCCEEDED(current->GetDesc1(&desc)) &&
          desc.AttachedToDesktop && desc.Monitor == primary)
        return desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    }
  }
#elif defined(AWJ_CLI_DRM)
  // KMS has no cross-desktop primary monitor. Only infer a range if all
  // active connectors agree. EDID capability alone is never sufficient.
  std::optional<bool> range;
  std::error_code ec;
  for (std::filesystem::directory_iterator it("/dev/dri", ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->path().filename().string().starts_with("card")) continue;
    struct Device {
      int fd;
      ~Device() { if (fd >= 0) close(fd); }
    } device{open(it->path().c_str(), O_RDONLY | O_CLOEXEC)};
    const int fd = device.fd;
    if (fd < 0) return {};
    drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);
    std::unique_ptr<drmModeRes, decltype(&drmModeFreeResources)> res(
        drmModeGetResources(fd), drmModeFreeResources);
    if (!res) continue;
    for (int i = 0; i < res->count_connectors; ++i) {
      std::unique_ptr<drmModeConnector, decltype(&drmModeFreeConnector)> conn(
          drmModeGetConnectorCurrent(fd, res->connectors[i]), drmModeFreeConnector);
      if (!conn || conn->connection != DRM_MODE_CONNECTED || !conn->encoder_id) continue;
      std::unique_ptr<drmModeEncoder, decltype(&drmModeFreeEncoder)> enc(
          drmModeGetEncoder(fd, conn->encoder_id), drmModeFreeEncoder);
      if (!enc || !enc->crtc_id) continue;
      std::unique_ptr<drmModeCrtc, decltype(&drmModeFreeCrtc)> crtc(
          drmModeGetCrtc(fd, enc->crtc_id), drmModeFreeCrtc);
      if (!crtc || !crtc->mode_valid) continue;
      bool hdr = false;
      for (int j = 0; j < conn->count_props; ++j) {
        std::unique_ptr<drmModePropertyRes, decltype(&drmModeFreeProperty)> prop(
            drmModeGetProperty(fd, conn->props[j]), drmModeFreeProperty);
        if (!prop || std::string_view(prop->name) != "HDR_OUTPUT_METADATA" || !conn->prop_values[j]) continue;
        std::unique_ptr<drmModePropertyBlobRes, decltype(&drmModeFreePropertyBlob)> blob(
            drmModeGetPropertyBlob(fd, static_cast<std::uint32_t>(conn->prop_values[j])), drmModeFreePropertyBlob);
        if (!blob || !blob->data || blob->length < sizeof(hdr_output_metadata)) return {};
        const auto* meta = static_cast<const hdr_output_metadata*>(blob->data);
        if (meta->metadata_type != 0) return {};
        const auto eotf = meta->hdmi_metadata_type1.eotf;
        hdr = eotf == 2 || eotf == 3; // CTA-861 PQ or HLG
      }
      if (range && *range != hdr) return {};
      range = hdr;
    }
  }
  if (!ec) return range;
#endif
  return {};
}

awj::compat::expected<PipeOptions, std::string> extract_pipe_options(std::vector<std::wstring>& args) {
  PipeOptions result;
  std::vector<std::wstring> filtered;
  bool input = false, output = false, in_range = false, out_range = false;
  for (std::size_t i = 0; i < args.size(); ++i) {
    auto option = args[i];
    awj::compat::ranges::transform(option, option.begin(), [](wchar_t c){ return static_cast<wchar_t>(std::towlower(c)); });
    if (option == L"--stdout-scrgb") {
      if (result.raw_output) return awj::compat::unexpected{awj::message("重复的 --stdout-scrgb。", "Duplicate --stdout-scrgb.")};
      result.raw_output = true;
    } else if (option == L"--stdin-scrgb") {
      if (result.input || ++i >= args.size()) return awj::compat::unexpected{awj::message("--stdin-scrgb 需要唯一的 WxH。", "--stdin-scrgb requires a single WxH.")};
      const auto at = args[i].find_first_of(L"xX");
      if (at == std::wstring::npos) return awj::compat::unexpected{awj::message("--stdin-scrgb 尺寸应为 WxH。", "--stdin-scrgb expects WxH.")};
      const auto size = std::wstring_view{args[i]};
      auto w = parse_dimension(size.substr(0, at)), h = parse_dimension(size.substr(at + 1));
      if (!w || !h) return awj::compat::unexpected{!w ? w.error() : h.error()};
      result.input = FrameSpec{*w, *h};
    } else if (option == L"--in-range" || option == L"--out-range") {
      const bool in = option == L"--in-range";
      if (std::exchange(in ? in_range : out_range, true) || ++i >= args.size())
        return awj::compat::unexpected{awj::message("动态范围选项需要唯一的 auto、sdr 或 hdr。", "Specify each range once with auto, sdr or hdr.")};
      auto& range = in ? result.input_hdr : result.output_hdr;
      if (args[i] == L"sdr") range = false;
      else if (args[i] == L"hdr") range = true;
      else if (args[i] != L"auto") return awj::compat::unexpected{awj::message("动态范围只支持 auto、sdr、hdr。", "Range must be auto, sdr or hdr.")};
    } else {
      if (option == L"-i" || option == L"--input") input = true;
      if (option == L"-o" || option == L"--output") {
        output = true;
        result.encoded_output = i + 1 < args.size() && args[i + 1] == L"-";
      }
      filtered.push_back(std::move(args[i]));
      if (awj::cli_takes_value(option) && i + 1 < args.size()) filtered.push_back(std::move(args[++i]));
    }
  }
  if (input && result.input) return awj::compat::unexpected{awj::message("--stdin-scrgb 不能与 --input 同时使用。", "--stdin-scrgb conflicts with --input.")};
  if (result.raw_output && output) return awj::compat::unexpected{awj::message("--stdout-scrgb 不能与 --output 同时使用。", "--stdout-scrgb conflicts with --output.")};
  if (!result.input && !result.raw_output && (in_range || out_range))
    return awj::compat::unexpected{awj::message("--in-range 和 --out-range 仅适用于 scRGB 管道。", "--in-range and --out-range require an scRGB pipe.")};
  if (result.active() && !input && !result.input) return awj::compat::unexpected{awj::message("管道模式需要一个输入。", "Pipe mode requires one input.")};
  args = std::move(filtered);
  return result;
}

#ifndef AWJ_SDK_BUILD
#ifdef _WIN32
// Redirected standard handles are synchronous. Interrupt only the current
// operation, including a stop racing the short interval before kernel entry.
template<class Operation>
DWORD pipe_io(awj::compat::stop_token stop, Operation operation) {
  const auto id = GetCurrentThreadId();
  std::atomic_bool pending{false};
  std::stop_callback interrupt{stop, [&pending, id] {
    if (!pending.load()) return;
    UniqueWin32Handle thread{OpenThread(THREAD_TERMINATE, FALSE, id)};
    if (!thread) return;
    while (pending.load() && !CancelSynchronousIo(thread.get())) {
      if (GetLastError() != ERROR_NOT_FOUND) break;
      std::this_thread::yield();
    }
  }};
  pending.store(true);
  DWORD error = ERROR_OPERATION_ABORTED;
  if (!stop.stop_requested()) error = operation() ? ERROR_SUCCESS : GetLastError();
  pending.store(false);
  return error;
}
#endif

awj::compat::expected<int, std::string> write_binary(std::span<const std::byte> bytes, awj::compat::stop_token stop) {
#ifdef _WIN32
  auto output = GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD mode{};
  if (!output || output == INVALID_HANDLE_VALUE || GetConsoleMode(output, &mode))
    return awj::compat::unexpected{awj::message("请将二进制 stdout 重定向到文件或管道。", "Redirect binary stdout to a file or pipe.")};
#else
  if (isatty(STDOUT_FILENO)) return awj::compat::unexpected{awj::message("请将二进制 stdout 重定向到文件或管道。", "Redirect binary stdout to a file or pipe.")};
  std::signal(SIGPIPE, SIG_IGN);
#endif
  while (!bytes.empty()) {
    if (stop.stop_requested()) return awj::compat::unexpected{awj::message("任务已取消。", "Canceled.")};
    const auto count = std::min<std::size_t>(bytes.size(), 65536);
#ifdef _WIN32
    DWORD written{};
    const auto error = pipe_io(stop, [&] {
      return WriteFile(output, bytes.data(), static_cast<DWORD>(count), &written, nullptr);
    });
    if (stop.stop_requested()) return awj::compat::unexpected{awj::message("任务已取消。", "Canceled.")};
    if (error != ERROR_SUCCESS || !written)
      return awj::compat::unexpected{awj::message("写入二进制 stdout 失败。", "Failed to write binary stdout.")};
#else
    pollfd descriptor{STDOUT_FILENO, POLLOUT, 0};
    auto ready = poll(&descriptor, 1, 50);
    if (!ready || (ready < 0 && errno == EINTR)) continue;
    if (ready < 0 || (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)))
      return awj::compat::unexpected{awj::message("二进制 stdout 管道不可写。", "Binary stdout is not writable.")};
    const auto written = write(STDOUT_FILENO, bytes.data(), std::min<std::size_t>(count, 4096));
    if (written < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (written <= 0) return awj::compat::unexpected{awj::message("写入二进制 stdout 失败。", "Failed to write binary stdout.")};
#endif
    bytes = bytes.subspan(static_cast<std::size_t>(written));
  }
  return 0;
}

awj::compat::expected<std::size_t, std::string> read_stdin_bytes(std::span<std::byte> bytes, awj::compat::stop_token stop) {
#ifndef _WIN32
  if (isatty(STDIN_FILENO)) return awj::compat::unexpected{awj::message("scRGB stdin 必须来自二进制管道或文件。", "scRGB stdin requires a binary pipe or file.")};
  while (!stop.stop_requested()) {
    pollfd descriptor{STDIN_FILENO, POLLIN, 0};
    auto ready = poll(&descriptor, 1, 50);
    if (!ready || (ready < 0 && errno == EINTR)) continue;
    if (ready < 0) return awj::compat::unexpected{awj::message("查询 scRGB stdin 管道失败。", "Could not query the scRGB input pipe.")};
    auto count = read(STDIN_FILENO, bytes.data(), std::min<std::size_t>(bytes.size(), 65536));
    if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (count < 0) return awj::compat::unexpected{awj::message("读取 scRGB stdin 失败。", "Could not read scRGB stdin.")};
    return static_cast<std::size_t>(count);
  }
#else
  const auto input = GetStdHandle(STD_INPUT_HANDLE);
  if (!input || input == INVALID_HANDLE_VALUE) return awj::compat::unexpected{awj::message("stdin 句柄无效。", "Invalid stdin handle.")};
  const auto type = GetFileType(input);
  if (type != FILE_TYPE_PIPE && type != FILE_TYPE_DISK) return awj::compat::unexpected{awj::message("scRGB stdin 必须来自二进制管道或文件。", "scRGB stdin requires a binary pipe or file.")};
  const auto count = static_cast<DWORD>(std::min<std::size_t>(bytes.size(), 65536));
  DWORD received{};
  const auto error = pipe_io(stop, [&] { return ReadFile(input, bytes.data(), count, &received, nullptr); });
  if (stop.stop_requested()) return awj::compat::unexpected{awj::message("任务已取消。", "Canceled.")};
  if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF) return 0;
  if (error != ERROR_SUCCESS) return awj::compat::unexpected{awj::message("读取 scRGB stdin 失败。", "Could not read scRGB stdin.")};
  return static_cast<std::size_t>(received);
#endif
  return awj::compat::unexpected{awj::message("任务已取消。", "Canceled.")};
}

#endif  // !AWJ_SDK_BUILD

template<class Read>
awj::compat::expected<awj::ImageDecodeResult, std::string> read_frame(
    const FrameSpec& spec, std::uint64_t memory_limit_bytes, awj::compat::stop_token stop, Read& read_input) {
  const auto stride = static_cast<std::uint64_t>(spec.width) * 8;
  const auto maximum = std::min<std::uint64_t>(awj::encoding_defaults::effective_max_input_file_bytes(), SIZE_MAX);
  if (!stride || !spec.height || stride > maximum || spec.height > maximum / stride ||
      (memory_limit_bytes && spec.height > memory_limit_bytes / stride))
    return awj::compat::unexpected{awj::message("scRGB stdin 帧超过输入或配置内存上限。", "scRGB frame exceeds the input size or memory limit.")};
  awj::ImageDecodeResult decoded;
  decoded.decoder_id = "stdin-scrgb";
  auto& image = decoded.image;
  image.width = spec.width; image.height = spec.height;
  image.pixel_format = awj::PixelFormat::rgba; image.bit_depth = 16;
  image.alpha_mode = awj::AlphaMode::straight;
  image.sample_representation = awj::SampleRepresentation::ieee_half_float;
  image.source_info = awj::ImageSourceInfo{.pixel_format = awj::PixelFormat::rgba, .bit_depth = 16,
      .color_primaries = 1, .transfer_characteristics = 8, .matrix_coefficients = 0, .color_range = 1,
      .has_hdr_metadata = true, .color_metadata_source = "scrgb-linear", .linear_reference_white_nits = 80};
  image.planes.resize(1);
  auto& plane = image.planes[0]; plane.stride = static_cast<std::size_t>(stride);
  plane.bytes.resize(static_cast<std::size_t>(stride * spec.height));
  std::size_t offset{};
  while (offset < plane.bytes.size()) {
    auto received = read_input(std::span{plane.bytes}.subspan(offset), stop);
    if (!received) return awj::compat::unexpected{received.error()};
    if (!*received) return awj::compat::unexpected{awj::message("scRGB stdin 数据短于声明的单帧。", "Truncated scRGB frame.")};
    offset += *received;
  }
  std::byte extra{};
  auto tail = read_input({&extra, 1}, stop);
  if (!tail) return awj::compat::unexpected{tail.error()};
  if (*tail) return awj::compat::unexpected{awj::message("scRGB stdin 数据长于声明的单帧；多帧请使用 awj-stream。", "Trailing data after the scRGB frame. Use awj-stream for multiple frames.")};
  return decoded;
}

// The SDK supplies bounded buffers and a message sink instead of process handles.
template<class Read, class Write, class Notify>
awj::compat::expected<int, std::string> run_pipe_io(const PipeOptions& spec, awj::AppConfig config,
    awj::compat::stop_token stop, Read read_input, Write write_output, Notify notify,
    std::uint64_t frame_limit = UINT64_MAX) {
  if (config.output_dir.empty() && !spec.raw_output)
    return awj::compat::unexpected{awj::message("--stdin-scrgb 需要 --output 或 --stdout-scrgb。", "--stdin-scrgb requires --output or --stdout-scrgb.")};
  if (spec.input && config.output_template.find(L"{sha256") != std::wstring::npos && !spec.raw_output && !spec.encoded_output)
    return awj::compat::unexpected{awj::message("内存输入不支持 SHA-256 文件模板。", "Memory input cannot use a file SHA-256 template.")};
  if (auto frozen = awj::freeze_operation_memory_policy(config); !frozen) return awj::compat::unexpected{frozen.error()};
  const awj::encoding_defaults::ScopedMemoryPolicy memory_scope{*config.runtime_memory_policy};
  const auto budget = awj::checked_effective_memory_limit(config);
  if (!budget) return awj::compat::unexpected{budget.error()};
  const auto memory_limit = *budget;
  // Explicit SDR input selects the authored SDR even when the user then
  // promotes it to HDR. For SDR output always prefer the original SDR end.
  const bool prefer_sdr = spec.input_hdr == false || spec.output_hdr == false;
  const awj::DecoderRegistryOptions options{.allow_wic_fallback = config.allow_wic_fallback,
      .decode_threads = config.max_jobs, .stop_token = stop, .native_pixels = true,
      .gain_map_mode = spec.raw_output ? (prefer_sdr ? awj::GainMapDecodeMode::sdr_only : awj::GainMapDecodeMode::hdr_only)
          : awj::gain_map_mode_for_output(config.output_format, config.gain_map)};
  auto range_hint = awj::ImageDynamicRangeHint::unknown;
  if (!spec.input) {
    auto dims = awj::probe_image_dimensions_for_path(config.input_path, options);
    if (!dims) return awj::compat::unexpected{dims.error()};
    if (dims->decoded_storage_bytes > frame_limit)
      return awj::compat::unexpected{awj::message("图像超过单帧预算。", "Image exceeds the frame budget.")};
    range_hint = dims->source_dynamic_range;
    if (memory_limit && dims->height && dims->width > memory_limit / dims->height / (dims->source_has_gain_map ? 48 : 16))
      return awj::compat::unexpected{awj::message("scRGB 图像超过内存上限。", "scRGB image exceeds the memory limit.")};
  }
  auto decoded = spec.input ? read_frame(*spec.input, memory_limit, stop, read_input)
                            : awj::decode_image_for_path(config.input_path, options);
  if (!decoded) return awj::compat::unexpected{decoded.error()};
  auto& image = decoded->image;
  const auto input_bytes = image.planes[0].read_bytes().size();
  const auto resources = awj::plan_resources({.automatic_thread_budget = std::max(1, config.max_jobs),
      .file_count = 1, .memory_limit_bytes = memory_limit, .estimated_bytes_per_file = input_bytes});
  if (spec.input || spec.raw_output) {
    auto signal = awj::hdr::has_explicit_hdr_signal(image);
    if (!signal) return awj::compat::unexpected{signal.error()};
    const auto tc = image.source_info ? image.source_info->transfer_characteristics.value_or(2) : 2;
    const bool known = !spec.input && (range_hint != awj::ImageDynamicRangeHint::unknown || *signal || (tc != 0 && tc != 2) ||
        (image.source_info && image.source_info->source_has_gain_map) ||
        awj::compat::ranges::any_of(image.metadata, [](const auto& m){ return m.kind == awj::MetadataKind::icc; }));
    const bool input_hdr = spec.input_hdr ? *spec.input_hdr : known ? *signal : primary_display_hdr().value_or(false);
    const bool output_hdr = spec.output_hdr.value_or(input_hdr);
    const bool linear_input = image.sample_representation == awj::SampleRepresentation::ieee_half_float;
    const bool physical_hdr = linear_input ? input_hdr : *signal;
    // The tone mapper returns UNORM16 before the linear SDR conversion.
    // Account for the input, intermediate rendition and final FP16 frame.
    if (memory_limit && spec.raw_output && physical_hdr && !output_hdr && image.height &&
        image.width > memory_limit / image.height / 24)
      return awj::compat::unexpected{awj::message("scRGB 色调映射超过内存上限。", "Tone mapping exceeds the scRGB memory budget.")};
    if (spec.raw_output || !output_hdr || !input_hdr) {
      auto converted = awj::render_scrgb(image, physical_hdr, output_hdr, !spec.raw_output && !output_hdr, stop, resources);
      if (!converted) return awj::compat::unexpected{converted.error()};
      if (spec.raw_output) return write_output(converted->planes[0].read_bytes(), stop);
      image = std::move(*converted);
    }
  }
  std::uint64_t hash = 14695981039346656037ull;
  if (spec.input) {
    for (auto byte : image.planes[0].read_bytes()) { hash ^= std::to_integer<unsigned char>(byte); hash *= 1099511628211ull; }
    config.input_path = "stdin.scrgb";
  }
  config.write_log = false; config.write_summary = false;
  awj::FileLogger logger{{}, false};
  awj::NativeBackend backend{config, logger, resources};
  auto encoded = backend.encode_memory(std::move(*decoded), stop);
  if (!encoded) return awj::compat::unexpected{encoded.error()};
  if (spec.encoded_output) return write_output(encoded->encoded.bytes, stop);
  std::mt19937_64 random{static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())};
  const auto source = awj::make_image_file(0, config.input_path, {}, input_bytes, random, awj::compat::format(L"{:016x}", hash));
  auto output = awj::resolve_collision_output_path(awj::output_path_for(config, source), config.collision_mode, nullptr, awj::output_extension_for(config));
  if (!output) return awj::compat::unexpected{output.error()};
  std::error_code error;
  if (config.collision_mode == awj::CollisionMode::skip && std::filesystem::exists(*output, error) && !error) return 0;
  auto written = awj::native_backend_detail::write_output_bytes(*output, encoded->encoded.bytes,
      config.collision_mode == awj::CollisionMode::overwrite, stop);
  if (!written) return awj::compat::unexpected{written.error()};
  notify("[OK] " + awj::display_path_for_user(*output));
  return 0;
}

#ifndef AWJ_SDK_BUILD
awj::compat::expected<int, std::string> run_pipe(const PipeOptions& spec, awj::AppConfig config, awj::compat::stop_token stop) {
  return run_pipe_io(spec, std::move(config), stop, read_stdin_bytes, write_binary,
                     [](const std::string& text) { awj::write_cli_line(text); });
}
#endif
