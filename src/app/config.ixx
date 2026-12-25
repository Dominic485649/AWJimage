module;
#include "../compat/stdlib_compat.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <sched.h>
#include <unistd.h>
#include <sys/ioctl.h>
#endif

#include <scn/scan.h>
#include <cstdio>
#include <cstdlib>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>
#include <utility>

export module awj.config;

export import awj.avif_layers;
import awj.encoding_defaults;
import awj.visual_quality;

export namespace awj {

enum class Language { system, zh, en };
bool system_chinese() noexcept {
#ifdef _WIN32
  return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
#else
  for (auto key : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    if (const char* lang = std::getenv(key); lang && *lang)
      return std::string_view{lang}.starts_with("zh");
  }
  return false;
#endif
}
std::optional<Language> parse_language(std::wstring_view s) {
  if (s == L"auto") return Language::system;
  if (s == L"zh") return Language::zh;
  if (s == L"en") return Language::en;
  return std::nullopt;
}
inline std::atomic<bool> cli_chinese{system_chinese()};
// SDK calls can choose a language independently of the host and other concurrent calls.
inline thread_local std::optional<bool> message_language{};
struct ScopedMessageLanguage {
  std::optional<bool> previous;
  explicit ScopedMessageLanguage(std::optional<bool> value) : previous(std::exchange(message_language, value)) {}
  ~ScopedMessageLanguage() { message_language = previous; }
};
bool use_chinese() noexcept { return message_language.value_or(cli_chinese.load()); }
inline bool cli_binary_output = false;
inline bool cli_worker_output = false;

const char* message(const char* zh, const char* en) noexcept {
  return use_chinese() ? zh : en;
}
template<class... Args>
std::string message_format(awj::compat::format_string<Args...> zh, awj::compat::format_string<Args...> en, Args&&... args) {
  return awj::compat::format(use_chinese() ? zh : en, std::forward<Args>(args)...);
}

enum class OutputFormat { png, avif, webp, jxl, jpg };
enum class BackendMode { native };
enum class OutputPolicy { normal, shell };
enum class CollisionMode { overwrite, skip, suffix_time, suffix_random, suffix_number };
// Stable persisted selection values; never reinterpret them as filtered UI rows.
enum class ChromaMode { auto_keep = 0, yuv444 = 1, yuv422 = 2, yuv420 = 3, yuv400 = 4 };
// AVIF 的颜色表示与 YUV 4:2:0/4:2:2/4:4:4 采样是两件事。
enum class ColorRepresentation { yuv, source, rgb_identity, xyb, automatic };

constexpr ColorRepresentation default_color(OutputFormat format) noexcept {
  return format == OutputFormat::jxl ? ColorRepresentation::xyb : ColorRepresentation::yuv;
}

constexpr ColorRepresentation color_from_index(OutputFormat format, int index) noexcept {
  if (index == 1) return ColorRepresentation::source;
  if (index == 2) return format == OutputFormat::jpg ? ColorRepresentation::xyb : ColorRepresentation::rgb_identity;
  return default_color(format);
}

constexpr int color_index(OutputFormat format, ColorRepresentation color) noexcept {
  return color == ColorRepresentation::source ? 1 : color == color_from_index(format, 2) ? 2 : 0;
}

constexpr bool supports_color_selection(OutputFormat format) noexcept {
  return format == OutputFormat::jpg || format == OutputFormat::avif || format == OutputFormat::jxl;
}

// Format-level capability only: config must not depend on the codec module.
constexpr bool supports_chroma_selection(OutputFormat format) noexcept {
  return format == OutputFormat::avif || format == OutputFormat::jpg;
}

constexpr bool supports_chroma_mode(
    OutputFormat format, ChromaMode mode,
    ColorRepresentation representation = ColorRepresentation::yuv) noexcept {
  if (mode == ChromaMode::auto_keep) return true;
  if (!supports_chroma_selection(format)) return false;
  if (mode == ChromaMode::yuv444) return true;
  if (format == OutputFormat::avif &&
      representation == ColorRepresentation::rgb_identity) return false;
  return mode == ChromaMode::yuv422 || mode == ChromaMode::yuv420 ||
         (format == OutputFormat::avif && mode == ChromaMode::yuv400);
}

// UI/config-cache migration only. Explicit CLI and preset requests are validated,
// not normalized, so an unsupported requested mode remains an error.
constexpr int normalize_chroma_selection_index(
    OutputFormat format, int index,
    ColorRepresentation representation = ColorRepresentation::yuv) noexcept {
  return index >= 0 && index <= 4 &&
                 supports_chroma_mode(format, static_cast<ChromaMode>(index), representation)
             ? index : 0;
}

enum class AvifEncoderMode { automatic, aom = 2 };
enum class AlphaModePolicy { force, automatic, off };
enum class GainMapMode { off, auto16, auto4, auto_full, force16, force4, force_full };
inline constexpr std::array<std::string_view, 7> gain_map_names{
    "off", "auto-1/16", "auto-1/4", "auto-full", "force-1/16", "force-1/4", "force-full"};

constexpr bool gain_map_forced(GainMapMode mode) noexcept {
  return mode >= GainMapMode::force16;
}
constexpr int gain_map_divisor(GainMapMode mode) noexcept {
  return mode == GainMapMode::auto_full || mode == GainMapMode::force_full ? 1 :
         mode == GainMapMode::auto4 || mode == GainMapMode::force4 ? 2 : 4;
}
constexpr std::string_view gain_map_name(GainMapMode mode) noexcept {
  const auto i = static_cast<std::size_t>(mode);
  return gain_map_names[i < gain_map_names.size() ? i : 1];
}
constexpr std::optional<GainMapMode> parse_gain_map(std::string_view name) noexcept {
  for (std::size_t i = 0; i < gain_map_names.size(); ++i)
    if (name == gain_map_names[i]) return static_cast<GainMapMode>(i);
  return std::nullopt;
}
enum class AvifAnimationTune { automatic, ssim, psnr };

constexpr std::wstring_view avif_animation_tune_name(AvifAnimationTune tune) noexcept {
  return tune == AvifAnimationTune::ssim ? L"ssim" : tune == AvifAnimationTune::psnr ? L"psnr" : L"auto";
}
enum class ImageSizeLimitMode { automatic, none, manual, upscale, downscale, fixed };

constexpr bool manual_image_size_mode(ImageSizeLimitMode mode) noexcept {
  return mode != ImageSizeLimitMode::automatic && mode != ImageSizeLimitMode::none;
}

constexpr int image_size_mode_index(ImageSizeLimitMode mode) noexcept {
  switch (mode) {
    case ImageSizeLimitMode::none: return 1;
    case ImageSizeLimitMode::upscale: return 2;
    case ImageSizeLimitMode::manual:
    case ImageSizeLimitMode::downscale: return 3;
    case ImageSizeLimitMode::fixed: return 4;
    default: return 0;
  }
}

constexpr ImageSizeLimitMode image_size_mode_from_index(int index) noexcept {
  switch (index) {
    case 1: return ImageSizeLimitMode::none;
    case 2: return ImageSizeLimitMode::upscale;
    case 3: return ImageSizeLimitMode::downscale;
    case 4: return ImageSizeLimitMode::fixed;
    default: return ImageSizeLimitMode::automatic;
  }
}

constexpr std::string_view image_size_mode_name(ImageSizeLimitMode mode) noexcept {
  switch (mode) {
    case ImageSizeLimitMode::none: return "none";
    case ImageSizeLimitMode::manual: return "manual";
    case ImageSizeLimitMode::upscale: return "upscale";
    case ImageSizeLimitMode::downscale: return "downscale";
    case ImageSizeLimitMode::fixed: return "fixed";
    default: return "auto";
  }
}

struct ImageSizeLimit {
  ImageSizeLimitMode mode{ImageSizeLimitMode::automatic};
  std::optional<int> max_width{};
  std::optional<int> max_height{};
  std::optional<int> max_long_edge{};
  std::optional<int> max_short_edge{};
  std::optional<double> scale_percent{};
};

struct ImageGeometryPlan {
  std::size_t source_width{}, source_height{};
  std::size_t content_width{}, content_height{};
  std::size_t canvas_width{}, canvas_height{};
  std::size_t offset_x{}, offset_y{};

  bool resamples() const noexcept {
    return content_width != source_width || content_height != source_height;
  }
  bool pads() const noexcept {
    return content_width != canvas_width || content_height != canvas_height;
  }
  bool changes() const noexcept { return resamples() || pads(); }
};

constexpr int automatic_thread_budget(unsigned hardware) noexcept {
  // 自动并发不是“吃满 CPU”，而是给桌面、UI 线程和编码器内部线程预留余量。
  constexpr auto max_auto_jobs =
      static_cast<unsigned>(encoding_defaults::max_automatic_thread_budget);
  if (hardware <= 1) {
    return 1;
  }
  if (hardware >= 12) {
    return static_cast<int>(std::min(hardware - 4, max_auto_jobs));
  }
  if (hardware > 4) {
    return static_cast<int>(hardware - 2);
  }
  return static_cast<int>(hardware - 1);
}

unsigned available_processor_count() noexcept {
  const unsigned hardware = std::max(1u, std::thread::hardware_concurrency());
#ifdef _WIN32
  DWORD_PTR process_mask{}, system_mask{};
  if (GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask) && process_mask) {
    return std::min(hardware, static_cast<unsigned>(std::popcount(process_mask)));
  }
#else
  cpu_set_t allowed{};
  if (sched_getaffinity(0, sizeof(allowed), &allowed) == 0) {
    const auto count = CPU_COUNT(&allowed);
    if (count > 0) return std::min(hardware, static_cast<unsigned>(count));
  }
#endif
  return hardware;
}

int default_max_jobs() noexcept {
  return automatic_thread_budget(available_processor_count());
}

// shortcut: Windows CPU IDs refer to the current processor group; extend only when multi-group selection is needed.
constexpr unsigned cpu_affinity_capacity() noexcept {
#ifdef _WIN32
  return sizeof(DWORD_PTR) * 8;
#else
  return CPU_SETSIZE;
#endif
}

awj::compat::expected<void, std::string> apply_cpu_affinity(const std::vector<unsigned>& cpus) {
  if (cpus.empty()) return {};
#ifdef _WIN32
  DWORD_PTR allowed{}, system{}, requested{};
  if (!GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system) || !allowed)
    return awj::compat::unexpected{awj::message("无法读取进程 CPU 亲和性。", "Cannot read process CPU affinity.")};
  for (const auto cpu : cpus) {
    if (cpu >= cpu_affinity_capacity() || !(allowed & (DWORD_PTR{1} << cpu)))
      return awj::compat::unexpected{awj::message_format("CPU {} 不在进程允许的 CPU 集合内。",
        "CPU {} is outside the process affinity mask.", cpu)};
    requested |= DWORD_PTR{1} << cpu;
  }
  if (!SetProcessAffinityMask(GetCurrentProcess(), requested))
    return awj::compat::unexpected{awj::message_format("无法设置 CPU 亲和性，Windows 错误 {}。",
        "Cannot set CPU affinity. Windows error {}.", GetLastError())};
  if (!GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system) || allowed != requested)
    return awj::compat::unexpected{awj::message("CPU 亲和性回读与请求不一致。", "Applied CPU affinity differs from the requested mask.")};
#else
  cpu_set_t allowed{}, requested{};
  if (sched_getaffinity(0, sizeof(allowed), &allowed) != 0)
    return awj::compat::unexpected{awj::message("无法读取进程 CPU 亲和性。", "Cannot read process CPU affinity.")};
  CPU_ZERO(&requested);
  for (const auto cpu : cpus) {
    if (cpu >= cpu_affinity_capacity() || !CPU_ISSET(cpu, &allowed))
      return awj::compat::unexpected{awj::message_format("CPU {} 不在进程允许的 CPU 集合内。",
        "CPU {} is outside the process affinity mask.", cpu)};
    CPU_SET(cpu, &requested);
  }
  if (sched_setaffinity(0, sizeof(requested), &requested) != 0)
    return awj::compat::unexpected{awj::message("无法设置 CPU 亲和性。", "Cannot set CPU affinity.")};
  if (sched_getaffinity(0, sizeof(allowed), &allowed) != 0 || !CPU_EQUAL(&allowed, &requested))
    return awj::compat::unexpected{awj::message("CPU 亲和性回读与请求不一致。", "Applied CPU affinity differs from the requested mask.")};
#endif
  return {};
}

constexpr int default_quality_for(OutputFormat format) noexcept {
  switch (format) {
    case OutputFormat::png:
      return 100;
    case OutputFormat::webp:
      return encoding_defaults::default_webp_quality;
    case OutputFormat::jxl:
      return encoding_defaults::default_jxl_quality;
    case OutputFormat::jpg:
      return encoding_defaults::default_jpegli_quality;
    case OutputFormat::avif:
    default:
      return encoding_defaults::default_avif_quality;
  }
}

constexpr int default_speed_for(OutputFormat format) noexcept {
  switch (format) {
    case OutputFormat::png:
      return encoding_defaults::default_native_speed;
    case OutputFormat::jxl:
      return encoding_defaults::default_jxl_native_speed;
    case OutputFormat::jpg:
      return encoding_defaults::default_jpegli_native_speed;
    case OutputFormat::avif:
      return encoding_defaults::default_avif_native_speed;
    case OutputFormat::webp:
      return encoding_defaults::default_webp_native_speed;
    default:
      return encoding_defaults::default_native_speed;
  }
}

constexpr bool default_allow_wic_fallback_for_platform() noexcept {
#ifdef _WIN32
  return encoding_defaults::default_allow_wic_fallback;
#else
  return false;
#endif
}

// 命令行只负责生成这个配置对象；后面的流水线不会再回头解析 argv。
enum class DiskSpill { automatic, deny, force };

const wchar_t* disk_spill_name(DiskSpill mode) noexcept {
  return mode == DiskSpill::deny ? L"deny" : mode == DiskSpill::force ? L"force" : L"auto";
}

#include "aom_params.inc"

struct AppConfig {
  std::filesystem::path input_path{
      std::wstring{encoding_defaults::default_input_path}};
  std::filesystem::path output_dir{};
  std::wstring output_template{encoding_defaults::default_output_template};
  BackendMode backend{BackendMode::native};
  OutputFormat output_format{OutputFormat::avif};
  OutputPolicy output_policy{OutputPolicy::normal};
  CollisionMode collision_mode{CollisionMode::suffix_number};
  ChromaMode chroma_mode{ChromaMode::auto_keep};
  ColorRepresentation color_representation{ColorRepresentation::automatic};
  AvifEncoderMode avif_encoder{AvifEncoderMode::automatic};
  AomParams aom_params{};
  bool quality_explicit{};
  // AVIF 文件内容不变，只把完整输出后缀写成 .avif.png。
  bool append_png_suffix{};
  AlphaModePolicy alpha_policy{AlphaModePolicy::automatic};
  bool experimental_clamped_grid_padding{
      encoding_defaults::default_experimental_clamped_grid_padding};
  int quality{default_quality_for(output_format)};
  std::optional<int> visual_quality{};
  std::optional<int> bit_depth{};
  std::optional<int> speed{};
  int jpegli_progressive_level{2};
  bool jpegli_optimize_huffman{true};
  GainMapMode gain_map{GainMapMode::auto16};
  AvifAnimationTune avif_animation_tune{AvifAnimationTune::automatic};
  int avif_animation_keyframe{};
  AvifLayerConfig avif_layers{};
  bool jxl_jpeg_lossless{true};
  int max_jobs{default_max_jobs()};
  // CLI session only; apply before creating pipeline workers.
  std::vector<unsigned> cpu_affinity{};
  std::uint64_t memory_limit_bytes{
       encoding_defaults::default_memory_limit_bytes};
  // Session only: overrides automatic/manual admission without erasing the value.
  bool unlock_memory_limit{false};
  DiskSpill disk_spill{DiskSpill::automatic};
  [[nodiscard]] bool memory_unlocked() const noexcept {
    return unlock_memory_limit && memory_limit_bytes == 0;
  }
  int encode_timeout_minutes{
      encoding_defaults::default_encode_timeout_minutes};
  bool allow_wic_fallback{default_allow_wic_fallback_for_platform()};
  std::optional<int> color_primaries{};
  std::optional<int> transfer_characteristics{};
  std::optional<int> matrix_coefficients{};
  std::optional<int> color_range{};
  // 默认在视觉质量搜索未达标时交付最接近候选；未启用 visual-quality 时该值
  // 不参与编码，保持 UI、CLI 与 worker 的默认一致。
  bool visual_quality_fallback{
      encoding_defaults::default_visual_quality_fallback};
  bool strip_metadata{false};
  // Compatibility alias: either true enables both awj.log and summery.csv.
  bool write_summary{false};
  bool write_log{false};
  // Application file queues only; never used by SDK memory encoding.
  bool delete_source{false};
  // 只在 Windows 实际执行；Linux CLI 不公开也不解析这些开关。
  bool preserve_creation_time{false};
  bool preserve_modification_time{false};
  bool preserve_access_time{false};
  bool shell_close_on_finish{true};
  ImageSizeLimit image_size_limit{};
  std::wstring studio_cancel_event_name{};
  std::filesystem::path studio_queue_manifest{};
  // ponytail: empty = auto chain; kept for worker/CLI compatibility, not a Studio page action.
  std::wstring studio_large_action{};
  // Legacy CLI input-only opt-out. Studio derives it from unlock_memory_limit.
  bool unlock_max_input_file_bytes{false};
  // Internal operation/worker snapshots; never persisted in JSONC or presets.
  std::optional<encoding_defaults::MemoryPolicy> runtime_memory_policy{};
  std::optional<std::uint64_t> studio_input_limit_bytes{};
  // Runtime callback only; never serialized into presets or update manifests.
  std::function<void(std::size_t, std::size_t, std::size_t)> frame_progress{};
};

awj::compat::expected<encoding_defaults::MemoryPolicy, std::string>
operation_memory_policy(const AppConfig& cfg) {
  const bool input_unlocked = cfg.unlock_memory_limit || cfg.unlock_max_input_file_bytes;
  if (cfg.runtime_memory_policy && cfg.runtime_memory_policy->valid() &&
      cfg.runtime_memory_policy->unrestricted_memory == cfg.memory_unlocked() &&
      cfg.runtime_memory_policy->unrestricted_input == input_unlocked)
    return *cfg.runtime_memory_policy;
  if (!input_unlocked && cfg.studio_input_limit_bytes) {
    if (!*cfg.studio_input_limit_bytes)
      return awj::compat::unexpected{awj::message("Studio 输入保护快照不能为零。", "Studio input limit cannot be zero.")};
    return encoding_defaults::MemoryPolicy{*cfg.studio_input_limit_bytes, false, false};
  }
  const auto policy = encoding_defaults::system_memory_policy(
      cfg.memory_unlocked(), input_unlocked);
  if (!policy) return awj::compat::unexpected{std::string{encoding_defaults::memory_policy_unavailable_message}};
  return *policy;
}

awj::compat::expected<void, std::string> freeze_operation_memory_policy(AppConfig& cfg) {
  auto policy = operation_memory_policy(cfg);
  if (!policy) return awj::compat::unexpected{policy.error()};
  cfg.runtime_memory_policy = *policy;
  return {};
}

awj::compat::expected<void, std::string> validate_image_size_limit(const ImageSizeLimit& limit) {
  if (!manual_image_size_mode(limit.mode)) return {};
  for (const auto value : {limit.max_width, limit.max_height, limit.max_long_edge, limit.max_short_edge}) {
    if (value && (*value < 1 || *value > 1000000))
      return awj::compat::unexpected{awj::message("尺寸必须为 1～1000000 的整数。", "Dimensions must be integers from 1 to 1000000.")};
  }
  if (limit.scale_percent && (!std::isfinite(*limit.scale_percent) || *limit.scale_percent <= 0))
    return awj::compat::unexpected{awj::message("scale-percent 必须为正有限数，可以超过 100%。", "Scale must be a positive finite percentage. Values above 100 are allowed.")};
  if (limit.mode == ImageSizeLimitMode::fixed) {
    const bool has_dimensions = limit.max_width || limit.max_height || limit.max_long_edge || limit.max_short_edge;
    if (limit.scale_percent && has_dimensions) return awj::compat::unexpected{awj::message("固定模式的尺寸与缩放比例不能同时填写。", "Fixed dimensions and a scale percentage cannot be combined.")};
    if (!has_dimensions && !limit.scale_percent)
      return awj::compat::unexpected{awj::message("固定模式至少需要填写一个尺寸或缩放比例。", "Fixed mode requires a dimension or a percentage.")};
    if (limit.max_long_edge && limit.max_short_edge && *limit.max_long_edge < *limit.max_short_edge)
      return awj::compat::unexpected{awj::message("固定长边不能小于固定短边。", "The long edge cannot be shorter than the short edge.")};
    if (limit.max_width && limit.max_height &&
        ((limit.max_long_edge && std::max(*limit.max_width, *limit.max_height) != *limit.max_long_edge) ||
         (limit.max_short_edge && std::min(*limit.max_width, *limit.max_height) != *limit.max_short_edge)))
      return awj::compat::unexpected{awj::message("固定宽高与固定长边／短边互相矛盾。", "Width and height conflict with the edge lengths.")};
  }
  return {};
}

awj::compat::expected<ImageGeometryPlan, std::string> plan_image_geometry(
    std::size_t width, std::size_t height, const AppConfig& cfg) {
  if (!width || !height || width > UINT32_MAX || height > UINT32_MAX)
    return awj::compat::unexpected{awj::message("源图片显示尺寸无效。", "Invalid source dimensions.")};
  const auto& limit = cfg.image_size_limit;
  if (auto valid = validate_image_size_limit(limit); !valid) return awj::compat::unexpected{valid.error()};
  ImageGeometryPlan plan{.source_width = width, .source_height = height,
      .content_width = width, .content_height = height, .canvas_width = width, .canvas_height = height};
  const auto dimension = [](long double value, int rounding) -> awj::compat::expected<std::size_t, std::string> {
    if (!std::isfinite(value) || value > UINT32_MAX)
      return awj::compat::unexpected{awj::message("目标尺寸超过格式与整数范围。", "Target dimensions exceed the format or integer limits.")};
    const auto nearest = std::round(value);
    if (std::abs(value - nearest) <= std::numeric_limits<long double>::epsilon() * std::max(1.0L, value) * 8)
      value = nearest;
    value = rounding > 0 ? std::ceil(value) : rounding < 0 ? std::floor(value) : std::round(value);
    return static_cast<std::size_t>(std::max(1.0L, value));
  };
  if (limit.mode == ImageSizeLimitMode::fixed && !limit.scale_percent) {
    double best_coverage = -1;
    bool best_source_direction = false;
    for (const bool wide : {true, false}) {
      std::optional<std::size_t> cw, ch;
      bool consistent = true;
      const auto bind = [&](std::optional<std::size_t>& axis, std::optional<int> value) {
        if (!value) return;
        if (axis && *axis != static_cast<std::size_t>(*value)) consistent = false;
        axis = static_cast<std::size_t>(*value);
      };
      bind(cw, limit.max_width); bind(ch, limit.max_height);
      bind(wide ? cw : ch, limit.max_long_edge);
      bind(wide ? ch : cw, limit.max_short_edge);
      if (!consistent) continue;
      if (!cw) {
        auto value = dimension(static_cast<long double>(*ch) * width / height, 0);
        if (!value) continue;
        cw = wide ? std::max(*ch, *value) : std::min(*ch, *value);
      }
      if (!ch) {
        auto value = dimension(static_cast<long double>(*cw) * height / width, 0);
        if (!value) continue;
        ch = wide ? std::min(*cw, *value) : std::max(*cw, *value);
      }
      if ((wide && *cw < *ch) || (!wide && *ch < *cw)) continue;
      const auto scale = std::min(static_cast<long double>(*cw) / width, static_cast<long double>(*ch) / height);
      auto iw = dimension(width * scale, 0), ih = dimension(height * scale, 0);
      if (!iw || !ih) continue;
      *iw = std::min(*iw, *cw); *ih = std::min(*ih, *ch);
      const auto coverage = static_cast<double>(*iw) * static_cast<double>(*ih) /
          (static_cast<double>(*cw) * static_cast<double>(*ch));
      const bool source_direction = wide == (width >= height);
      if (coverage < best_coverage || (coverage == best_coverage && !source_direction && best_source_direction)) continue;
      best_coverage = coverage; best_source_direction = source_direction;
      plan.content_width = *iw; plan.content_height = *ih;
      plan.canvas_width = *cw; plan.canvas_height = *ch;
    }
    if (best_coverage < 0) return awj::compat::unexpected{awj::message("固定宽、高、长边、短边无法同时满足，请检查冲突尺寸。", "Conflicting fixed dimensions and edge lengths.")};
    plan.offset_x = (plan.canvas_width - plan.content_width) / 2;
    plan.offset_y = (plan.canvas_height - plan.content_height) / 2;
    return plan;
  }
  std::optional<long double> scale;
  const bool maximum = limit.mode == ImageSizeLimitMode::upscale;
  const auto candidate = [&](long double value) {
    scale = !scale ? value : maximum ? std::max(*scale, value) : std::min(*scale, value);
  };
  if (limit.mode == ImageSizeLimitMode::automatic) {
    candidate(1);
    if (cfg.output_format == OutputFormat::webp) candidate(16383.0L / std::max(width, height));
    if (cfg.output_format == OutputFormat::jpg) candidate(65535.0L / std::max(width, height));
  } else if (limit.mode != ImageSizeLimitMode::none) {
    if (limit.mode == ImageSizeLimitMode::manual) candidate(1);
    if (limit.scale_percent) candidate(static_cast<long double>(*limit.scale_percent) / 100);
    if (limit.max_width) candidate(static_cast<long double>(*limit.max_width) / width);
    if (limit.max_height) candidate(static_cast<long double>(*limit.max_height) / height);
    if (limit.max_long_edge) candidate(static_cast<long double>(*limit.max_long_edge) / std::max(width, height));
    if (limit.max_short_edge) candidate(static_cast<long double>(*limit.max_short_edge) / std::min(width, height));
  }
  const int rounding = limit.mode == ImageSizeLimitMode::fixed ? 0 : maximum ? 1 : -1;
  auto w = dimension(width * scale.value_or(1), rounding);
  auto h = dimension(height * scale.value_or(1), rounding);
  if (!w || !h) return awj::compat::unexpected{!w ? w.error() : h.error()};
  plan.content_width = plan.canvas_width = *w;
  plan.content_height = plan.canvas_height = *h;
  return plan;
}

std::optional<std::pair<std::size_t, std::size_t>> limited_dimensions(
    std::size_t width, std::size_t height, const AppConfig& cfg) {
  const auto plan = plan_image_geometry(width, height, cfg);
  if (!plan || !plan->changes()) return std::nullopt;
  return std::pair{plan->canvas_width, plan->canvas_height};
}

AppConfig default_app_config() { return AppConfig{}; }

#ifndef _WIN32
// Keep invalid POSIX argument bytes distinct from real Unicode text. Surrogate
// escapes are internal only; native paths are restored before filesystem use.
std::wstring argument_text_from_native(std::string_view value) {
  try {
    const auto unicode = std::filesystem::path{value}.u32string();
    if (awj::compat::ranges::none_of(unicode, [](char32_t ch) {
          return ch >= 0xd800 && ch <= 0xdfff;
        })) return {unicode.begin(), unicode.end()};
  } catch (const std::runtime_error&) {
  }
  std::wstring text;
  text.reserve(value.size());
  for (const unsigned char byte : value)
    text.push_back(byte < 0x80 ? byte : 0xdc00 + byte);
  return text;
}
#endif

std::filesystem::path path_from_argument_text(std::wstring_view value) {
#ifdef _WIN32
  return std::filesystem::path{value};
#else
  std::string native;
  std::u32string unicode;
  const auto flush = [&] {
    native += std::filesystem::path{unicode}.native();
    unicode.clear();
  };
  for (const auto ch : value) {
    if (ch >= 0xdc80 && ch <= 0xdcff) {
      flush();
      native.push_back(static_cast<char>(ch - 0xdc00));
    } else {
      unicode.push_back(static_cast<char32_t>(ch));
    }
  }
  flush();
  return std::filesystem::path{native};
#endif
}

awj::compat::expected<std::filesystem::path, std::string> normalize_path_argument(
    std::wstring_view value, std::string_view label) {
  const auto is_space = [](wchar_t ch) {
    return std::iswspace(static_cast<wint_t>(ch)) != 0;
  };
  while (!value.empty() && is_space(value.front())) {
    value.remove_prefix(1);
  }
  while (!value.empty() && is_space(value.back())) {
    value.remove_suffix(1);
  }
  if (value.empty()) {
    return awj::compat::unexpected{awj::message_format("{}不能为空。",
        "{} cannot be empty.", label)};
  }
  const bool starts_quote = value.front() == L'\"';
  const bool ends_quote = value.back() == L'\"';
  if (starts_quote != ends_quote) {
    return awj::compat::unexpected{awj::message_format("{}的双引号必须成对并包住整个路径，例如 \"D:\\\\example.jxr\"。",
        "Quote the entire {} with paired double quotes.",
        label)};
  }
  if (starts_quote) {
    value.remove_prefix(1);
    value.remove_suffix(1);
    if (value.empty()) {
      return awj::compat::unexpected{awj::message_format("{}不能为空。",
        "{} cannot be empty.", label)};
    }
  }
  if (value.find(L'\"') != std::wstring_view::npos) {
    return awj::compat::unexpected{
        awj::message_format("{}中的双引号只能成对包住整个路径。",
        "Only paired quotes around the entire {} are allowed.", label)};
  }
  return path_from_argument_text(value);
}

void apply_format_defaults(AppConfig& cfg, OutputFormat format) noexcept {
  cfg.output_format = format;
  cfg.quality = default_quality_for(format);
}

struct ParseResult {
  bool should_exit{false};
  int exit_code{0};
  AppConfig config{};
  // 用户预设在 CLI 前端加载：先用第一遍解析确定输出格式，再把对应格式的
  // 预设作为第二遍解析的基线，使显式参数与书写顺序无关。
  std::optional<std::wstring> preset_name{};
  std::optional<std::filesystem::path> preset_file{};
  std::vector<std::filesystem::path> shell_inputs{};
  std::vector<std::string> warnings{};
  // 分层解析保留 auto 线程意图，较高层修改 affinity 后仍按最终 CPU 集合计算。
  bool automatic_threads{};
  bool input_was_set{};
};

struct ArgumentParsePolicy {
  bool finalize{true};
  bool conversion_only{};
  bool override_inherited{};
  std::optional<bool> automatic_threads{};
};

namespace config_detail {

constexpr std::size_t max_output_template_length = 512;

std::wstring lower_copy(std::wstring_view text) {
  std::wstring out{text};
  awj::compat::ranges::transform(out, out.begin(),
                         [](wchar_t ch) { return std::towlower(ch); });
  return out;
}

std::string narrow_ascii(std::wstring_view text) {
  std::string out;
  out.reserve(text.size());
  for (const wchar_t ch : text) {
    out.push_back(ch <= 0x7f ? static_cast<char>(ch) : '?');
  }
  return out;
}

std::string narrow_ascii_for_diagnostics(std::wstring_view text) {
  try {
    const auto bytes = path_from_argument_text(text).u8string();
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  } catch (const std::bad_alloc&) {
    return "?";
  } catch (const std::exception&) {
    return "?";
  }
}

std::filesystem::path::string_type shell_input_key(const std::filesystem::path& path) {
  std::error_code ec;
  const auto absolute = std::filesystem::absolute(path, ec);
  auto key = (ec ? path : absolute).lexically_normal().native();
#ifdef _WIN32
  awj::compat::ranges::transform(key, key.begin(),
                         [](wchar_t ch) { return std::towlower(ch); });
#endif
  return key;
}

template <class Number>
std::optional<Number> scan_number(std::wstring_view text) {
  const auto narrow = narrow_ascii(lower_copy(text));
  const std::string_view source{narrow};
  if (!source.empty() &&
      std::isspace(static_cast<unsigned char>(source.front())) != 0) {
    return std::nullopt;
  }
  auto scanned = [&] {
    if constexpr (std::is_integral_v<Number>) {
      return scn::scan_int<Number>(source);
    } else {
      return scn::scan_value<Number>(source);
    }
  }();
  if (!scanned || scanned->begin() != scanned->end()) {
    return std::nullopt;
  }
  return scanned->value();
}

awj::compat::expected<int, std::string> parse_quality(std::wstring_view text) {
  int quality = 0;
  for (const wchar_t digit : text) {
    if (digit < L'0' || digit > L'9') return awj::compat::unexpected{awj::message("质量必须是正整数。", "Quality must be a positive integer.")};
    quality = std::min(100, quality * 10 + static_cast<int>(digit - L'0'));
  }
  if (!quality) return awj::compat::unexpected{awj::message("质量必须是正整数。", "Quality must be a positive integer.")};
  return quality;
}

awj::compat::expected<int, std::string> parse_int_range(std::wstring_view text,
                                                int min_value, int max_value,
                                                std::string_view name) {
  const auto value = scan_number<int>(text);
  if (!value) {
    return awj::compat::unexpected{awj::message_format("{} 必须是整数。",
        "{} must be an integer.", name)};
  }
  if (*value < min_value || *value > max_value) {
    return awj::compat::unexpected{awj::message_format("{} 范围必须在 {} 到 {} 之间。",
        "{} must be between {} and {}.", name,
                                       min_value, max_value)};
  }
  return *value;
}

awj::compat::expected<int, std::string> parse_auto_jobs(std::wstring_view text) {
  // CLI 和 UI 都允许“自动/auto/jthread”，避免用户必须手算预留线程数。
  const auto lower = lower_copy(text);
  if (lower == L"auto" || lower == L"jthread" || lower == L"自动") {
    return default_max_jobs();
  }
  return parse_int_range(text, 1, 128, awj::message("并发数量", "Thread count"));
}

awj::compat::expected<std::vector<unsigned>, std::string> parse_cpu_affinity(std::wstring_view text) {
  std::vector<unsigned> cpus;
  const auto parse_id = [](std::wstring_view value) -> awj::compat::expected<int, std::string> {
    if (value.empty() || !awj::compat::ranges::all_of(value, [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; }))
      return awj::compat::unexpected{awj::message("cpu-affinity 使用从 0 开始的 CPU 编号，例如 0-3,6。", "Use zero-based CPU numbers, e.g. 0-3,6.")};
    return parse_int_range(value, 0, static_cast<int>(cpu_affinity_capacity() - 1), awj::message("CPU 编号", "CPU number"));
  };
  do {
    const auto comma = text.find(L',');
    const auto item = text.substr(0, comma);
    const auto dash = item.find(L'-');
    const auto first = parse_id(item.substr(0, dash));
    const auto last = dash == std::wstring_view::npos ? first : parse_id(item.substr(dash + 1));
    if (!first) return awj::compat::unexpected{first.error()};
    if (!last) return awj::compat::unexpected{last.error()};
    if (*last < *first) return awj::compat::unexpected{awj::message("cpu-affinity 范围必须从小到大。", "CPU ranges must be in ascending order.")};
    for (auto cpu = *first; cpu <= *last; ++cpu) {
      if (awj::compat::ranges::find(cpus, static_cast<unsigned>(cpu)) != cpus.end())
        return awj::compat::unexpected{awj::message("cpu-affinity 不允许重复 CPU 编号。", "Duplicate CPU number in --cpu-affinity.")};
      cpus.push_back(static_cast<unsigned>(cpu));
    }
    if (comma == std::wstring_view::npos) break;
    text.remove_prefix(comma + 1);
  } while (true);
  return cpus;
}

awj::compat::expected<std::uint64_t, std::string> parse_memory_limit(
    std::wstring_view text) {
  const auto lower = lower_copy(text);
  if (lower == L"auto" || lower == L"自动") {
    return 0ull;
  }
  std::wstring number_part{lower};
  std::uint64_t multiplier = 1;
  const auto consume_suffix = [&](std::wstring_view suffix,
                                  std::uint64_t value) {
    if (number_part.ends_with(suffix)) {
      number_part.resize(number_part.size() - suffix.size());
      multiplier = value;
      return true;
    }
    return false;
  };
  consume_suffix(L"gib", 1024ull * 1024ull * 1024ull) ||
      consume_suffix(L"gb", 1000ull * 1000ull * 1000ull) ||
      consume_suffix(L"mib", 1024ull * 1024ull) ||
      consume_suffix(L"mb", 1000ull * 1000ull) ||
      consume_suffix(L"kib", 1024ull) || consume_suffix(L"kb", 1000ull) ||
      consume_suffix(L"b", 1ull);
  const auto value = scan_number<double>(number_part);
  if (!value || !std::isfinite(*value) || *value < 0.0) {
    return awj::compat::unexpected{
        awj::message("--memory 必须是 auto 或非负数字，可带 KiB/MiB/GiB 后缀。", "Memory must be auto or a non-negative size with an optional KiB, MiB or GiB suffix.")};
  }
  const double scaled = *value * static_cast<double>(multiplier);
  constexpr double uint64_limit =
      static_cast<double>(std::numeric_limits<std::uint64_t>::max());
  if (!std::isfinite(scaled) || scaled >= uint64_limit) {
    return awj::compat::unexpected{awj::message("--memory 超过运行时可表示范围。", "Memory exceeds the supported range.")};
  }
  if (scaled > 0.0 && scaled < 1.0) {
    return awj::compat::unexpected{
        awj::message("--memory 不能小于 1 字节；使用 auto 可由程序自动估算。", "Memory must be at least one byte.")};
  }
  return static_cast<std::uint64_t>(scaled);
}

awj::compat::expected<double, std::string> parse_double_range(std::wstring_view text,
                                                      double min_value,
                                                      double max_value,
                                                      std::string_view name) {
  const auto value = scan_number<double>(text);
  if (!value) {
    return awj::compat::unexpected{awj::message_format("{} 必须是数字。",
        "{} must be numeric.", name)};
  }
  if (!std::isfinite(*value)) {
    return awj::compat::unexpected{awj::message_format("{} 必须是有限数字。",
        "{} must be finite.", name)};
  }
  if (*value < min_value || *value > max_value) {
    return awj::compat::unexpected{awj::message_format("{} 范围必须在 {:.3f} 到 {:.3f} 之间。",
        "{} must be between {:.3f} and {:.3f}.",
                                       name, min_value, max_value)};
  }
  return *value;
}

awj::compat::expected<void, std::string> validate_native_option(std::wstring_view value,
                                                        std::string_view name) {
  constexpr std::size_t max_option_length = 512;
  if (value.empty()) {
    return awj::compat::unexpected{awj::message_format("{} 不能为空。",
        "{} cannot be empty.", name)};
  }
  if (value.size() > max_option_length) {
    return awj::compat::unexpected{awj::message_format("{} 长度不能超过 512 个字符。",
        "{} cannot exceed 512 characters.", name)};
  }
  const auto pos = value.find(L'=');
  const auto key =
      pos == std::wstring_view::npos ? value : value.substr(0, pos);
  if (key.empty()) {
    return awj::compat::unexpected{awj::message_format("{} 的 key 不能为空。",
        "{} requires a non-empty key.", name)};
  }
  for (const wchar_t ch : value) {
    if (ch < 0x20 || ch == 0x7f) {
      return awj::compat::unexpected{awj::message_format("{} 不能包含控制字符。",
        "{} cannot contain control characters.", name)};
    }
  }
  return {};
}

awj::compat::expected<void, std::string> validate_native_option(
    std::wstring_view value) {
  return validate_native_option(value, "--option");
}

awj::compat::expected<void, std::string> validate_native_key_value_option(
    std::wstring_view value, std::string_view name) {
  if (auto valid = validate_native_option(value, name); !valid) {
    return awj::compat::unexpected{valid.error()};
  }
  if (value.find(L'=') == std::wstring_view::npos) {
    return awj::compat::unexpected{awj::message_format("{} 必须为 key=value。",
        "{} must be key=value.", name)};
  }
  return {};
}

std::optional<OutputFormat> parse_output_format(std::wstring_view value) {
  auto lower = lower_copy(value);
  if (!lower.empty() && lower.front() == L'.') {
    lower.erase(lower.begin());
  }
  if (lower == L"png") {
    return OutputFormat::png;
  }
  if (lower == L"avif") {
    return OutputFormat::avif;
  }
  if (lower == L"webp") {
    return OutputFormat::webp;
  }
  if (lower == L"jxl") {
    return OutputFormat::jxl;
  }
  if (lower == L"jpg") {
    return OutputFormat::jpg;
  }
  return std::nullopt;
}

std::optional<CollisionMode> parse_collision(std::wstring_view value) {
  const auto lower = lower_copy(value);
  if (lower == L"overwrite" || lower == L"replace" || lower == L"覆盖") {
    return CollisionMode::overwrite;
  }
  if (lower == L"skip" || lower == L"skip-existing" || lower == L"跳过") {
    return CollisionMode::skip;
  }
  if (lower == L"time" || lower == L"suffix-time" || lower == L"时间") {
    return CollisionMode::suffix_time;
  }
  if (lower == L"random" || lower == L"suffix-random" || lower == L"随机") {
    return CollisionMode::suffix_random;
  }
  if (lower == L"number" || lower == L"suffix-number" ||
      lower == L"numeric" || lower == L"copy" || lower == L"编号") {
    return CollisionMode::suffix_number;
  }
  return std::nullopt;
}

std::optional<ChromaMode> parse_chroma(std::wstring_view value) {
  const auto lower = lower_copy(value);
  if (lower == L"auto" || lower == L"keep" || lower == L"保持" ||
      lower == L"自动") {
    return ChromaMode::auto_keep;
  }
  if (lower == L"444" || lower == L"4:4:4") {
    return ChromaMode::yuv444;
  }
  if (lower == L"422" || lower == L"4:2:2") {
    return ChromaMode::yuv422;
  }
  if (lower == L"400" || lower == L"4:0:0") return ChromaMode::yuv400;
  if (lower == L"420" || lower == L"4:2:0") {
    return ChromaMode::yuv420;
  }
  return std::nullopt;
}

std::string chroma_name(ChromaMode mode) {
  switch (mode) {
    case ChromaMode::yuv444:
      return "444";
    case ChromaMode::yuv422:
      return "422";
    case ChromaMode::yuv420:
      return "420";
    case ChromaMode::yuv400:
      return "400";
    case ChromaMode::auto_keep:
    default:
      return "auto";
  }
}

std::optional<ColorRepresentation> parse_color_representation(
    std::wstring_view value) {
  const auto lower = lower_copy(value);
  if (lower == L"yuv") return ColorRepresentation::yuv;
  if (lower == L"xyb") return ColorRepresentation::xyb;
  if (lower == L"source") return ColorRepresentation::source;
  if (lower == L"rgb") return ColorRepresentation::rgb_identity;
  return std::nullopt;
}

std::string color_representation_name(ColorRepresentation value) {
  switch (value) {
    case ColorRepresentation::xyb: return "xyb";
    case ColorRepresentation::source:
      return "source";
    case ColorRepresentation::rgb_identity:
      return "rgb";
    case ColorRepresentation::yuv:
    default:
      return "yuv";
  }
}

std::optional<AvifEncoderMode> parse_avif_encoder(std::wstring_view value) {
  const auto lower = lower_copy(value);
  if (lower == L"auto" || lower == L"automatic" || lower == L"自动") {
    return AvifEncoderMode::automatic;
  }

  if (lower == L"aom" || lower == L"libaom") {
    return AvifEncoderMode::aom;
  }

  return std::nullopt;
}

std::optional<AlphaModePolicy> parse_alpha_policy(std::wstring_view value) {
  const auto lower = lower_copy(value);
  if (lower == L"force" || lower == L"on" || lower == L"keep" ||
      lower == L"forced" || lower == L"强制开启" || lower == L"开启") {
    return AlphaModePolicy::force;
  }
  if (lower == L"auto" || lower == L"automatic" || lower == L"自动") {
    return AlphaModePolicy::automatic;
  }
  if (lower == L"off" || lower == L"disable" || lower == L"disabled" ||
      lower == L"strip" || lower == L"关闭" || lower == L"删除") {
    return AlphaModePolicy::off;
  }
  return std::nullopt;
}

std::string alpha_policy_name(AlphaModePolicy policy) {
  switch (policy) {
    case AlphaModePolicy::force:
      return "force";
    case AlphaModePolicy::off:
      return "off";
    case AlphaModePolicy::automatic:
    default:
      return "auto";
  }
}

std::optional<ImageSizeLimitMode> parse_image_size_limit_mode(std::wstring_view value) {
  const auto lower = lower_copy(value);
  if (lower == L"auto" || lower == L"automatic" || lower == L"common" || lower == L"自动") {
    return ImageSizeLimitMode::automatic;
  }
  if (lower == L"none" || lower == L"unlimited" || lower == L"off" || lower == L"无限制") {
    return ImageSizeLimitMode::none;
  }
  if (lower == L"manual" || lower == L"custom" || lower == L"手动") return ImageSizeLimitMode::manual;
  if (lower == L"upscale") return ImageSizeLimitMode::upscale;
  if (lower == L"downscale") return ImageSizeLimitMode::downscale;
  if (lower == L"fixed") return ImageSizeLimitMode::fixed;
  return std::nullopt;
}

std::string avif_encoder_name(AvifEncoderMode mode) {
  switch (mode) {
    case AvifEncoderMode::aom:
      return "aom";
    case AvifEncoderMode::automatic:
    default:
      return "auto";
  }
}

bool avif_bit_depth_supported(int bit_depth) noexcept {
  return bit_depth == 8 || bit_depth == 10 || bit_depth == 12;
}

bool jpegli_progressive_level_supported(int level) noexcept {
  return level >= 0 && level <= 2;
}

}  // namespace config_detail

std::string chroma_mode_name(ChromaMode mode) {
  return config_detail::chroma_name(mode);
}

std::string avif_encoder_mode_name(AvifEncoderMode mode) {
  return config_detail::avif_encoder_name(mode);
}

std::string color_representation_name(
    ColorRepresentation value) {
  return config_detail::color_representation_name(value);
}

std::string alpha_mode_policy_name(AlphaModePolicy policy) {
  return config_detail::alpha_policy_name(policy);
}

awj::compat::expected<void, std::string> validate_native_option(
    std::wstring_view value) {
  return config_detail::validate_native_option(value);
}

awj::compat::expected<int, std::string> parse_quality(std::wstring_view text) {
  return config_detail::parse_quality(text);
}

awj::compat::expected<int, std::string> parse_auto_jobs(std::wstring_view text) {
  return config_detail::parse_auto_jobs(text);
}

awj::compat::expected<std::uint64_t, std::string> parse_memory_limit(
    std::wstring_view text) {
  return config_detail::parse_memory_limit(text);
}

awj::compat::expected<double, std::string> parse_scale_percent(std::wstring_view text) {
  return config_detail::parse_double_range(text, std::numeric_limits<double>::denorm_min(),
      std::numeric_limits<double>::max(), "scale-percent");
}

awj::compat::expected<void, std::string> validate_config(const AppConfig& cfg) {
  if (cfg.avif_animation_keyframe < 0 || static_cast<int>(cfg.avif_animation_tune) < 0 || static_cast<int>(cfg.avif_animation_tune) > 2)
    return awj::compat::unexpected{awj::message("动画参数无效。", "Invalid animation settings.")};
  if (auto valid = validate_image_size_limit(cfg.image_size_limit); !valid) return valid;
  if (auto valid = validate_avif_layers(cfg.avif_layers, cfg.output_format == OutputFormat::avif,
                                       cfg.quality, cfg.visual_quality); !valid) return valid;
  // 路径存在性在 scan_images 中校验；这里专注于格式自身不能违反的编码约束。
  if (cfg.output_template.size() > config_detail::max_output_template_length) {
    return awj::compat::unexpected{
        awj::message_format("输出命名模板长度不能超过 {} 个字符。",
        "Output template cannot exceed {} characters.",
                    config_detail::max_output_template_length)};
  }
  if (cfg.color_representation != ColorRepresentation::automatic &&
      (!supports_color_selection(cfg.output_format) ||
       (cfg.color_representation != ColorRepresentation::source &&
        cfg.color_representation != default_color(cfg.output_format) &&
        cfg.color_representation != color_from_index(cfg.output_format, 2))))
    return awj::compat::unexpected{awj::message("目标格式不支持指定的颜色表示。", "The specified color representation is unavailable for this format.")};
  if (cfg.gain_map != GainMapMode::auto16 && !supports_color_selection(cfg.output_format))
    return awj::compat::unexpected{awj::message("HDR 增益图仅适用于 AVIF、JPG 和 JXL。", "HDR gain maps are available for AVIF, JPG and JXL only.")};
  if (cfg.append_png_suffix && cfg.output_format != OutputFormat::avif) {
    return awj::compat::unexpected{
        awj::message("--append-png-suffix 仅可与 AVIF 输出一起使用。", "--append-png-suffix requires AVIF output.")};
  }
  switch (cfg.output_format) {
    case OutputFormat::png:
      if (cfg.visual_quality) {
        return awj::compat::unexpected{awj::message("PNG 不支持视觉质量搜索；请使用 --quality。", "PNG does not support visual quality search. Use --quality.")};
      }
      if (cfg.speed) {
        return awj::compat::unexpected{awj::message("PNG 不支持 --speed；请移除该参数。", "PNG does not support --speed.")};
      }
      if (cfg.bit_depth && *cfg.bit_depth != 8 && *cfg.bit_depth != 16) {
        return awj::compat::unexpected{awj::message("PNG 输出仅支持 8-bit 或 16-bit RGBA；请把位深设为 8/16，或留空。", "PNG output supports 8 or 16 bits.")};
      }
      if (!supports_chroma_mode(cfg.output_format, cfg.chroma_mode)) {
        return awj::compat::unexpected{awj::message("PNG 不支持手动选择 444/422/420；请将 chroma 设为 auto。", "PNG requires automatic chroma.")};
      }
      break;
    case OutputFormat::avif:
      if (cfg.avif_encoder != AvifEncoderMode::automatic && cfg.avif_encoder != AvifEncoderMode::aom) {
        return awj::compat::unexpected{awj::message("AVIF 编码器已移除或无效；请使用 auto/aom。", "Invalid AVIF encoder. Use auto or aom.")};
      }
      if (cfg.bit_depth &&
          !config_detail::avif_bit_depth_supported(*cfg.bit_depth)) {
        return awj::compat::unexpected{
            awj::message("当前 native AVIF 输出仅支持 8、10、12-bit "
            "位深；留空表示自动选择。", "AVIF supports 8, 10 and 12 bits.")};
      }
      if (cfg.color_representation ==
          ColorRepresentation::rgb_identity) {
        if (!supports_chroma_mode(cfg.output_format, cfg.chroma_mode,
                                  cfg.color_representation)) {
          return awj::compat::unexpected{
              awj::message("RGB(A)/GBR(A) Identity AVIF 必须使用 4:4:4；请使用 --chroma auto/444。", "RGB AVIF requires --chroma auto or 444.")};
        }

        if (cfg.matrix_coefficients && *cfg.matrix_coefficients != 0) {
          return awj::compat::unexpected{
              awj::message("RGB(A)/GBR(A) Identity 与非 Identity matrix-coefficients 冲突。", "RGB conflicts with nonzero matrix coefficients.")};
        }
      } else if (cfg.color_representation != ColorRepresentation::source &&
                 cfg.matrix_coefficients && *cfg.matrix_coefficients == 0) {
        return awj::compat::unexpected{
            awj::message("YUV 颜色表示不能使用 Identity matrix-coefficients；请选择 RGB(A)/GBR(A) 或移除该参数。", "YUV cannot use the identity matrix.")};
      }

      break;
    case OutputFormat::webp:
      if (cfg.bit_depth && *cfg.bit_depth != 8) {
        return awj::compat::unexpected{
            awj::message("WebP bitstream 只支持 8-bit；请把位深设为 8，或留空保持原片。", "WebP supports 8 bits only.")};
      }
      if (!supports_chroma_mode(cfg.output_format, cfg.chroma_mode)) {
        return awj::compat::unexpected{
            awj::message("WebP 不支持手动选择 444/422/420；有损 WebP 为 8-bit 4:2:0，"
            "无损 WebP 为 8-bit ARGB。", "WebP requires automatic chroma.")};
      }
      break;
    case OutputFormat::jxl:
      if (cfg.bit_depth && *cfg.bit_depth != 8 && *cfg.bit_depth != 10 && *cfg.bit_depth != 12 && *cfg.bit_depth != 14 && *cfg.bit_depth != 16)
        return awj::compat::unexpected{awj::message("JXL 输出仅支持 8/10/12/14/16-bit；请使用支持的位深或留空按源选择 10/12/16-bit。", "JXL supports 8, 10, 12, 14 and 16 bits.")};
      if (!supports_chroma_mode(cfg.output_format, cfg.chroma_mode)) {
        return awj::compat::unexpected{
            awj::message("JXL 不支持手动选择 444/422/420；请将 chroma 设为 auto。", "JXL requires automatic chroma.")};
      }
      break;
    case OutputFormat::jpg:
      if (!supports_chroma_mode(cfg.output_format, cfg.chroma_mode))
        return awj::compat::unexpected{awj::message("400 强制灰度仅支持 AVIF；JPG 支持 auto/444/422/420。", "400 is limited to AVIF. JPG accepts auto, 444, 422 or 420.")};
      if (cfg.speed) {
        return awj::compat::unexpected{awj::message("JPG 不支持 --speed；请移除该参数。", "JPG does not support --speed.")};
      }
      if (cfg.bit_depth && *cfg.bit_depth != 8) {
        return awj::compat::unexpected{
            awj::message("JPG 底图使用 8-bit；HDR 通过 Gain Map 保存。请把输出位深设为 8，或留空。", "JPG uses an 8-bit base. Omit --depth or use 8.")};
      }
      if (!config_detail::jpegli_progressive_level_supported(
              cfg.jpegli_progressive_level)) {
        return awj::compat::unexpected{
            awj::message("JPG progressive level 只支持 0、1、2；0 表示顺序 JPEG。", "JPG progressive level must be 0, 1 or 2.")};
      }
      if (cfg.jpegli_progressive_level > 0 && !cfg.jpegli_optimize_huffman) {
        return awj::compat::unexpected{
            awj::message("JPG 渐进 JPEG 需要优化哈夫曼表；若要关闭优化，请将渐进设为 0。", "Progressive JPG requires optimized Huffman tables. Use level 0 with --no-huffman.")};
      }
      if (cfg.alpha_policy == AlphaModePolicy::force) {
        return awj::compat::unexpected{
            awj::message("JPG 不支持 alpha 输出；请使用 --alpha auto/off，或选择支持透明通道的格式。", "JPG cannot store alpha. Use --alpha auto or off.")};
      }
      break;
  }
  if (!visual_quality_weights_are_valid()) {
    return awj::compat::unexpected{
        awj::message("视觉质量权重配置无效：GMSD_WEIGHT + MSSSIM_WEIGHT 必须等于 1。", "Invalid visual metric weights. They must sum to one.")};
  }
  if (cfg.visual_quality &&
      (*cfg.visual_quality < 1 || *cfg.visual_quality > 100)) {
    return awj::compat::unexpected{awj::message("visual-quality 范围必须在 1 到 100 之间。", "Visual quality must be between 1 and 100.")};
  }
  // visual_quality 未设置时 fallback 没有工作可做，因此允许默认值保留；一旦
  // 启用搜索，native backend 才读取该开关。
  if (cfg.memory_limit_bytes > 0 &&
      cfg.memory_limit_bytes < 64ull * 1024ull * 1024ull) {
    return awj::compat::unexpected{
        awj::message("--memory 不能低于 64MiB；使用 auto 可由程序自动估算。", "Memory must be at least 64MiB. Use auto for an automatic budget.")};
  }
  return {};
}

awj::compat::expected<void, std::string> validate_execution_config(const AppConfig& cfg) {
  if (cfg.avif_encoder != AvifEncoderMode::automatic && cfg.avif_encoder != AvifEncoderMode::aom) {
    return awj::compat::unexpected{awj::message("AVIF 编码器已移除；请将 avif_encoder 修正为 auto/aom。", "Removed AVIF encoder. Choose auto or aom.")};
  }
  return {};
}

awj::compat::expected<void, std::string> finalize_config_defaults(AppConfig& cfg,
                                                          bool quality_was_set,
                                                          bool preset_was_set) {
  cfg.write_log = cfg.write_summary = cfg.write_log || cfg.write_summary;
#ifndef _WIN32
  if (cfg.output_policy == OutputPolicy::shell) {
    cfg.visual_quality.reset();
    cfg.max_jobs = default_max_jobs();
    // Preserve the configured admission value, including while a session unlock
    // takes precedence; shell workers use the same effective-memory policy.
  }
#endif
  if (!quality_was_set && !preset_was_set) {
    cfg.quality = default_quality_for(cfg.output_format);
  }
  if (cfg.output_template.empty()) {
    cfg.output_template = encoding_defaults::default_output_template;
  }
#ifndef _WIN32
  cfg.allow_wic_fallback = false;
#endif
  return validate_config(cfg);
}

#include "cli_help.inc"

awj::compat::expected<ParseResult, std::string> parse_arguments_impl(
    const std::vector<std::wstring>& args, AppConfig cfg,
    bool preset_base_active, ArgumentParsePolicy policy = {}) {
  // 每层独立检查重复参数，完整配置只在最后一层校验。
  bool preset_was_set = preset_base_active;
  bool quality_was_set = false;
  bool gain_map_was_set = false;
  bool automatic_threads = policy.automatic_threads.value_or(!preset_base_active);
  bool input_was_set = false;
  bool affinity_was_set = false;
  bool layer_count_was_set = false;
  bool progressive_was_set = false;
  AvifLayerConfig explicit_layers{};
  std::optional<int> explicit_threads;
  std::optional<std::wstring> preset_name;
  std::optional<std::filesystem::path> preset_file;
  std::vector<std::filesystem::path> shell_inputs;
  std::vector<std::wstring> positional_args;
  std::vector<std::string> warnings;
  std::array<std::optional<double>, 5> explicit_size_fields;
  std::optional<ImageSizeLimitMode> explicit_size_mode;
  const auto accept_size_field = [&](std::size_t slot, double value) {
    if (explicit_size_fields[slot] && *explicit_size_fields[slot] != value) return false;
    if (policy.override_inherited) {
      if (slot == 0 && std::none_of(explicit_size_fields.begin() + 1,
                                   explicit_size_fields.end(),
                                   [](const auto& field) { return field.has_value(); })) {
        cfg.image_size_limit.max_width.reset();
        cfg.image_size_limit.max_height.reset();
        cfg.image_size_limit.max_long_edge.reset();
        cfg.image_size_limit.max_short_edge.reset();
      } else if (slot != 0 && !explicit_size_fields[0]) {
        cfg.image_size_limit.scale_percent.reset();
      }
    }
    explicit_size_fields[slot] = value;
    return true;
  };

  auto require_value = [&](std::size_t& index, std::wstring_view option)
      -> awj::compat::expected<std::wstring, std::string> {
    if (index + 1 >= args.size()) {
      return awj::compat::unexpected{awj::message_format("{} 需要一个参数。请在该选项后补充具体值，例如路径、数字或枚举值。",
        "{} requires a value.",
          config_detail::narrow_ascii_for_diagnostics(option))};
    }
    ++index;
    return args[index];
  };

  for (std::size_t i = 0; i < args.size(); ++i) {
    const auto lower = config_detail::lower_copy(args[i]);
    if (policy.conversion_only &&
        (lower == L"-h" || lower == L"--help" || lower == L"--help-all" || lower == L"-v" || lower == L"--version" || lower == L"--lang" ||
         lower == L"-p" || lower == L"--preset" || lower == L"--preset-file" ||
         lower == L"--shell-convert" ||
         lower.starts_with(L"--studio-"))) {
      return awj::compat::unexpected{awj::message_format("预设 CLI 只能包含转换参数，不能使用控制选项 {}。",
        "Preset arguments cannot contain the control option {}.",
          config_detail::narrow_ascii_for_diagnostics(args[i]))};
    }

    if (lower == L"--lang") {
      const auto value = require_value(i, args[i]);
      if (!value || !parse_language(*value)) return awj::compat::unexpected{awj::message("--lang 只支持 auto、zh、en。", "--lang accepts auto, zh or en.")};
      continue;
    }
    if (lower == L"-h" || lower == L"--help" || lower == L"--help-all") {
      print_help(lower == L"--help-all");
      return ParseResult{.should_exit = true, .exit_code = 0, .config = cfg};
    }

    if (lower == L"-v" || lower == L"--version") {
      awj::compat::println("AWJimage {}", AWJ_BUILD_VERSION);
      return ParseResult{.should_exit = true, .exit_code = 0, .config = cfg};
    }

    if (lower == L"--avif-progressive" || lower == L"--no-avif-progressive") {
      if (policy.override_inherited && !progressive_was_set &&
          !layer_count_was_set &&
          std::none_of(explicit_layers.layers.begin(), explicit_layers.layers.end(),
                       [](const auto& layer) { return layer.specified(); })) {
        cfg.avif_layers = {};
      }
      progressive_was_set = true;
      cfg.avif_layers.automatic = lower == L"--avif-progressive";
      continue;
    }
    if (lower == L"--avif-layers") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      const auto count = config_detail::parse_int_range(*value, 2, max_avif_layers, "avif-layers");
      if (!count) return awj::compat::unexpected{count.error()};
      if (layer_count_was_set || (!policy.override_inherited && cfg.avif_layers.count))
        return awj::compat::unexpected{awj::message("渐进总层数不能重复指定。", "Specify the progressive layer count only once.")};
      if (policy.override_inherited && !progressive_was_set)
        cfg.avif_layers.automatic = false;
      layer_count_was_set = true;
      cfg.avif_layers.count = *count;
      if (policy.override_inherited) {
        for (int slot = *count; slot < max_avif_layers; ++slot) {
          if (!explicit_layers.layers[slot].specified()) cfg.avif_layers.layers[slot] = {};
        }
      }
      continue;
    }
    if (lower == L"--avif-layer-size" || lower == L"--avif-layer-scale" ||
        lower == L"--avif-layer-quality" || lower == L"--avif-layer-alpha-quality") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      if (policy.override_inherited) {
        if (auto set = set_avif_layer_option(explicit_layers, lower, *value); !set)
          return awj::compat::unexpected{set.error()};
        for (int slot = 0; slot < max_avif_layers; ++slot) {
          const auto& source = explicit_layers.layers[slot];
          auto& target = cfg.avif_layers.layers[slot];
          if (source.size || source.scale) {
            target.size = source.size;
            target.scale = source.scale;
          }
          if (source.quality) target.quality = source.quality;
          if (source.alpha_quality) target.alpha_quality = source.alpha_quality;
        }
      } else if (auto set = set_avif_layer_option(cfg.avif_layers, lower, *value); !set) {
        return awj::compat::unexpected{set.error()};
      }
      continue;
    }

    if (lower == L"--jpeg-lossless" || lower == L"--no-jpeg-lossless") {
      cfg.jxl_jpeg_lossless = lower == L"--jpeg-lossless";
      continue;
    }

    if (lower == L"--scale") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      const auto parsed = parse_scale_percent(*value);
      if (!parsed) return awj::compat::unexpected{parsed.error()};
      if (!accept_size_field(0, *parsed)) return awj::compat::unexpected{awj::message("重复的缩放比例互相矛盾。", "Conflicting scale percentages.")};
      cfg.image_size_limit.scale_percent = *parsed;
      continue;
    }

    if (lower == L"-i" || lower == L"--input") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto path = normalize_path_argument(*value, awj::message("输入路径", "Input path"));
      if (!path) {
        return awj::compat::unexpected{path.error()};
      }
      cfg.input_path = *path;
      input_was_set = true;
      shell_inputs.push_back(*path);
      continue;
    }

    if (lower == L"-o" || lower == L"--output") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto path = normalize_path_argument(*value, awj::message("输出目录", "Output directory"));
      if (!path) {
        return awj::compat::unexpected{path.error()};
      }
      cfg.output_dir = *path;
      continue;
    }

    if (lower == L"-f" || lower == L"--format") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto format = config_detail::parse_output_format(*value);
      if (!format) {
        return awj::compat::unexpected{
            awj::message_format("输出格式不支持: {}。可选值：png、avif、webp、jxl、jpg。",
        "Unsupported output format {}. Choose png, avif, webp, jxl or jpg.",
                        config_detail::narrow_ascii_for_diagnostics(*value))};
      }
      cfg.output_format = *format;
      continue;
    }

    if (lower == L"--shell-convert") {
      cfg.output_policy = OutputPolicy::shell;
      continue;
    }

    if (lower == L"-m" || lower == L"--template") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      cfg.output_template = *value;
      continue;
    }

    if (lower == L"-p" || lower == L"--preset") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      if (value->empty()) {
        return awj::compat::unexpected{awj::message("--preset 名称不能为空。", "The preset name cannot be empty.")};
      }
      preset_name = *value;
      continue;
    }

    if (lower == L"--preset-file") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto path = normalize_path_argument(*value, awj::message("预设文件路径", "Preset path"));
      if (!path) {
        return awj::compat::unexpected{path.error()};
      }
      preset_file = *path;
      continue;
    }

    if (lower == L"-q" || lower == L"--quality") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto quality = config_detail::parse_quality(*value);
      if (!quality) {
        return awj::compat::unexpected{quality.error()};
      }
      cfg.quality = *quality;
      cfg.quality_explicit = true;
      quality_was_set = true;
      continue;
    }

    if (lower == L"--visual-quality") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto visual_quality =
          config_detail::parse_quality(*value);
      if (!visual_quality) {
        return awj::compat::unexpected{visual_quality.error()};
      }
      cfg.visual_quality = *visual_quality;
      continue;
    }

    if (lower == L"--studio-cancel-event") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      cfg.studio_cancel_event_name = *value;
      continue;
    }

    if (lower == L"--studio-queue-manifest") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      cfg.studio_queue_manifest = path_from_argument_text(*value);
      continue;
    }

    if (lower == L"--studio-input-limit-bytes") {
      const auto text = require_value(i, args[i]);
      if (!text) return awj::compat::unexpected{text.error()};
      const auto value = config_detail::scan_number<std::uint64_t>(*text);
      if (!value || !*value || cfg.studio_input_limit_bytes)
        return awj::compat::unexpected{awj::message("studio-input-limit-bytes 必须是非零 uint64 字节值且只能指定一次。", "Input limit must be a nonzero byte count specified once.")};
      cfg.studio_input_limit_bytes = *value;
      continue;
    }

    if (lower == L"--studio-large-action") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto lower_value = config_detail::lower_copy(*value);
      if (lower_value != L"grid") {
        return awj::compat::unexpected{awj::message("studio-large-action 只支持 grid；旧编码路径已移除。", "Only grid is supported for large images.")};
      }
      cfg.studio_large_action = lower_value;
      continue;
    }



    if (lower == L"--unlock-memory-limit" || lower == L"--no-unlock-memory-limit") {
      cfg.unlock_memory_limit = lower == L"--unlock-memory-limit";
      continue;
    }

    if (lower == L"--unlock-max-input-file-bytes") {
      cfg.unlock_max_input_file_bytes = true;
      continue;
    }

    if (lower == L"--no-unlock-max-input-file-bytes") {
      cfg.unlock_max_input_file_bytes = false;
      continue;
    }

    if (lower == L"--visual-quality-fallback") {
      cfg.visual_quality_fallback = true;
      continue;
    }

    if (lower == L"--no-visual-quality-fallback") {
      cfg.visual_quality_fallback = false;
      continue;
    }

#ifdef _WIN32
    if (lower == L"--preserve-creation-time") {
      cfg.preserve_creation_time = true;
      continue;
    }
    if (lower == L"--preserve-modification-time") {
      cfg.preserve_modification_time = true;
      continue;
    }
    if (lower == L"--preserve-access-time") {
      cfg.preserve_access_time = true;
      continue;
    }
#endif

    if (lower == L"-d" || lower == L"--depth") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto bit_depth =
          config_detail::parse_int_range(*value, 1, 16, "bit-depth");
      if (!bit_depth) {
        return awj::compat::unexpected{bit_depth.error()};
      }
      cfg.bit_depth = std::optional<int>{*bit_depth};
      continue;
    }

    if (lower == L"--chroma") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto chroma = config_detail::parse_chroma(*value);
      if (!chroma) {
        return awj::compat::unexpected{
            awj::message_format("chroma 不支持: {}。可选值：auto、444、422、420、400。",
        "Invalid chroma {}. Choose auto, 444, 422, 420 or 400.",
                        config_detail::narrow_ascii_for_diagnostics(*value))};
      }
      cfg.chroma_mode = *chroma;
      continue;
    }

    if (lower == L"--color") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto representation =
          config_detail::parse_color_representation(*value);
      if (!representation) {
        return awj::compat::unexpected{awj::message_format("color 不支持: {}。可选值：yuv、source、rgb、xyb。",
        "Invalid color {}. Choose yuv, source, rgb or xyb.",
            config_detail::narrow_ascii_for_diagnostics(*value))};
      }
      cfg.color_representation = *representation;
      continue;
    }

    if (lower == L"--append-png-suffix") {
      cfg.append_png_suffix = true;
      continue;
    }
    if (lower == L"--gainmap") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      const auto mode = parse_gain_map(config_detail::narrow_ascii_for_diagnostics(*value));
      if (!mode) return awj::compat::unexpected{awj::message("无效的 --gainmap 模式。", "Invalid --gainmap mode. See --help-all.")};
      cfg.gain_map = *mode;
      gain_map_was_set = true;
      continue;
    }
    if (lower == L"--animation-tune") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      const auto mode = config_detail::lower_copy(*value);
      {
        if (mode == L"auto") cfg.avif_animation_tune = AvifAnimationTune::automatic;
        else if (mode == L"ssim") cfg.avif_animation_tune = AvifAnimationTune::ssim;
        else if (mode == L"psnr") cfg.avif_animation_tune = AvifAnimationTune::psnr;
        else return awj::compat::unexpected{awj::message("animation-tune 只支持 auto、ssim、psnr。", "--animation-tune accepts auto, ssim or psnr.")};
      }
      continue;
    }
    if (lower == L"--keyframe") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      const auto count = config_detail::parse_int_range(*value, 0, std::numeric_limits<int>::max(), "keyframe");
      if (!count) return awj::compat::unexpected{count.error()};
      if (*count < 0) return awj::compat::unexpected{awj::message("keyframe 必须大于等于 0。", "--keyframe must be non-negative.")};
      cfg.avif_animation_keyframe = *count;
      continue;
    }
    if (lower == L"--no-append-png-suffix") {
      cfg.append_png_suffix = false;
      continue;
    }

    if (lower == L"--jpg-progressive") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto level =
          config_detail::parse_int_range(*value, 0, 2, "jpg-progressive");
      if (!level) {
        return awj::compat::unexpected{level.error()};
      }
      cfg.jpegli_progressive_level = *level;
      if (cfg.jpegli_progressive_level > 0) {
        cfg.jpegli_optimize_huffman = true;
      }
      continue;
    }

    if (lower == L"--huffman" || lower == L"--no-huffman") {
      cfg.jpegli_optimize_huffman = lower == L"--huffman";
      continue;
    }

    if (lower == L"--aom-params") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      auto parsed = parse_aom_params(config_detail::narrow_ascii(*value));
      if (!parsed) return awj::compat::unexpected{parsed.error()};
      merge_aom_params(cfg.aom_params, *parsed);
      continue;
    }
    if (lower == L"--avif-encoder") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto encoder = config_detail::parse_avif_encoder(*value);
      if (!encoder) {
        return awj::compat::unexpected{
            awj::message_format("AVIF encoder 不支持: "
                        "{}。仅支持 auto/aom；旧 SVT/Zen 编码器已移除。",
        "Invalid AVIF encoder {}. Choose auto or aom.",
                        config_detail::narrow_ascii_for_diagnostics(*value))};
      }
      cfg.avif_encoder = *encoder;
      continue;
    }

    if (lower == L"--alpha") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto alpha_policy = config_detail::parse_alpha_policy(*value);
      if (!alpha_policy) {
        return awj::compat::unexpected{
            awj::message_format("alpha 不支持: {}。可选值：force、auto、off。",
        "Invalid alpha mode {}. Choose force, auto or off.",
                        config_detail::narrow_ascii_for_diagnostics(*value))};
      }
      cfg.alpha_policy = *alpha_policy;
      continue;
    }

    if (lower == L"--experimental-clamped-grid-padding") {
      cfg.experimental_clamped_grid_padding = true;
      continue;
    }

    if (lower == L"--no-experimental-clamped-grid-padding") {
      cfg.experimental_clamped_grid_padding = false;
      continue;
    }

    if (lower == L"-t" || lower == L"--threads") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto jobs = config_detail::parse_auto_jobs(*value);
      if (!jobs) {
        return awj::compat::unexpected{jobs.error()};
      }
      cfg.max_jobs = *jobs;
      const auto mode = config_detail::lower_copy(*value);
      automatic_threads = mode == L"auto" || mode == L"jthread" || mode == L"自动";
      explicit_threads = automatic_threads ? std::nullopt : std::optional{*jobs};
      continue;
    }

    if (lower == L"--cpu-affinity") {
      if (affinity_was_set || (!policy.override_inherited && !cfg.cpu_affinity.empty()))
        return awj::compat::unexpected{awj::message("cpu-affinity 只能指定一次。", "Specify CPU affinity only once.")};
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      auto cpus = config_detail::parse_cpu_affinity(*value);
      if (!cpus) return awj::compat::unexpected{cpus.error()};
      affinity_was_set = true;
      cfg.cpu_affinity = std::move(*cpus);
      continue;
    }

    if (lower == L"--disk-spill") {
      const auto value = require_value(i, args[i]);
      if (!value) return awj::compat::unexpected{value.error()};
      if (*value == L"auto") cfg.disk_spill = DiskSpill::automatic;
      else if (*value == L"deny") cfg.disk_spill = DiskSpill::deny;
      else if (*value == L"force") cfg.disk_spill = DiskSpill::force;
      else return awj::compat::unexpected{"--disk-spill auto|deny|force"};
      continue;
    }

    if (lower == L"--memory") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto memory_limit = config_detail::parse_memory_limit(*value);
      if (!memory_limit) {
        return awj::compat::unexpected{memory_limit.error()};
      }
      cfg.memory_limit_bytes = *memory_limit;
      continue;
    }

    if (lower == L"--resize") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto mode = config_detail::parse_image_size_limit_mode(*value);
      if (!mode) {
        return awj::compat::unexpected{awj::message("image-size-limit 支持 auto、none、upscale、downscale、fixed（兼容 manual）。", "--resize accepts auto, none, manual, upscale, downscale or fixed.")};
      }
      if (explicit_size_mode && *explicit_size_mode != *mode) return awj::compat::unexpected{awj::message("重复的尺寸模式互相矛盾。", "Conflicting resize modes.")};
      explicit_size_mode = *mode;
      cfg.image_size_limit.mode = *mode;
      continue;
    }

    if (lower == L"--width") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed = config_detail::parse_int_range(*value, 1, 1000000, "max-width");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      if (!accept_size_field(1, *parsed)) return awj::compat::unexpected{awj::message("重复的宽度参数互相矛盾。", "Conflicting widths.")};
      cfg.image_size_limit.max_width = *parsed;
      continue;
    }

    if (lower == L"--height") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed = config_detail::parse_int_range(*value, 1, 1000000, "max-height");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      if (!accept_size_field(2, *parsed)) return awj::compat::unexpected{awj::message("重复的高度参数互相矛盾。", "Conflicting heights.")};
      cfg.image_size_limit.max_height = *parsed;
      continue;
    }

    if (lower == L"--long-edge") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed = config_detail::parse_int_range(*value, 1, 1000000, "max-long-edge");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      if (!accept_size_field(3, *parsed)) return awj::compat::unexpected{awj::message("重复的长边参数互相矛盾。", "Conflicting long edges.")};
      cfg.image_size_limit.max_long_edge = *parsed;
      continue;
    }

    if (lower == L"--short-edge") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed = config_detail::parse_int_range(*value, 1, 1000000, "max-short-edge");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      if (!accept_size_field(4, *parsed)) return awj::compat::unexpected{awj::message("重复的短边参数互相矛盾。", "Conflicting short edges.")};
      cfg.image_size_limit.max_short_edge = *parsed;
      continue;
    }

    if (lower == L"--speed") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto speed = config_detail::parse_int_range(*value, 0, 10, "speed");
      if (!speed) {
        return awj::compat::unexpected{speed.error()};
      }
      cfg.speed = *speed;
      continue;
    }

    if (lower == L"--allow-wic-fallback") {
#ifdef _WIN32
      cfg.allow_wic_fallback = true;
#else
      cfg.allow_wic_fallback = false;
      warnings.emplace_back(awj::message("Linux 不支持 WIC fallback；--allow-wic-fallback 已忽略。", "WIC fallback is unavailable on Linux. Ignoring --allow-wic-fallback."));
#endif
      continue;
    }

    if (lower == L"--no-wic-fallback") {
      cfg.allow_wic_fallback = false;
      continue;
    }

    if (lower == L"--close-on-finish") {
      cfg.shell_close_on_finish = true;
      continue;
    }

    if (lower == L"--no-close-on-finish") {
      cfg.shell_close_on_finish = false;
      continue;
    }

    if (lower == L"--color-primaries") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed =
          config_detail::parse_int_range(*value, 0, 255, "color-primaries");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      cfg.color_primaries = *parsed;
      continue;
    }

    if (lower == L"--transfer-characteristics") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed = config_detail::parse_int_range(
          *value, 0, 255, "transfer-characteristics");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      cfg.transfer_characteristics = *parsed;
      continue;
    }

    if (lower == L"--matrix-coefficients") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed =
          config_detail::parse_int_range(*value, 0, 255, "matrix-coefficients");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      cfg.matrix_coefficients = *parsed;
      continue;
    }

    if (lower == L"--color-range") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto parsed =
          config_detail::parse_int_range(*value, 0, 1, "color-range");
      if (!parsed) {
        return awj::compat::unexpected{parsed.error()};
      }
      cfg.color_range = *parsed;
      continue;
    }

    if (lower == L"--timeout") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto timeout =
          config_detail::parse_int_range(*value, 1, 24 * 60, "timeout");
      if (!timeout) {
        return awj::compat::unexpected{timeout.error()};
      }
      cfg.encode_timeout_minutes = *timeout;
      continue;
    }

    if (lower == L"--collision") {
      const auto value = require_value(i, args[i]);
      if (!value) {
        return awj::compat::unexpected{value.error()};
      }
      const auto collision = config_detail::parse_collision(*value);
      if (!collision) {
        return awj::compat::unexpected{awj::message_format("冲突策略不支持: {}。可选值：overwrite、skip、number、time、random。",
        "Invalid collision mode {}. Choose overwrite, skip, number, time or random.",
            config_detail::narrow_ascii_for_diagnostics(*value))};
      }
      cfg.collision_mode = *collision;
      continue;
    }

    if (lower == L"--strip") {
      cfg.strip_metadata = true;
      continue;
    }

    if (lower == L"--keep-metadata") {
      cfg.strip_metadata = false;
      continue;
    }

    if (lower == L"--log" || lower == L"--no-log") {
      cfg.write_log = cfg.write_summary = lower == L"--log";
      continue;
    }

    if (lower == L"--delete-source" || lower == L"--no-delete-source") {
      cfg.delete_source = lower == L"--delete-source";
      continue;
    }

    if (!policy.conversion_only && !args[i].empty() && args[i].front() != L'-') {
      positional_args.push_back(args[i]);
      input_was_set = true;
      continue;
    }

    return awj::compat::unexpected{awj::message_format("未知参数: {}",
        "Unknown option: {}", config_detail::narrow_ascii_for_diagnostics(args[i]))};
  }

  if (cfg.output_policy == OutputPolicy::shell) {
    for (const auto& arg : positional_args) {
      shell_inputs.push_back(path_from_argument_text(arg));
    }
    if (shell_inputs.empty()) {
      shell_inputs.push_back(cfg.input_path);
    }
  } else if (!positional_args.empty()) {
    return awj::compat::unexpected{awj::message_format("未知参数: {}",
        "Unknown option: {}",
        config_detail::narrow_ascii_for_diagnostics(positional_args.front()))};
  }

  if (policy.finalize) {
    if (gain_map_was_set && !supports_color_selection(cfg.output_format))
      return awj::compat::unexpected{message("该格式不支持 HDR 增益图。", "This format does not support HDR gain maps.")};
    if (auto valid = finalize_config_defaults(cfg, quality_was_set, preset_was_set);
        !valid) return awj::compat::unexpected{valid.error()};
  }

  std::vector<std::filesystem::path> unique_shell_inputs;
  if (automatic_threads) {
    cfg.max_jobs = automatic_thread_budget(cfg.cpu_affinity.empty()
        ? available_processor_count() : static_cast<unsigned>(cfg.cpu_affinity.size()));
  } else if (explicit_threads) cfg.max_jobs = *explicit_threads;
  if (cfg.output_policy == OutputPolicy::shell) {
    std::vector<std::filesystem::path::string_type> seen_keys;
    unique_shell_inputs.reserve(shell_inputs.size());
    seen_keys.reserve(shell_inputs.size());
    for (const auto& input : shell_inputs) {
      const auto key = config_detail::shell_input_key(input);
      if (awj::compat::ranges::find(seen_keys, key) != seen_keys.end()) {
        continue;
      }
      seen_keys.push_back(key);
      unique_shell_inputs.push_back(input);
    }
  }

  return ParseResult{.should_exit = false,
                     .exit_code = 0,
                     .config = cfg,
                     .preset_name = std::move(preset_name),
                     .preset_file = std::move(preset_file),
                     .shell_inputs = std::move(unique_shell_inputs),
                     .warnings = std::move(warnings),
                     .automatic_threads = automatic_threads,
                     .input_was_set = input_was_set};
}

awj::compat::expected<ParseResult, std::string> parse_arguments(
    const std::vector<std::wstring>& args) {
  return parse_arguments_impl(args, default_app_config(), false);
}

awj::compat::expected<ParseResult, std::string> parse_arguments_with_preset_base(
    const std::vector<std::wstring>& args, AppConfig base) {
  return parse_arguments_impl(args, std::move(base), true);
}

// 传输已经解析的最终配置，不再次加载预设；供 worker 与契约测试共用。
std::vector<std::wstring> conversion_arguments_from_config(const AppConfig& cfg) {
  std::vector<std::wstring> args;
  args.reserve(120);
  const auto push = [&](std::wstring key, std::wstring value) {
    args.push_back(std::move(key));
    args.push_back(std::move(value));
  };
  const auto ascii = [](std::string_view text) { return std::wstring{text.begin(), text.end()}; };
  const auto path_text = [](const std::filesystem::path& path) {
#ifdef _WIN32
    return path.native();
#else
    return argument_text_from_native(path.native());
#endif
  };
  const auto optional = [&](std::wstring key, const auto& value) {
    if (value) push(std::move(key), awj::compat::format(L"{}", *value));
  };
  push(L"--input", path_text(cfg.input_path));
  if (!cfg.output_dir.empty()) push(L"--output", path_text(cfg.output_dir));
  const auto format = cfg.output_format == OutputFormat::png ? L"png"
      : cfg.output_format == OutputFormat::webp ? L"webp"
      : cfg.output_format == OutputFormat::jxl ? L"jxl"
      : cfg.output_format == OutputFormat::jpg ? L"jpg" : L"avif";
  push(L"--format", format);
  push(L"--template", cfg.output_template);
  push(L"--threads", std::to_wstring(cfg.max_jobs));
  if (!cfg.cpu_affinity.empty()) {
    std::wstring cpus;
    for (const auto cpu : cfg.cpu_affinity) {
      if (!cpus.empty()) cpus += L',';
      cpus += std::to_wstring(cpu);
    }
    push(L"--cpu-affinity", std::move(cpus));
  }
  push(L"--disk-spill", disk_spill_name(cfg.disk_spill));
  push(L"--memory", cfg.memory_limit_bytes == 0 ? L"auto"
      : awj::compat::format(L"{}b", cfg.memory_limit_bytes));
  args.push_back(cfg.unlock_memory_limit ? L"--unlock-memory-limit" : L"--no-unlock-memory-limit");
  args.push_back(cfg.unlock_max_input_file_bytes ? L"--unlock-max-input-file-bytes"
                                                : L"--no-unlock-max-input-file-bytes");
  push(L"--resize", ascii(image_size_mode_name(cfg.image_size_limit.mode)));
  if (manual_image_size_mode(cfg.image_size_limit.mode)) {
    optional(L"--width", cfg.image_size_limit.max_width);
    optional(L"--height", cfg.image_size_limit.max_height);
    optional(L"--long-edge", cfg.image_size_limit.max_long_edge);
    optional(L"--short-edge", cfg.image_size_limit.max_short_edge);
    optional(L"--scale", cfg.image_size_limit.scale_percent);
  }
  push(L"--timeout", std::to_wstring(cfg.encode_timeout_minutes));
  const auto collision = cfg.collision_mode == CollisionMode::skip ? L"skip"
      : cfg.collision_mode == CollisionMode::suffix_time ? L"time"
      : cfg.collision_mode == CollisionMode::suffix_random ? L"random"
      : cfg.collision_mode == CollisionMode::overwrite ? L"overwrite" : L"number";
  push(L"--collision", collision);
  push(L"--quality", std::to_wstring(cfg.quality));
  optional(L"--visual-quality", cfg.visual_quality);
  args.push_back(cfg.visual_quality_fallback ? L"--visual-quality-fallback"
                                            : L"--no-visual-quality-fallback");
  optional(L"--depth", cfg.bit_depth);
  optional(L"--speed", cfg.speed);
  args.push_back(cfg.allow_wic_fallback ? L"--allow-wic-fallback" : L"--no-wic-fallback");
  args.push_back(cfg.experimental_clamped_grid_padding ? L"--experimental-clamped-grid-padding"
                                                      : L"--no-experimental-clamped-grid-padding");
  args.push_back(cfg.strip_metadata ? L"--strip" : L"--keep-metadata");
  args.push_back(cfg.write_log || cfg.write_summary ? L"--log" : L"--no-log");
  args.push_back(cfg.delete_source ? L"--delete-source" : L"--no-delete-source");
#ifdef _WIN32
  if (cfg.preserve_creation_time) args.push_back(L"--preserve-creation-time");
  if (cfg.preserve_modification_time) args.push_back(L"--preserve-modification-time");
  if (cfg.preserve_access_time) args.push_back(L"--preserve-access-time");
#endif
  args.push_back(cfg.append_png_suffix ? L"--append-png-suffix" : L"--no-append-png-suffix");
  if (cfg.output_policy == OutputPolicy::shell) args.push_back(L"--shell-convert");
  args.push_back(cfg.shell_close_on_finish ? L"--close-on-finish" : L"--no-close-on-finish");
  if (cfg.output_format == OutputFormat::avif) {
    push(L"--avif-encoder", ascii(avif_encoder_mode_name(cfg.avif_encoder)));
    if (!cfg.aom_params.empty()) push(L"--aom-params", ascii(format_aom_params(cfg.aom_params)));
    push(L"--chroma", ascii(chroma_mode_name(cfg.chroma_mode)));
    push(L"--alpha", ascii(alpha_mode_policy_name(cfg.alpha_policy)));
    push(L"--animation-tune", std::wstring{avif_animation_tune_name(cfg.avif_animation_tune)});
    push(L"--keyframe", std::to_wstring(cfg.avif_animation_keyframe));
    if (cfg.avif_layers.automatic) args.push_back(L"--avif-progressive");
    optional(L"--avif-layers", cfg.avif_layers.count);
    for (int slot = 0; slot < max_avif_layers; ++slot) {
      const auto& layer = cfg.avif_layers.layers[slot];
      if (layer.size) push(L"--avif-layer-size", awj::compat::format(L"{}:{}x{}",
          slot + 1, layer.size->first, layer.size->second));
      if (layer.scale) push(L"--avif-layer-scale", awj::compat::format(L"{}:{}/{}",
          slot + 1, layer.scale->first, layer.scale->second));
      if (layer.quality) push(L"--avif-layer-quality", awj::compat::format(L"{}:{}", slot + 1, *layer.quality));
      if (layer.alpha_quality) push(L"--avif-layer-alpha-quality", awj::compat::format(L"{}:{}", slot + 1, *layer.alpha_quality));
    }
  }
  if (cfg.output_format == OutputFormat::jxl)
    args.push_back(cfg.jxl_jpeg_lossless ? L"--jpeg-lossless" : L"--no-jpeg-lossless");
  if (cfg.output_format == OutputFormat::jpg) {
    push(L"--chroma", ascii(chroma_mode_name(cfg.chroma_mode)));
    push(L"--jpg-progressive", std::to_wstring(cfg.jpegli_progressive_level));
    args.push_back(cfg.jpegli_optimize_huffman ? L"--huffman" : L"--no-huffman");
  }
  if (supports_color_selection(cfg.output_format)) {
    const auto color = cfg.color_representation == ColorRepresentation::automatic
        ? default_color(cfg.output_format) : cfg.color_representation;
    push(L"--color", ascii(color_representation_name(color)));
    push(L"--gainmap", ascii(gain_map_name(cfg.gain_map)));
  }
  optional(L"--color-primaries", cfg.color_primaries);
  optional(L"--transfer-characteristics", cfg.transfer_characteristics);
  optional(L"--matrix-coefficients", cfg.matrix_coefficients);
  optional(L"--color-range", cfg.color_range);
  return args;
}

}  // namespace awj
