#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "sdk_internal.h"
#include "../compat/stdlib_compat.h"
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#else
#include <sched.h>
#ifdef AWJ_CLI_DRM
#include <fcntl.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#endif
#endif

import awj.config;
import awj.avif_aom_codec;
import awj.core;
import awj.pipeline;
import awj.preset;
import awj.decoder_registry;
import awj.encoding_defaults;
import awj.hdr_tonemap;
import awj.pixel_conversion;
import awj.image;
import awj.large_image_plan;
import awj.codec;
import awj.native_backend;
import awj.resource_planner;
#include "native_config.h"

namespace awj_sdk {
namespace {
#include "../cli/scrgb_pipe.inc"

bool file_option(std::wstring_view key) {
  return key == L"-i" || key == L"--input" || key == L"-o" || key == L"--output" ||
      key == L"-m" || key == L"--template" || key == L"--collision" ||
      key == L"-p" || key == L"--preset" || key == L"--preset-file" ||
      key == L"--log" || key == L"--no-log" || key == L"--delete-source" ||
      key == L"--no-delete-source" || key.starts_with(L"--preserve-") ||
      key == L"--allow-wic-fallback" || key == L"--no-wic-fallback" ||
      key == L"--append-png-suffix" || key == L"--no-append-png-suffix" ||
      key == L"--stdin-scrgb" || key == L"--stdout-scrgb" ||
      key == L"--in-range" || key == L"--out-range" || key == L"--cpu-affinity";
}

struct Arguments {
  std::vector<std::wstring> tokens;
  std::wstring query;
  bool chinese{awj::system_chinese()};
  bool explicit_delete{};

  awj_status read(const awj_conversion_options& options, bool cli) {
    const auto decode = [](const char* text, std::wstring& result) {
      if (!text) return false;
      result = awj::wide_from_utf8(text);
      return awj::utf8_from_wide(result) == text;
    };
    for (uint32_t i = 0; i < options.argc; ++i) {
      std::wstring option, value;
      if (!decode(options.argv[i], option)) return fail(AWJ_INVALID_ARGUMENT, "无效的 UTF-8 参数。");
      auto key = awj::config_detail::lower_copy(option);
      const auto* entry = awj::cli_option(awj::config_detail::narrow_ascii_for_diagnostics(key));
      if (!entry || key.empty() || key.front() != L'-')
        return fail(AWJ_INVALID_ARGUMENT, "未知参数 " + awj::utf8_from_wide(option));
      if (!entry->arg.empty() && (++i >= options.argc || !decode(options.argv[i], value)))
        return fail(AWJ_INVALID_ARGUMENT, "缺少参数值或 UTF-8 无效 " + awj::utf8_from_wide(option));
      if (key == L"--lang") {
        const auto language = awj::parse_language(value);
        if (!language) return fail(AWJ_INVALID_ARGUMENT, "--lang auto|zh|en");
        chinese = *language == awj::Language::system ? awj::system_chinese() : *language == awj::Language::zh;
        continue;
      }
      if (key == L"-v" || key == L"--version" || key == L"-h" || key == L"--help" ||
          key == L"--help-all" || key == L"--list-presets") {
        if (!cli || !query.empty()) return fail(AWJ_INVALID_ARGUMENT, "查询选项只能单独用于 awj_run_cli。");
        query = key;
        continue;
      }
      if (!cli && file_option(key))
        return fail(AWJ_INVALID_ARGUMENT, "该选项需要 awj_run_cli " + awj::utf8_from_wide(option));
      if (key == L"--delete-source") explicit_delete = true;
      if ((key == L"--format" || key == L"-f") && awj::config_detail::lower_copy(value) == L"jpgli")
        value = L"jpg";
      tokens.push_back(std::move(option));
      if (!entry->arg.empty()) tokens.push_back(std::move(value));
    }
    if (!query.empty() && !tokens.empty()) return fail(AWJ_INVALID_ARGUMENT, "查询和转换不能混用。");
    if (cli && query.empty() && tokens.empty()) query = L"--help";
    return AWJ_OK;
  }
};

awj_status query_text(const Arguments& args, awj_result& output) {
  std::string text;
  if (args.query == L"--list-presets") {
    auto catalog = awj::list_user_presets(false);
    if (!catalog) return fail(AWJ_IO_ERROR, catalog.error());
    for (const auto& preset : catalog->presets)
      text += preset.name + (preset.description.empty() ? "" : " — " + preset.description) + "\n";
    for (const auto& warning : catalog->errors) text += "[WARN] " + warning + "\n";
  } else if (args.query == L"--version" || args.query == L"-v") {
    text = std::string{"AWJimage "} + awj_version() + "\n";
  } else {
    text = awj::help_text(args.query == L"--help-all", args.chinese);
  }
  const auto bytes = std::as_bytes(std::span{text.data(), text.size()});
  output.bytes.assign(bytes.begin(), bytes.end());
  return AWJ_OK;
}

// Affinity is an explicit file-CLI operation only. Restore the caller's original
// mask on every exit, including a failure during the CLI's read-back check.
struct AffinityScope {
#ifdef _WIN32
  DWORD_PTR original{};
  std::unique_lock<std::mutex> lock;
#else
  cpu_set_t original{};
#endif
  bool saved{};
  awj_status apply(const std::vector<unsigned>& cpus) {
    if (cpus.empty()) return AWJ_OK;
#ifdef _WIN32
    static std::mutex process_mask;
    lock = std::unique_lock{process_mask, std::try_to_lock};
    if (!lock) return fail(AWJ_BUSY, "另一个 SDK 任务正在使用进程亲和性。");
    DWORD_PTR system{};
    saved = GetProcessAffinityMask(GetCurrentProcess(), &original, &system) != 0;
#else
    saved = sched_getaffinity(0, sizeof(original), &original) == 0;
#endif
    if (!saved) return fail(AWJ_UNSUPPORTED, "无法读取 CPU 亲和性。");
    auto applied = awj::apply_cpu_affinity(cpus);
    return applied ? AWJ_OK : fail(AWJ_INVALID_ARGUMENT, applied.error());
  }
  ~AffinityScope() {
    if (!saved) return;
#ifdef _WIN32
    SetProcessAffinityMask(GetCurrentProcess(), original);
#else
    sched_setaffinity(0, sizeof(original), &original);
#endif
  }
};

// A timeout stops just this invocation. Context cancellation still reaches every
// in-flight job, including Native API 26 builds without std::stop_callback.
class ConversionDeadline {
  using Clock = std::chrono::steady_clock;
  std::mutex mutex_;
  std::condition_variable wake_;
  const std::chrono::minutes duration_;
  std::map<size_t, Clock::time_point> active_;
  awj::compat::stop_source local_;
  bool finished_{};
  bool expired_{};
  std::thread watcher_;

 public:
  ConversionDeadline(awj::compat::stop_token parent, int minutes, bool batch)
      : duration_(minutes) {
    if (!batch) active_.emplace(0, Clock::now() + duration_);
    watcher_ = std::thread{[this, parent] {
      std::unique_lock lock{mutex_};
      while (!finished_ && !parent.stop_requested()) {
        const auto now = Clock::now();
        for (const auto& item : active_) if (now >= item.second) expired_ = true;
        if (expired_) break;
        wake_.wait_for(lock, std::chrono::milliseconds{25});
      }
      const bool cancel = !finished_;
      lock.unlock();
      if (cancel) local_.request_stop();
    }};
  }
  ~ConversionDeadline() { finish(); }
  auto token() const { return local_.get_token(); }
  void progress(const awj::BatchProgress& event) {
    std::lock_guard guard{mutex_};
    if (event.kind == awj::BatchEventKind::item_started)
      active_[event.result.index] = Clock::now() + duration_;
    else if (event.kind == awj::BatchEventKind::item_finished)
      active_.erase(event.result.index);
  }
  bool finish() {
    if (watcher_.joinable()) {
      {
        std::lock_guard guard{mutex_};
        finished_ = true;
      }
      wake_.notify_one();
      watcher_.join();
    }
    return expired_;
  }
};

awj_status run_files(awj_context& context, awj::AppConfig& config, const PipeOptions& pipe,
    const awj_conversion_options& options, const uint8_t* data, uint64_t size, awj_result& output,
    ConversionDeadline& deadline) {
  const auto stop = deadline.token();
  Admission admission{context, config.memory_limit_bytes};
  if (!admission.acquired()) return fail(AWJ_BUSY, "context 工作集预算已占用。");
  AffinityScope affinity;
  if (auto status = affinity.apply(config.cpu_affinity); status != AWJ_OK) return status;
  std::mutex messages;
  const auto notify = [&](const std::string& text) {
    if (options.message) options.message(options.user, text.c_str());
  };
  if (pipe.active()) {
    if (pipe.input) {
      uint64_t expected{};
      if (!multiply(uint64_t{pipe.input->width} * 8, pipe.input->height, expected) ||
          expected > context.options.max_frame_bytes || expected > config.memory_limit_bytes)
        return fail(AWJ_LIMIT_EXCEEDED, "scRGB 输入超过帧预算。");
      if (size != expected) return fail(AWJ_INVALID_ARGUMENT, "scRGB 输入长度应为宽 × 高 × 8。");
    }
    auto remaining = std::as_bytes(std::span{data, static_cast<size_t>(size)});
    const auto read = [&](std::span<std::byte> destination, auto token)
        -> awj::compat::expected<size_t, std::string> {
      if (token.stop_requested()) return awj::compat::unexpected{"取消读取。"};
      const auto count = std::min(destination.size(), remaining.size());
      if (count) std::memcpy(destination.data(), remaining.data(), count);
      remaining = remaining.subspan(count);
      return count;
    };
    bool exceeded = false;
    const auto write = [&](std::span<const std::byte> bytes, auto token)
        -> awj::compat::expected<int, std::string> {
      if (token.stop_requested()) return awj::compat::unexpected{"取消输出。"};
      if (bytes.size() > config.memory_limit_bytes ||
          (options.max_output_bytes && bytes.size() > options.max_output_bytes)) {
        exceeded = true;
        return awj::compat::unexpected{"结果超过输出字节上限。"};
      }
      output.bytes.assign(bytes.begin(), bytes.end());
      output.diagnostics.conversion_bytes_known = 0;
      output.diagnostics.input_copy_bytes = size;
      return 0;
    };
    const auto result = run_pipe_io(pipe, config, stop, read, write, notify, context.options.max_frame_bytes);
    if (!result) return fail(exceeded ? AWJ_LIMIT_EXCEEDED : AWJ_UNSUPPORTED, result.error());
    return AWJ_OK;
  }
  std::string first_error;
  config.frame_progress = [&](size_t item, size_t completed, size_t total) {
    std::lock_guard guard{messages};
    notify(awj::message_format("动画 {}: 帧 {}/{}", "Animation {}, frame {}/{}", item + 1, completed, total));
  };
  auto summary = awj::run_batch(config, [&](const awj::BatchProgress& event) {
    std::lock_guard guard{messages};
    deadline.progress(event);
    if (event.kind == awj::BatchEventKind::item_finished) {
      if (!event.result.ok && first_error.empty()) first_error = event.result.message;
      if (event.result.ok && event.result.requested_visual_quality && !event.result.visual_quality_target_met)
        output.flags |= AWJ_RESULT_VISUAL_QUALITY_MISSED;
      if (event.result.ok && !event.result.skipped && !event.result.message.empty() && event.result.message != "OK")
        notify("[WARN] " + event.result.message);
    }
    if (!event.text.empty()) notify(event.text);
  }, stop);
  if (!summary) return fail(AWJ_IO_ERROR, summary.error());
  if (summary->canceled) return fail(AWJ_CANCELLED, "批处理已取消。");
  if (summary->exit_code) return fail(AWJ_IO_ERROR, first_error.empty() ? "文件批处理失败。" : first_error);
  return AWJ_OK;
}
} // namespace

awj_status convert(awj_context& context, Operation operation, const awj_conversion_options& options,
                   const awj_frame* frame, uint32_t format, const uint8_t* data, uint64_t size,
                   bool assume_srgb, awj_result& output) {
  const bool cli = operation == Operation::cli;
  Arguments args;
  if (auto status = args.read(options, cli); status != AWJ_OK) return status;
  const awj::ScopedMessageLanguage language{args.chinese};
  if (!args.query.empty()) {
    if (size) return fail(AWJ_INVALID_ARGUMENT, "查询不接受二进制输入。");
    return query_text(args, output);
  }
  PipeOptions pipe;
  if (cli) {
    auto extracted = extract_pipe_options(args.tokens);
    if (!extracted) return fail(AWJ_INVALID_ARGUMENT, extracted.error());
    pipe = *extracted;
    if (!pipe.input && size) return fail(AWJ_INVALID_ARGUMENT, "二进制输入需要 --stdin-scrgb。");
  }
  auto parsed = cli ? awj::parse_arguments_with_user_preset(args.tokens, false)
                    : awj::parse_arguments_impl(args.tokens, awj::default_app_config(), false,
                                                {.conversion_only = true});
  if (!parsed) return fail(AWJ_INVALID_ARGUMENT, parsed.error());
  auto& config = parsed->config;
  if (auto valid = awj::validate_execution_config(config); !valid)
    return fail(AWJ_INVALID_ARGUMENT, valid.error());
  if (auto valid = awj::avif_aom_detail::validate_aom_params(config); !valid)
    return fail(AWJ_INVALID_ARGUMENT, valid.error());
  if (config.delete_source && !args.explicit_delete)
    return fail(AWJ_INVALID_ARGUMENT, "移入回收站需要调用方显式传入 --delete-source。");
  if (cli && !pipe.input && !parsed->input_was_set && config.input_path == awj::default_app_config().input_path)
    return fail(AWJ_INVALID_ARGUMENT, "文件任务需要显式输入。");
  if (options.message) for (const auto& warning : parsed->warnings) options.message(options.user, warning.c_str());

  // The caller's context is a ceiling, including for presets and CLI opt-outs.
  config.max_jobs = std::min(config.max_jobs, static_cast<int>(context.options.max_threads));
  const auto budget = context.options.memory_budget_bytes;
  const bool unlock_input = config.unlock_max_input_file_bytes || config.unlock_memory_limit;
  config.memory_limit_bytes = !config.memory_limit_bytes
      ? budget : std::min(config.memory_limit_bytes, budget);
  config.unlock_memory_limit = false;
  config.unlock_max_input_file_bytes = unlock_input;
  config.runtime_memory_policy = awj::encoding_defaults::MemoryPolicy{config.memory_limit_bytes, unlock_input, false};
  if (operation == Operation::validate) return AWJ_OK;
  ConversionDeadline deadline{context.stop.get_token(), config.encode_timeout_minutes, cli && !pipe.active()};
  const auto complete = [&](awj_status status) {
    if (options.message && !output.aom_warning.empty())
      options.message(options.user, output.aom_warning.c_str());
    if (deadline.finish()) return fail(AWJ_TIMEOUT, "编码超时，已请求停止本次转换。");
    return status;
  };
  if (cli) return complete(run_files(context, config, pipe, options, data, size, output, deadline));
  config.input_path.clear();
  config.output_dir.clear();
  config.allow_wic_fallback = false;
  awj_encode_options input{};
  awj_encode_options_init(&input);
  input.copy_policy = options.copy_policy;
  switch (config.output_format) {
    case awj::OutputFormat::avif: input.codec = AWJ_CODEC_AVIF; break;
    case awj::OutputFormat::webp: input.codec = AWJ_CODEC_WEBP; break;
    case awj::OutputFormat::jxl: input.codec = AWJ_CODEC_JXL; break;
    case awj::OutputFormat::jpg: input.codec = AWJ_CODEC_JPG; break;
    case awj::OutputFormat::png: input.codec = AWJ_CODEC_PNG; break;
  }
  if (frame) return complete(encode_frame(context, *frame, input, config, output, deadline.token()));
  return complete(transcode_bytes(context, format, data, size, assume_srgb, input, config,
                         (options.flags & AWJ_CONVERT_STILL_ONLY) != 0, output, deadline.token()));
}
} // namespace awj_sdk
