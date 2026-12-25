// Included in awj.config. One catalog drives usage, option arity and preset cleanup.
std::optional<std::string> terminal_environment(const char* name) {
#ifdef _WIN32
  char value[64]{};
  SetLastError(ERROR_SUCCESS);
  auto count = GetEnvironmentVariableA(name, value, sizeof(value));
  if (count < sizeof(value) && (count || GetLastError() != ERROR_ENVVAR_NOT_FOUND)) return value;
  if (count) return std::string{};
#else
  if (const char* value = std::getenv(name)) return value;
#endif
  return {};
}
bool terminal_color(bool error_stream = false) {
  if (cli_binary_output || cli_worker_output || terminal_environment("NO_COLOR")) return false;
#ifdef _WIN32
  const auto handle = GetStdHandle(error_stream ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
  DWORD mode{};
  return GetConsoleMode(handle, &mode) && ((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) ||
      SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING));
#else
  const auto term = std::getenv("TERM");
  return isatty(error_stream ? STDERR_FILENO : STDOUT_FILENO) && term && std::string_view{term} != "dumb";
#endif
}
int terminal_width() {
#ifdef _WIN32
  CONSOLE_SCREEN_BUFFER_INFO info{};
  if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info))
    return info.srWindow.Right - info.srWindow.Left + 1;
#else
  winsize ws{};
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col) return ws.ws_col;
#endif
  if (auto width = terminal_environment("COLUMNS")) return std::clamp(std::atoi(width->c_str()), 32, 500);
  return 100;
}

struct CliOption {
  std::string_view key, arg, zh, en;
  bool advanced{};
  std::string_view detail_zh{}, detail_en{};
};
inline constexpr CliOption cli_options[] = {
  {"-h, --help", "", "显示常用选项", "Show common options"},
  {"--help-all", "", "显示全部选项", "Show all options"},
  {"-v, --version", "", "显示版本", "Show version"},
  {"--lang", "auto|zh|en", "默认 auto 跟随系统，zh 中文，en 英文",
      "Use the system language (auto), Chinese (zh) or English (en)."},
  {"", "", "输入输出", "Input and output"},
  {"-i, --input", "路径/path", "指定单个文件或要批量转换的目录",
      "Convert one file or the images in a directory."},
  {"-o, --output", "目录/dir", "默认保存到输入目录。用 - 将编码结果写到标准输出",
      "Save beside the input by default. Use - to write encoded bytes to stdout."},
  {"-f, --format", "格式/format", "输出格式可选 avif（默认）、webp、jxl、jpg、png",
      "Choose avif (default), webp, jxl, jpg or png.", false,
      "AVIF 压缩率高，WebP 编码快，JXL 支持 JPG 可逆转封装。",
      "AVIF favors compression, WebP favors speed and JXL can preserve the original JPG bitstream."},
  {"-m, --template", "模板/pattern", "默认 {name} 保留原名。可组合变量，如 {name}_{index}",
      "Use {name} to keep the original name, or combine variables as in {name}_{index}."},
  {"-p, --preset", "名称/name", "按名称加载已保存的转换参数",
      "Load saved conversion settings by name."},
  {"--list-presets", "", "列出可用于 --preset 的预设名称和说明",
      "List available presets and their descriptions."},
  {"--preset-file", "路径/path", "从指定的 JSONC 文件加载预设",
      "Load a preset directly from a JSONC file.", true},
  {"", "", "编码参数", "Encoding"},
  {"-q, --quality", "1-100", "值越大画质越高。100 为无损（AVIF、WebP、PNG 和 JXL 的 RGB 模式）。JPG 始终有损。",
      "Higher is better. 100 is lossless for AVIF, WebP, PNG and JXL RGB. JPG is always lossy.", false,
      "只接受正整数，超过 100 按 100 处理。默认值为 AVIF 70、WebP 95、JXL 85、JPG 90、PNG 100。无损以缩放、位深和颜色转换后的像素为准。",
      "Use a positive integer, capped at 100. Defaults are AVIF 70, WebP 95, JXL 85, JPG 90 and PNG 100. Lossless coding preserves the pixels after resizing, bit depth and color conversion."},
  {"--visual-quality", "1-100", "优先于普通质量。反复试编码以达到目标画质，耗时更长，建议从 50 开始。",
      "Overrides ordinary quality. Tries multiple encodes to reach the target. Start at 50 and allow extra time.", false,
      "只接受正整数，超过 100 按 100 处理。省略时直接使用普通质量。",
      "Use a positive integer, capped at 100. Omit to use ordinary quality."},
  {"--speed", "0-10", "越大编码越快。同一质量下，较低的速度通常能减小文件。",
      "Higher values encode faster. Lower values usually save space at the same quality.", false,
      "默认速度为 AVIF 5、WebP 4、JXL 6。",
      "Default speeds are AVIF 5, WebP 4 and JXL 6."},
  {"-t, --threads", "数量/count", "所有任务共用的线程上限，1–128。默认 auto 为其他程序预留线程。",
      "Set a shared limit of 1–128 threads. Auto leaves CPU time for other apps."},
  {"-d, --depth", "位深/bits", "输出位深，默认自动。AVIF 8/10/12，JXL 8/10/12/14/16，PNG 8/16。",
      "Output bit depth, automatic by default. AVIF 8/10/12, JXL 8/10/12/14/16, PNG 8/16.", false,
      "AVIF 建议选 10bit。PNG 默认 SDR 8bit、HDR 16bit。",
      "10bit is recommended for AVIF. PNG defaults to 8bit for SDR and 16bit for HDR."},
  {"--color", "表示/mode", "颜色表示。AVIF 支持 yuv/rgb，JPG 支持 yuv/xyb，JXL 支持 xyb/rgb。source 跟随源。",
      "AVIF uses yuv/rgb, JPG yuv/xyb and JXL xyb/rgb. Use source to follow the input.", false,
      "AVIF 和 JPG 默认 yuv，JXL 默认 xyb。无法跟随源时使用目标格式的默认值。JPG 的 xyb 需要查看软件支持 ICC。",
      "AVIF and JPG default to yuv, JXL to xyb. Unsupported source modes use these defaults. Viewing XYB JPG requires ICC support."},
  {"--chroma", "采样/mode", "色度采样默认 auto。444 适合文字，422、420 可减小体积，400 输出灰度图（仅 AVIF）。",
      "Auto follows the source. Use 444 for text, 422 or 420 to save space, or 400 for grayscale (AVIF only).", false,
      "YUV 自动保留源采样，灰度源用 420 和中性 U、V。AVIF RGB 固定为 444。JPG XYB 自动仅降低 B 分量的分辨率。",
      "YUV auto keeps source sampling and uses 420 with neutral U and V for grayscale. AVIF RGB uses 444. JPG XYB auto reduces only B resolution."},
  {"--gainmap", "模式/mode", "HDR 增益图。off 关闭。按源生成可选 auto-1/16（默认）、auto-1/4、auto-full。强制生成可选 force-1/16、force-1/4、force-full。",
      "HDR gain maps. Use off, auto-1/16 (default), auto-1/4 or auto-full. To force a map, use force-1/16, force-1/4 or force-full.", false,
      "1/16 表示宽高各为主图的 1/4，full 保留原尺寸。自动模式下，单层 HDR 转 JPG 会生成增益图，转 AVIF 或 JXL 保留单层。强制模式需要 HDR 输入。",
      "At 1/16 each dimension is a quarter of the main image. For single-layer HDR, auto adds a map to JPG and preserves a single layer in AVIF and JXL. Force requires HDR input."},
  {"--resize", "模式/mode", "auto 按格式限制尺寸，none 不缩放。可选 manual、upscale、downscale、fixed。",
      "Use auto for format limits, none to keep size, or manual, upscale, downscale or fixed.", false,
      "组合多个尺寸条件时，upscale 取最大倍率，downscale 取最小倍率，manual 只缩小。fixed 可指定宽高并居中补边，或只填比例。",
      "With multiple constraints, upscale takes the largest scale and downscale the smallest. Manual only shrinks. Fixed accepts a padded canvas or a percentage alone."},
  {"--scale", "百分比/percent", "按原图百分比缩放，如 --resize fixed --scale 50 将宽高各减半。",
      "Resize by percentage. Use --resize fixed --scale 50 to halve both dimensions."},
  {"--width", "px", "指定目标宽度，单位为像素。与 --resize 配合使用。",
      "Set target width in pixels with --resize."},
  {"--height", "px", "指定目标高度，单位为像素。与 --resize 配合使用。",
      "Set target height in pixels with --resize."},
  {"--long-edge", "px", "按较长的一边等比缩放，适合横竖图混合处理。",
      "Scale to a target long edge, useful for mixed orientations.", true},
  {"--short-edge", "px", "按较短的一边等比缩放，保持原图比例。",
      "Scale the shorter edge to this length and keep the aspect ratio.", true},
  {"", "", "文件处理", "Files"},
  {"--collision", "模式/mode", "同名时默认 number 加序号。skip 跳过，overwrite 覆盖，time 加时间，random 加随机后缀。",
      "On name conflicts, number adds a counter (default). Use skip, overwrite, time or random for other policies."},
  {"--strip", "", "移除可选元数据，保留正确显示颜色所需的信息。",
      "Remove optional metadata while keeping essential color information."},
  {"--keep-metadata", "", "保留输出格式支持的源图元数据。",
      "Keep source metadata supported by the output format.", true},
  {"--log", "", "在输出目录的 log 文件夹写入运行日志和 CSV 报告。",
      "Write a run log and a CSV report to the log folder under the output directory."},
  {"--no-log", "", "关闭运行日志和 CSV 报告。",
      "Disable both the log and the CSV report.", true},
  {"--delete-source", "", "仅在成功写出后把对应源文件移入回收站。",
      "Move each source to the trash only after its output is saved successfully."},
  {"--no-delete-source", "", "转换成功后也保留源文件（默认）。",
      "Keep the original files after conversion (default).", true},
#ifdef _WIN32
  {"--preserve-creation-time", "", "让输出文件沿用源文件的创建时间。",
      "Copy the source creation time to the output.", true},
  {"--preserve-modification-time", "", "让输出文件沿用源文件的修改时间。",
      "Copy the source modification time to the output.", true},
  {"--preserve-access-time", "", "让输出文件沿用源文件的访问时间。",
      "Copy the source access time to the output.", true},
  {"--allow-wic-fallback", "", "内置解码失败时尝试 Windows 系统解码器。",
      "Try the Windows decoder if built-in decoding fails.", true},
  {"--no-wic-fallback", "", "只使用内置解码器。",
      "Use built-in decoders only.", true},
#endif
  {"", "", "动画与渐进编码", "Animation and progressive encoding", true},
  {"--animation-tune", "模式/mode", "AVIF 动画默认 auto，可选择 ssim 或 psnr 作为画质优化目标。",
      "Select an AVIF animation quality metric. Use auto, ssim or psnr.", true},
  {"--keyframe", "N", "AVIF 动画的关键帧间隔，以帧为单位。0 表示自动。",
      "AVIF animation keyframe interval in frames. Use 0 for automatic spacing.", true},
  {"--jpg-progressive", "0-2", "JPG 渐进显示。0 关闭，1 普通，2 更细（默认）。浏览时先看到整张预览，再逐步显示细节。",
      "JPG loading stages. Use 0 for off, 1 for normal or 2 for finer steps (default). The preview gains detail as it loads.", true},
  {"--huffman", "", "按图像内容优化 JPG 哈夫曼表，通常能减小文件，不改变画质。",
      "Optimize JPG Huffman tables to save space without changing image quality.", true},
  {"--no-huffman", "", "关闭哈夫曼表优化，需同时指定 --jpg-progressive 0。",
      "Disable Huffman optimization. Requires --jpg-progressive 0.", true},
  {"--jpeg-lossless", "", "优先将符合条件的 JPG 可逆转封装到 JXL。需指定 -d 8 并保留元数据。",
      "Prefer reversible JPG to JXL transcoding for eligible files. Use -d 8 and keep metadata.", true},
  {"--no-jpeg-lossless", "", "将 JPG 解码后按指定参数重新编码为 JXL。",
      "Decode the JPG and encode a new JXL using the selected settings.", true},
  {"--avif-progressive", "", "为静态 AVIF 自动生成两层，先显示预览，再加载完整图像。",
      "Encode a still AVIF in two layers, with a preview before the full image.", true},
  {"--no-avif-progressive", "", "关闭 AVIF 自动渐进编码。",
      "Disable automatic progressive AVIF encoding.", true},
  {"--avif-layers", "2-4", "手动指定静态 AVIF 的渐进层数。层号从 1 开始。",
      "Set the number of progressive layers in a still AVIF. Layers are numbered from 1.", true},
  {"--avif-layer-size", "N:WxH", "指定第 N 层的宽高，例如 1:640x400。",
      "Set layer N dimensions in pixels, e.g. 1:640x400.", true},
  {"--avif-layer-scale", "N:A/B", "指定第 N 层相对主图的缩放比例，例如 1:1/2。",
      "Set the scale of layer N relative to the full image, e.g. 1:1/2.", true},
  {"--avif-layer-quality", "N:Q", "设置第 N 层的颜色质量，例如 1:60。",
      "Set color quality for layer N, e.g. 1:60.", true},
  {"--avif-layer-alpha-quality", "N:Q", "设置第 N 层的透明通道质量，例如 1:90。",
      "Set alpha quality for layer N, e.g. 1:90.", true},
  {"--avif-encoder", "auto|aom", "自动选择 AVIF 编码器或指定 aom。",
      "Choose the AVIF encoder automatically or select aom.", true},
  {"--aom-params", "KEY=VALUE[:KEY=VALUE...]",
      "AVIF 全通道 AOM 参数，例如 sb-size=64:deltaq-strength=150。显式 AWJ 选项优先。",
      "AVIF AOM options for all channels, e.g. sb-size=64:deltaq-strength=150. Explicit AWJ options take priority.", true},
  {"--append-png-suffix", "", "将 AVIF 文件命名为 .avif.png，文件内容仍为 AVIF。",
      "Use the .avif.png suffix. The file still contains AVIF data.", true},
  {"--no-append-png-suffix", "", "AVIF 文件只使用 .avif 扩展名。",
      "Use the .avif extension alone.", true},
  {"--experimental-clamped-grid-padding", "", "用边缘像素填充 AVIF 网格中不足整块的部分。",
      "Pad partial AVIF grid tiles by repeating edge pixels.", true},
  {"--no-experimental-clamped-grid-padding", "", "关闭 AVIF 网格的边缘像素填充。",
      "Disable edge padding for AVIF grid tiles.", true},
  {"", "", "色彩与资源", "Color and resources", true},
  {"--alpha", "auto|force|off", "auto 仅保留实际用到的透明通道，force 保留源通道，off 移除透明通道。",
      "Auto keeps alpha only when needed, force keeps existing alpha and off removes it.", true},
  {"--color-primaries", "0-255", "指定色彩原色编号，例如 1 为 BT.709，9 为 BT.2020。",
      "Set color primaries. Use 1 for BT.709 or 9 for BT.2020.", true},
  {"--transfer-characteristics", "0-255", "指定传递函数编号，例如 13 为 sRGB，16 为 PQ，18 为 HLG。",
      "Set the transfer function. Use 13 for sRGB, 16 for PQ or 18 for HLG.", true},
  {"--matrix-coefficients", "0-255", "指定颜色转换矩阵编号，例如 1 为 BT.709，9 为 BT.2020 非恒定亮度。",
      "Set the color matrix. Use 1 for BT.709 or 9 for BT.2020 non-constant luminance.", true},
  {"--color-range", "0-1", "设置像素值范围。0 为有限范围，1 为全范围。",
      "Set the sample range. Use 0 for limited or 1 for full.", true},
  {"--visual-quality-fallback", "", "搜索未达到目标画质时，保留最接近目标的结果。",
      "Keep the closest result if the search misses its quality target.", true},
  {"--no-visual-quality-fallback", "", "搜索未达到目标画质时将任务标记为失败。",
      "Fail the conversion if the quality target cannot be reached.", true},
  {"--cpu-affinity", "0,1,...", "限制可用的逻辑处理器，编号从 0 开始，如 0-3,6。",
      "Restrict processing to selected logical CPUs, numbered from 0, e.g. 0-3,6.", true},
  {"--disk-spill", "auto|deny|force", "AVIF Grid 的 YUV 磁盘暂存策略，默认自动。",
      "AVIF Grid YUV disk staging. Defaults to auto.", true},
  {"--memory", "大小/size", "控制并行任务的内存预算，默认 auto。可填 4GiB 等带单位的值，最低 64MiB。",
      "Set a shared working memory budget. Use auto or a size such as 4GiB, minimum 64MiB.", true},
  {"--timeout", "1-1440", "单次编码的超时时间，单位为分钟，默认 20。",
      "Encoding timeout in minutes. Defaults to 20.", true},
  {"--unlock-memory-limit", "", "解除自动预算和输入大小限制，手动预算仍然生效。",
      "Lift automatic memory and input limits. Explicit memory budgets still apply.", true},
  {"--no-unlock-memory-limit", "", "恢复自动或手动指定的内存预算。",
      "Apply the automatic or specified memory budget.", true},
  {"--unlock-max-input-file-bytes", "", "解除单个输入文件的大小限制，仍受内存预算约束。",
      "Lift the per-file input size limit while retaining the memory budget.", true},
  {"--no-unlock-max-input-file-bytes", "", "恢复单个输入文件的大小限制。",
      "Restore the per-file input size limit.", true},
  {"", "", "单帧管道", "Single frame", true},
  {"--stdin-scrgb", "WxH", "从标准输入读取一帧，如 2560x1600。线性 BT.709，RGBA FP16 小端，非预乘，每像素 8 字节，行间无填充。",
      "Read one frame from stdin, e.g. 2560x1600. Packed linear BT.709, little-endian RGBA FP16, straight alpha, 8 bytes per pixel.", true},
  {"--stdout-scrgb", "", "将图像解码为相同布局的裸帧写到标准输出。线性值 1.0 对应 80 nit。",
      "Decode to a raw scRGB frame on stdout in the same layout. A linear value of 1.0 represents 80 nits.", true},
  {"--in-range", "auto|sdr|hdr", "指定管道输入的动态范围。auto 先参考图像信息，再检测显示器状态，无法判断时按 SDR 处理。",
      "Auto checks the image first, then the display. If neither is conclusive, it assumes SDR.", true},
  {"--out-range", "auto|sdr|hdr", "auto 跟随输入。sdr 优先使用源 SDR，否则做色调映射。hdr 使用 203 nit 参考白。",
      "Auto follows the input. SDR uses the original SDR rendition or tone mapping. HDR uses a 203-nit reference white.", true},
};

const CliOption* cli_option(std::string_view name) {
  for (const auto& opt : cli_options) {
    const auto pos = opt.key.find(", ");
    if (opt.key == name || (pos != std::string_view::npos &&
        (opt.key.substr(0, pos) == name || opt.key.substr(pos + 2) == name))) return &opt;
  }
  return nullptr;
}
bool cli_takes_value(std::wstring_view name) {
  const auto* opt = cli_option(config_detail::narrow_ascii_for_diagnostics(name));
  return opt ? !opt->arg.empty() : name.starts_with(L"--studio-");
}
std::string ansi(std::string_view s, std::string_view code, bool enabled) {
  return enabled ? "\x1b[" + std::string(code) + "m" + std::string(s) + "\x1b[0m" : std::string(s);
}

std::string help_text(bool all = false, bool zh = cli_chinese, int width = 100, bool color = false) {
  const auto heading = [&](std::string_view s){ return ansi(s, "1;36", color); };
  std::string out = heading("AWJimage " AWJ_BUILD_VERSION) + "\n\n" +
      heading(zh ? "用法" : "Usage") + (zh ? "\n  AWJ [选项]\n\n" : "\n  AWJ [options]\n\n");
  constexpr int indent = 30;
  width = std::max(indent + 2, width);
  // All catalog text consists of ASCII, CJK and a few single-cell punctuation marks.
  const auto cells = [](std::string_view s) {
    int n = 0;
    for (unsigned char c : s) if ((c & 0xc0) != 0x80) n += c >= 0xe3 ? 2 : 1;
    return n;
  };
  const auto wrap = [&](std::string_view rest, int start) {
    int column = start;
    while (!rest.empty()) {
      std::size_t len = 1;
      while (len < rest.size() && (static_cast<unsigned char>(rest[len]) & 0xc0) == 0x80) ++len;
      if (rest.front() > ' ' && static_cast<unsigned char>(rest.front()) < 128) {
        // Keep flags and values together even when followed by Chinese punctuation.
        std::size_t word = 1;
        while (word < rest.size() && rest[word] > ' ' && static_cast<unsigned char>(rest[word]) < 128) ++word;
        if (word <= static_cast<std::size_t>(width - start)) len = word;
      }
      auto unit = rest.substr(0, len);
      if (column + cells(unit) > width) {
        out += "\n" + std::string(start, ' ');
        column = start;
      }
      if (unit != " " || column != start) {
        // Colorize after wrapping, so escape codes never change the cell count.
        const bool value = unit.starts_with("auto") || unit.starts_with("force-") || unit.starts_with("{") ||
            (unit.front() >= '0' && unit.front() <= '9');
        if (color && unit.starts_with("-") && unit.size() > 1) out += ansi(unit, "34", true);
        else if (color && value) out += ansi(unit, "33", true);
        else out += unit;
        column += cells(unit);
      }
      rest.remove_prefix(len);
    }
    out += '\n';
  };
  for (const auto& opt : cli_options) {
    if (opt.advanced && !all) continue;
    if (opt.key.empty()) {
      out += "\n" + heading(zh ? opt.zh : opt.en) + "\n";
      continue;
    }
    std::string arg;
    if (!opt.arg.empty()) {
      auto label = opt.arg;
      if (!label.empty() && static_cast<unsigned char>(label.front()) >= 128) {
        const auto slash = label.find('/');
        label = zh ? label.substr(0, slash) : label.substr(slash + 1);
      }
      arg = " <" + std::string(label) + ">";
    }
    const int used = 2 + cells(opt.key) + cells(arg);
    out += "  " + ansi(opt.key, "34", color) + ansi(arg, "33", color);
    if (used >= indent) out += '\n';
    out += std::string(used >= indent ? indent : indent - used, ' ');
    wrap(zh ? opt.zh : opt.en, indent);
    const auto detail = zh ? opt.detail_zh : opt.detail_en;
    if (all && !detail.empty()) {
      out.append(indent, ' ');
      wrap(detail, indent);
    }
  }
  if (all) {
    out += "\n" + heading(zh ? "模板变量" : "Template variables") + "\n  ";
    wrap("{name} {ext} {index} {params} {date} {time} {datetime} {unix} {rand} {hash} {hash8} {sha256} {sha2568} {sha256_8}", 2);
    out += "\n" + heading(zh ? "示例" : "Examples") + "\n  ";
    wrap("AWJ -i input.jxr -f jpg --color xyb --gainmap auto-full", 2);
    out += "  ";
    wrap("AWJ --stdin-scrgb 2560x1600 --in-range hdr -f avif -o -", 2);
    out += "  ";
    wrap("AWJ -i input.avif --stdout-scrgb --out-range sdr", 2);
  }
  return out;
}
void print_help(bool all = false) {
  const auto msg = help_text(all, cli_chinese, terminal_width(), terminal_color());
  std::fwrite(msg.data(), 1, msg.size(), stdout);
}

void write_cli_line(std::string_view text, bool error = false) {
  const bool protocol = text.starts_with("@AWJ-STUDIO/");
  auto* stream = error || cli_binary_output ? stderr : stdout;
  const auto style = text.starts_with("[FAIL]") ? "31" :
      text.starts_with("[WARN]") || text.starts_with("[SKIP]") || text.starts_with("[CANCEL]") ? "33" :
      text.starts_with("[ OK ]") || text.starts_with("[OK]") || text.starts_with("完成") ||
      text.starts_with("Completed") ? "32" : "";
  auto line = ansi(text, style, !protocol && *style && terminal_color(stream == stderr));
  line.push_back('\n');
  std::fwrite(line.data(), 1, line.size(), stream);
  std::fflush(stream);
}
