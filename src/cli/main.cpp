#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../compat/stdlib_compat.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <print>
#include <cstdlib>
#include <cwctype>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <cstddef>
#include <csignal>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#pragma comment(lib, "dxgi.lib")
#else
#include <cerrno>
#include <poll.h>
#include <unistd.h>
#ifdef AWJ_CLI_DRM
#include <fcntl.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#endif
#endif

import awj.config;
import awj.avif_aom_codec;
import awj.core;
#ifndef AWJ_MEMORY_CLI_ONLY
import awj.pipeline;
#endif
import awj.decoder_registry;
import awj.preset;
import awj.encoding_defaults;
import awj.hdr_tonemap;
import awj.pixel_conversion;
import awj.image;
import awj.large_image_plan;
import awj.codec;
import awj.native_backend;
import awj.resource_planner;

namespace {

std::stop_source g_cli_stop_source;
std::atomic_bool g_cli_stop_requested{false};
#ifndef _WIN32
volatile std::sig_atomic_t g_cli_signal_seen = 0;
#endif

#ifdef _WIN32
struct Win32HandleDeleter {
  using pointer = HANDLE;
  void operator()(HANDLE value) const noexcept {
    if (value != nullptr && value != INVALID_HANDLE_VALUE) {
      CloseHandle(value);
    }
  }
};

using UniqueWin32Handle = std::unique_ptr<void, Win32HandleDeleter>;

BOOL WINAPI console_control_handler(DWORD event) {
  switch (event) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
      if (g_cli_stop_requested.exchange(true)) {
        return FALSE;
      }
      g_cli_stop_source.request_stop();
      return TRUE;
    default:
      return FALSE;
  }
}

#else

void signal_handler(int) {
  g_cli_signal_seen = 1;
}

#endif

#include "scrgb_pipe.inc"

}  // namespace

void print_line(std::string_view text) {
  awj::write_cli_line(text);
}

int list_user_presets_for_cli() {
  const auto catalog = awj::list_user_presets();
  if (!catalog) {
    print_line(std::format("[FAIL] {}", catalog.error()));
    return 1;
  }
  if (catalog->presets.empty()) {
    print_line(awj::message("[INFO] 未找到有效用户预设。预设目录位于程序同目录 preset/。", "[INFO] No valid presets in the preset/ directory beside AWJ."));
  } else {
    print_line(awj::message("[INFO] 可用用户预设：", "[INFO] Available presets"));
    for (const auto& preset : catalog->presets) {
      print_line(std::format("  {}{}", preset.name,
                             preset.description.empty()
                                 ? ""
                                 : std::format(" — {}", preset.description)));
    }
  }
  for (const auto& error : catalog->errors) {
    print_line(std::format("[WARN] {}", error));
  }
  return 0;
}

template <class Value, class Function>
std::expected<Value, std::string> capture_expected(Function&& fn) noexcept {
  try {
    return std::invoke(std::forward<Function>(fn));
  } catch (const std::exception&) {
    return std::unexpected{std::string{}};
  } catch (...) {
    return std::unexpected{std::string{}};
  }
}

int run_cli_args(std::vector<std::wstring> args) {
  awj::cli_binary_output = false;
  awj::cli_worker_output = false;
  awj::cli_chinese = awj::system_chinese();
  bool invalid_lang = false, text_action = false;
  std::wstring unknown_option;
  std::vector<std::wstring> filtered;
  filtered.reserve(args.size());
  for (std::size_t i = 0; i < args.size(); ++i) {
    const auto key = awj::config_detail::lower_copy(args[i]);
    if (key == L"--stdout-scrgb" || ((key == L"-o" || key == L"--output") && i + 1 < args.size() && args[i + 1] == L"-"))
      awj::cli_binary_output = true;
    if (key.starts_with(L"--studio-")) awj::cli_worker_output = true;
    if (key == L"--lang") {
      if (++i == args.size()) { invalid_lang = true; break; }
      const auto lang = awj::parse_language(args[i]);
      if (!lang) invalid_lang = true;
      else awj::cli_chinese = *lang == awj::Language::system ? awj::system_chinese() : *lang == awj::Language::zh;
      continue;
    }
    if (key.starts_with(L"-") && key != L"-" && !awj::cli_worker_output &&
        !awj::cli_option(awj::config_detail::narrow_ascii_for_diagnostics(key)) && unknown_option.empty())
      unknown_option = args[i];
    if (key == L"--help" || key == L"-h" || key == L"--help-all" || key == L"--version" ||
        key == L"-v" || key == L"--list-presets") text_action = true;
    filtered.push_back(std::move(args[i]));
    if (awj::cli_takes_value(key) && i + 1 < args.size()) filtered.push_back(std::move(args[++i]));
  }
  args = std::move(filtered);
  g_cli_stop_source = std::stop_source{};
  g_cli_stop_requested.store(false, std::memory_order_release);
#ifndef _WIN32
  g_cli_signal_seen = 0;
#endif
#ifdef _WIN32
  // Windows 控制台默认代码页不是 UTF-8，先切换再输出中文日志。
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
  if (!SetConsoleCtrlHandler(console_control_handler, TRUE)) {
    print_line(awj::message("[WARN] Ctrl+C 取消处理注册失败，继续运行。", "[WARN] Could not register Ctrl+C handling."));
  }
#else
  std::signal(SIGINT, signal_handler);
#endif

  try {
    if (invalid_lang || (awj::cli_binary_output && text_action)) {
      print_line(invalid_lang ? awj::message("[FAIL] --lang 只支持 auto、zh、en。", "[FAIL] --lang accepts auto, zh or en.")
                              : awj::message("[FAIL] 二进制输出不能与文本查询混用。", "[FAIL] Text queries cannot use binary stdout."));
      return 1;
    }
    if (text_action && !unknown_option.empty()) {
      print_line(awj::message_format("[FAIL] 未知参数: {}", "[FAIL] Unknown option: {}",
          awj::config_detail::narrow_ascii_for_diagnostics(unknown_option)));
      return 1;
    }
    if (args.empty()) {
      awj::print_help();
      return 0;
    }
    if (!args.empty() && args.front() == L"--studio-probe-image") {
      if (args.size() < 3 || (args[2] != L"wic" && args[2] != L"native")) {
        print_line(awj::message("图片尺寸探测参数无效。", "Invalid image probe arguments."));
        return 1;
      }
      auto probe = awj::parse_arguments(std::vector<std::wstring>{args.begin() + 3, args.end()});
      if (!probe || probe->should_exit) {
        print_line(probe ? awj::message("图片尺寸探测参数无效。", "Invalid image probe arguments.") : probe.error());
        return 1;
      }
      const auto policy = awj::operation_memory_policy(probe->config);
      if (!policy) { print_line(policy.error()); return 1; }
      const awj::encoding_defaults::ScopedMemoryPolicy memory_scope{*policy};
      auto dimensions = awj::probe_image_dimensions_for_path(
          std::filesystem::path{args[1]}, awj::DecoderRegistryOptions{.allow_wic_fallback = args[2] == L"wic"});
      if (!dimensions) { print_line(dimensions.error()); return 1; }
      print_line(std::format("{} {}", dimensions->width, dimensions->height));
      return 0;
    }
    if (args.size() == 1 && args.front() == L"--list-presets") {
      return list_user_presets_for_cli();
    }

    auto pipe = extract_pipe_options(args);
    if (!pipe) {
      print_line(std::format("[FAIL] {}", pipe.error()));
      return 1;
    }

    auto parsed = awj::parse_arguments_with_user_preset(args);
    if (!parsed) {
      print_line(std::format("[FAIL] {}", parsed.error()));
      return 1;
    }
    for (const auto& warning : parsed->warnings) {
      print_line(std::format("[WARN] {}", warning));
    }
    if (parsed->should_exit) {
      return parsed->exit_code;
    }
    if (auto affinity = awj::apply_cpu_affinity(parsed->config.cpu_affinity); !affinity) {
      print_line(std::format("[FAIL] {}", affinity.error()));
      return 1;
    }
    if (!parsed->config.cpu_affinity.empty()) {
      print_line(awj::message_format("[INFO] CPU 亲和性为 {} 个逻辑 CPU，线程预算为 {}。", "[INFO] CPU affinity: {} logical CPUs, thread budget {}.",
          parsed->config.cpu_affinity.size(), parsed->config.max_jobs));
    }
#ifndef _WIN32
    std::jthread signal_watcher{[](std::stop_token token) {
      while (!token.stop_requested()) {
        if (g_cli_signal_seen != 0) {
          if (!g_cli_stop_requested.exchange(true)) g_cli_stop_source.request_stop();
          return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{50});
      }
    }};
#endif
    if (auto valid = awj::validate_execution_config(parsed->config); !valid) {
      print_line(std::format("[FAIL] {}", valid.error()));
      return 1;
    }
    if (auto valid = awj::avif_aom_detail::validate_aom_params(parsed->config); !valid) {
      print_line(std::format("[FAIL] {}", valid.error()));
      return 1;
    }
    std::jthread studio_cancel_watcher;
#ifdef _WIN32
    UniqueWin32Handle studio_cancel_event;
    if (!parsed->config.studio_cancel_event_name.empty()) {
      studio_cancel_event.reset(OpenEventW(SYNCHRONIZE, FALSE,
                                           parsed->config.studio_cancel_event_name.c_str()));
      if (studio_cancel_event != nullptr) {
        studio_cancel_watcher = std::jthread{[](std::stop_token token, HANDLE event_handle) {
          while (!token.stop_requested()) {
            const DWORD wait = WaitForSingleObject(event_handle, 100);
            if (wait == WAIT_OBJECT_0) {
              g_cli_stop_requested.store(true, std::memory_order_release);
              g_cli_stop_source.request_stop();
              return;
            }
            if (wait != WAIT_TIMEOUT) {
              return;
            }
          }
        }, studio_cancel_event.get()};
      }
    }
#endif
    const auto exit_code = capture_expected<int>([&]() -> std::expected<int, std::string> {
      const auto token = g_cli_stop_source.get_token();
      if (pipe->active()) return run_pipe(*pipe, parsed->config, token);
#ifdef AWJ_MEMORY_CLI_ONLY
      return std::unexpected{awj::message("此无 GUI 验证目标仅接受 --stdin-scrgb。", "This test executable accepts scRGB only.")};
#else
      if (parsed->config.output_policy == awj::OutputPolicy::shell &&
          !parsed->shell_inputs.empty()) {
        return awj::run_pipeline(parsed->config, parsed->shell_inputs, token);
      }
      return awj::run_pipeline(parsed->config, token);
#endif
    });
    studio_cancel_watcher.request_stop();
    studio_cancel_watcher = {};
#ifdef _WIN32
    studio_cancel_event.reset();
#endif
    if (!exit_code) {
      if (exit_code.error().empty()) {
        print_line(awj::message("[FAIL] 运行时异常，程序已安全退出。", "[FAIL] Unexpected runtime error."));
      } else {
        print_line(std::format("[FAIL] {}", exit_code.error()));
      }
      return 1;
    }
    return *exit_code;
  } catch (const std::exception&) {
    print_line(awj::message("[FAIL] 运行时异常，程序已安全退出。", "[FAIL] Unexpected runtime error."));
    return 1;
  } catch (...) {
    print_line(awj::message("[FAIL] 未知异常，程序已安全退出。", "[FAIL] Unknown exception."));
    return 1;
  }
}

#ifdef _WIN32
int run_cli(int argc, wchar_t* argv[]) {
  std::vector<std::wstring> args;
  args.reserve(static_cast<std::size_t>(std::max(argc - 1, 0)));
  for (int i = 1; i < argc; ++i) {
    args.emplace_back(argv[i]);
  }
  return run_cli_args(std::move(args));
}
#else
int run_cli(int argc, char* argv[]) {
  std::vector<std::wstring> args;
  args.reserve(static_cast<std::size_t>(std::max(argc - 1, 0)));
  for (int i = 1; i < argc; ++i) {
    args.emplace_back(awj::argument_text_from_native(argv[i] != nullptr ? std::string_view{argv[i]} : std::string_view{}));
  }
  return run_cli_args(std::move(args));
}
#endif

#ifndef AWJ_UNIFIED_EXE
#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::setvbuf(stderr, nullptr, _IONBF, 0);
  const int exit_code = run_cli(argc, argv);
  std::fflush(stdout);
  std::fflush(stderr);
  // 部分第三方 native codec 的静态运行时会在进程静态析构阶段
  // 触发清理顺序问题。CLI 到这里时工作已完成，直接交还退出码；
  // std::_Exit 避免运行 CRT/第三方静态析构，比 ExitProcess 更稳定。
  std::_Exit(exit_code);
}
#else
int main(int argc, char* argv[]) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::setvbuf(stderr, nullptr, _IONBF, 0);
  const int exit_code = run_cli(argc, argv);
  std::fflush(stdout);
  std::fflush(stderr);
  return exit_code;
}
#endif
#endif
