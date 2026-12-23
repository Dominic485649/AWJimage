#include "../src/compat/stdlib_compat.h"
#include <slint.h>
#include <slint-platform.h>
#include <private/slint_tests_helpers.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "awj_studio_ui_smoke.h"
#include "shell_convert_window_ui_shell_smoke.h"
#include "focus_reentrancy.h"
#include "font_combo_hover.h"
#include "../src/ui/queue_model.h"
#include "../src/ui/deferred_model.h"
#include "../src/ui/slint_string_util.h"
#include "../src/ui/queue_ui_policy.h"

import awj.update_model;

#include "../src/ui/changelog_view.h"

namespace {

int fail(std::string_view message) {
  std::fwrite(message.data(), 1, message.size(), stderr);
  std::fputc('\n', stderr);
  return 1;
}

bool write_snapshot_ppm(const std::filesystem::path& path, const auto& snapshot) {
  std::ofstream file{path, std::ios::binary};
  file << "P6\n" << snapshot.width() << ' ' << snapshot.height() << "\n255\n";
  for (const auto& pixel : snapshot) {
    file.put(static_cast<char>(pixel.r));
    file.put(static_cast<char>(pixel.g));
    file.put(static_cast<char>(pixel.b));
  }
  return static_cast<bool>(file);
}

std::string ui_snapshot_font_family() {
#ifdef _WIN32
  wchar_t* raw_family = nullptr;
  std::size_t length = 0;
  if (_wdupenv_s(&raw_family, &length, L"AWJ_UI_TEST_FONT") != 0) return {};
  const std::unique_ptr<wchar_t, decltype(&std::free)> family{raw_family, &std::free};
  if (!family || !*family) return {};
  const int size = WideCharToMultiByte(CP_UTF8, 0, family.get(), -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1) return {};
  std::string utf8(static_cast<std::size_t>(size), '\0');
  if (!WideCharToMultiByte(CP_UTF8, 0, family.get(), -1, utf8.data(), size, nullptr, nullptr)) return {};
  utf8.pop_back();
  return utf8;
#else
  const auto* family = std::getenv("AWJ_UI_TEST_FONT");
  return family ? family : "";
#endif
}

int verify_font_rendering_snapshots(const std::filesystem::path& directory, float scale) {
  if (scale != 1 && scale != 1.25f && scale != 1.5f && scale != 1.75f && scale != 2)
    return fail("字体截图缩放必须为 1、1.25、1.5、1.75 或 2");
  if (!std::filesystem::create_directory(directory)) return fail("字体截图目录必须为新目录");
  auto app = AwjStudio::create();
  const auto family = ui_snapshot_font_family();
  std::vector<ComboOption> fonts{{.text = "系统默认字体", .enabled = true}};
  if (!family.empty()) fonts.push_back(ComboOption{.text = slint::SharedString{family}, .enabled = true});
  app->set_ui_font_options(std::make_shared<slint::VectorModel<ComboOption>>(std::move(fonts)));
  app->set_ui_font_index(family.empty() ? 0 : 1);
  app->set_ui_font_family(slint::SharedString{family});
  app->set_current_version(AWJ_UI_VERSION);
  app->set_selected_page(1);
  app->set_theme_index(1);
  slint::select_bundled_translation("");
  app->window().window_handle().set_const_scale_factor(scale);
  const slint::PhysicalSize size{{static_cast<std::uint32_t>(std::lround(1171 * scale)),
                                  static_cast<std::uint32_t>(std::lround(800 * scale))}};
  bool saw_wgpu = false;
  if (app->window().set_rendering_notifier([&](slint::RenderingState, slint::GraphicsAPI api) {
        saw_wgpu = saw_wgpu || api == slint::GraphicsAPI::Inaccessible;
      })) return fail("正式界面截图必须使用可核对的原生 GPU 渲染器");
  const auto click_navigation = [&](std::string_view id) {
    const auto elements = slint::testing::ElementHandle::find_by_element_id(app, id);
    if (elements.size() != 1) return false;
    const auto position = elements[0].absolute_position();
    const auto extent = elements[0].size();
    const slint::LogicalPosition point{{position.x + extent.width / 2, position.y + extent.height / 2}};
    app->window().dispatch_pointer_press_event(point, slint::PointerEventButton::Left);
    app->window().dispatch_pointer_release_event(point, slint::PointerEventButton::Left);
    return true;
  };
  std::optional<std::string> error;
  int theme = 1;
  int captured = 0;
  int frame_attempts = 0;
  bool size_requested = false;
  bool navigation_checked = false;
  auto changed_at = std::chrono::steady_clock::now();
  const auto finish = [&](std::string message) {
    if (!message.empty()) error = std::move(message);
    app->hide();
    slint::quit_event_loop();
  };
  slint::Timer frames;
  // Winit 在原生事件循环中恢复渲染表面，不能在 show 后直接假定首帧已经存在。
  frames.start(slint::TimerMode::Repeated, std::chrono::milliseconds{50}, [&] {
    try {
      if (!size_requested) {
        app->window().set_size(size);
        size_requested = true;
        changed_at = std::chrono::steady_clock::now();
        return;
      }
      const auto snapshot = app->window().take_snapshot();
      const auto actual_size = app->window().size();
      if (!snapshot || snapshot->width() != size.width || snapshot->height() != size.height ||
          actual_size.width != size.width || actual_size.height != size.height || !saw_wgpu) {
        if (++frame_attempts < 60) return;
        std::fprintf(stderr,
            "font-rendering frame requested=%ux%u window=%ux%u snapshot=%ux%u opengl=%s\n",
            size.width, size.height, actual_size.width, actual_size.height,
            snapshot ? snapshot->width() : 0, snapshot ? snapshot->height() : 0,
            saw_wgpu ? "yes" : "no");
        finish("原生窗口未生成请求尺寸的 GPU 帧");
        return;
      }
      frame_attempts = 0;
      if (std::fabs(app->window().scale_factor() - scale) > 0.001f) {
        finish("原生窗口没有使用指定的字体截图缩放比例");
        return;
      }
#ifdef _WIN32
      if (!app->window().win32_hwnd()) {
        finish("正式界面截图缺少真实 Win32 窗口");
        return;
      }
#endif
      if (!navigation_checked) {
        if (!click_navigation("AwjStudio::settings-nav") || app->get_selected_page() == 1 ||
            !click_navigation("AwjStudio::queue-nav") || app->get_selected_page() != 1 ||
            std::string_view{app->get_ui_font_family()} != family) {
          finish("原生界面的导航点击或字体一致性检查失败");
          return;
        }
        navigation_checked = true;
        changed_at = std::chrono::steady_clock::now();
        return;
      }
      if (std::chrono::steady_clock::now() - changed_at < std::chrono::milliseconds{250}) return;
      if (!write_snapshot_ppm(directory / awj::compat::format("queue-theme{}.ppm", theme), *snapshot)) {
        finish("无法写入正式界面原始 GPU 帧");
        return;
      }
      std::printf("font-rendering frame theme=%d size=%ux%u scale=%.3f api=Skia/wgpu\n",
                  theme, snapshot->width(), snapshot->height(), double(app->window().scale_factor()));
      ++captured;
      if (theme == 1) {
        theme = 2;
        app->set_theme_index(theme);
        changed_at = std::chrono::steady_clock::now();
      } else {
        finish({});
      }
    } catch (const std::exception& exception) {
      finish(exception.what());
    }
  });
  app->window().on_close_requested([&] {
    error = "正式界面截图窗口在完成前关闭";
    slint::quit_event_loop();
    return slint::CloseRequestResponse::HideWindow;
  });
  slint::Timer timeout;
  timeout.start(slint::TimerMode::SingleShot, std::chrono::seconds{30}, [&] {
    finish("等待正式界面原生 GPU 截图超时");
  });
  app->show();
  slint::run_event_loop();
  frames.stop();
  timeout.stop();
  if (error) return fail(*error);
  if (captured != 2 || !navigation_checked || !saw_wgpu) return fail("正式界面截图没有完成全部检查");
  std::printf("font-rendering snapshots scale=%.2f family=%s navigation=pass api=Skia/wgpu\n",
              scale, family.c_str());
  return 0;
}

// 1.0.14 回归：Studio「开始转换」时队列重置循环崩在 strlen(nullptr)。
// slint::SharedString 同时有 operator=(const SharedString&) 与
// operator=(const char*)；`value = {}` 会选中后者并传入空指针。下面的断言锁定
// 这个前提，真正的清空必须走 awj::studio::clear_shared_string。
static_assert(std::is_assignable_v<slint::SharedString&, const char*>,
              "slint::SharedString 不再接受 const char*：请复核 "
              "clear_shared_string 的注释与本回归测试是否仍然必要");

// Slint 1.18 native file payloads must survive without UTF-8/newline serialization.
int verify_native_file_payload() {
  namespace fs = std::filesystem;
  std::vector<fs::path> expected{fs::path{u8"/tmp/中文 space.png"},
                                 fs::path{"/tmp/line\nbreak.png"}};
#ifndef _WIN32
  expected.emplace_back(std::string{"/tmp/native-"} + char(0xff) + ".png");
#else
  expected.emplace_back(L"C:\\图片\\image.png");
#endif
  slint::DataTransfer data;
  data.set_file_paths(expected);
  const auto paths = data.file_paths();
  if (!paths || *paths != expected || data.plain_text()) {
    return fail("native file payload lost path bytes or used a text protocol");
  }
  data.set_file_paths({});
  if (data.has_file_paths() || data.file_paths()) {
    return fail("cleared native file payload retained paths");
  }
  return 0;
}

int verify_runtime_images() {
  for (const auto* name : {"ui/logo-light.png", "ui/logo-dark.png", "tests/slint_runtime_images/pixel.jpg",
                           "tests/slint_runtime_images/pixel.svg"}) {
    const auto path = (std::filesystem::path{AWJ_UI_SOURCE_DIR} / name).u8string();
    const auto image = slint::Image::load_from_path(slint::SharedString{
        std::string_view{reinterpret_cast<const char*>(path.data()), path.size()}});
    if (!image.size().width || !image.size().height) {
      return fail(awj::compat::format("required Slint runtime image decoder failed: {}", name));
    }
  }
  return 0;
}

int verify_shared_string_clearing() {
  slint::SharedString text{"worker 日志行"};
  if (text.empty()) {
    return fail("shared string setup failed");
  }
  awj::studio::clear_shared_string(text);
  if (!text.empty() || text.size() != 0) {
    return fail("clear_shared_string left content behind");
  }
  // 清空后必须能安全地跨 Slint 边界转换与读取：1.0.14 正是死在这条路径上的
  // std::string_view(nullptr) -> strlen(nullptr)。
  const std::string_view view{text};
  if (!view.empty()) {
    return fail("cleared shared string is not empty across the Slint boundary");
  }
  if (const std::string copy = awj::studio::shared_to_string(text);
      !copy.empty()) {
    return fail("shared_to_string did not round-trip the cleared string");
  }
  // 重新赋值后再清空，保证这不是只对 default-constructed 实例成立的巧合。
  text = awj::studio::to_shared("第二行日志");
  if (text.empty()) {
    return fail("shared string re-assignment failed");
  }
  awj::studio::clear_shared_string(text);
  if (!text.empty() || !awj::studio::shared_to_string(text).empty()) {
    return fail("clear_shared_string did not reset a populated string");
  }
  return 0;
}

void send_key(const slint::ComponentHandle<AwjStudio>& app,
              std::u8string_view key) {
  const slint::SharedString text{key};
  app->window().dispatch_key_press_event(text);
  app->window().dispatch_key_release_event(text);
}

void send_text_key(const slint::ComponentHandle<AwjStudio>& app,
                   std::string_view key) {
  const slint::SharedString text{key};
  app->window().dispatch_key_press_event(text);
  app->window().dispatch_key_release_event(text);
}

template<class App>
std::optional<slint::testing::ElementHandle> find_one(
    const slint::ComponentHandle<App>& app, std::string_view label,
    std::optional<slint::language::AccessibleRole> role = std::nullopt) {
  auto elements =
      slint::testing::ElementHandle::find_by_accessible_label(app, label);
  std::optional<slint::testing::ElementHandle> match;
  for (const auto& element : elements) {
    if (role && element.accessible_role() != role) {
      continue;
    }
    if (match) {
      return std::nullopt;
    }
    match = element;
  }
  return match;
}

std::string_view visual_quality_detail(bool english) {
  return english
      ? "Leave blank to let the regular quality setting control the encode directly. If you explicitly need visual-quality search, start around 50; once set, AWJ repeatedly encodes the same image and searches for the target quality with GMSD / MS-SSIM, which can significantly increase processing time."
      : "留空时由普通质量参数直接控制。若确实需要启用视觉质量搜索，建议从 50 左右开始；填写后会对同一张图反复编码，并用 GMSD / MS-SSIM 搜索目标画质，耗时会显著增加。";
}

int verify_hidden_input_unlock(const slint::ComponentHandle<AwjStudio>& app) {
  for (const auto& checkbox : slint::testing::ElementHandle::find_by_element_type_name(app, "CheckBox")) {
    const auto label = checkbox.accessible_label();
    if (label && (std::string_view{*label}.find("输入/缓冲") != std::string_view::npos ||
                  std::string_view{*label}.find("input/buffer") != std::string_view::npos))
      return fail("独立输入/缓冲解除开关仍出现在界面或可访问性树中。");
  }
  if (app->get_unlock_memory_limit() != app->get_unlock_max_input_file_bytes())
    return fail("隐藏输入保护状态与工作集解除主开关不同步。");
  return 0;
}

std::optional<slint::testing::ElementHandle> find_size_hint(
    const slint::ComponentHandle<AwjStudio>& app, std::string_view text,
    const slint::testing::ElementHandle& control) {
  using Role = slint::language::AccessibleRole;
  std::optional<slint::testing::ElementHandle> match;
  const auto position = control.absolute_position();
  const auto size = control.size();
  for (const auto& element : slint::testing::ElementHandle::find_by_accessible_label(app, text)) {
    const auto hint_position = element.absolute_position();
    if (element.accessible_role() != Role::Text || element.size().width <= 0 ||
        hint_position.x + 1 < position.x + size.width ||
        std::fabs(hint_position.y - position.y) > 100) continue;
    if (match) return std::nullopt;
    match = element;
  }
  return match;
}

int verify_parameter_hint_rows(const slint::ComponentHandle<AwjStudio>& app, bool english) {
  using Role = slint::language::AccessibleRole;
  const bool unlimited = (app->get_parameter_preset_index() == 1
      ? app->get_menu_size_limit_index() : app->get_size_limit_index()) == 1;
  const auto dimensions = find_one(app, english ? "Image size limit" : "图片尺寸限制", Role::Combobox);
  if (!dimensions) return fail("尺寸说明回归缺少尺寸策略控件。");
  const auto selected = dimensions->accessible_value();
  const std::string_view expected_selection = unlimited
      ? (english ? "Unlimited" : "无限制") : (english ? "Auto" : "自动");
  if (!selected || std::string_view{*selected} != expected_selection)
    return fail("尺寸下拉框的实际选中项与右侧说明或保存状态不一致。");
  const auto automatic_text = english ? "Automatic format dimension limits" : "自动按格式限制边长";
  if (unlimited && (!find_size_hint(app, english ? "Unlimited" : "无限制", *dimensions) ||
                    find_size_hint(app, automatic_text, *dimensions)))
    return fail("无限制模式右侧仍显示自动限制，或没有对应的无限制说明。");
  if (!unlimited && !find_size_hint(app, automatic_text, *dimensions))
    return fail("自动尺寸模式右侧没有保持原有说明。");
  if (!find_one(app, visual_quality_detail(english), Role::Text))
    return fail("视觉质量说明正文或翻译缺失。");
  for (const auto& text : slint::testing::ElementHandle::find_by_element_type_name(app, "Text")) {
    const auto label = text.accessible_label();
    if (label && (std::string_view{*label}.find("444 不等于 RGB Identity") != std::string_view::npos ||
                  std::string_view{*label}.find("444 does not imply RGB Identity") != std::string_view::npos))
      return fail("已要求删除的 RGB Identity 附加句仍显示。");
  }
  return 0;
}

int verify_memory_budget_unlock() {
  using Role = slint::language::AccessibleRole;
  slint::testing::init();
  for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) for (const int theme : {1, 2})
    for (const bool english : {false, true}) for (const float width : {800.0f, 1220.0f}) {
      auto app = AwjStudio::create();
      if (!slint::select_bundled_translation(english ? "en" : ""))
        return fail("内存解除测试缺少界面翻译。");
      app->set_theme_index(theme); app->set_language_index(english ? 1 : 0);
      app->window().window_handle().set_const_scale_factor(scale);
      const slint::PhysicalSize window_size{{static_cast<std::uint32_t>(std::lround(width * scale)),
                                              static_cast<std::uint32_t>(std::lround(2000 * scale))}};
      app->window().set_size(window_size);
      if (app->window().size().width != window_size.width || app->window().size().height != window_size.height ||
          std::fabs(app->window().scale_factor() - scale) > 0.001f)
        return fail("内存解除测试的窗口尺寸或显示缩放不符。");
      app->set_selected_page(0); app->show();
      for (const int page : {0, 1}) {
        app->set_parameter_preset_index(page);
        const auto memory = find_one(app, english ? "Memory limit" : "内存限制", Role::TextInput);
        if (!memory || !memory->accessible_enabled().value_or(false))
          return fail("解除前手动内存输入不可用。");
        memory->set_accessible_value(page ? "3.75" : "2.25");
        const auto value = memory->accessible_value();
        if (!value || *value != (page ? "3.75" : "2.25"))
          return fail("两套手动内存值未通过实际输入控件写入。");
      }
      if (app->get_memory_limit_text() != "2.25" || app->get_menu_memory_limit_text() != "3.75")
        return fail("实际内存输入没有正确回写各自的参数状态。");
      app->set_selected_page(2);
      if (verify_hidden_input_unlock(app) || app->get_unlock_memory_limit())
        return fail("内存解除的初始状态不符。");
      auto unlock = find_one(app, english ? "Lift the working-set memory budget" : "解除工作集内存预算", Role::Checkbox);
      if (!unlock) return fail("工作集解除主开关缺失。");
      unlock->invoke_accessible_default_action();
      if (verify_hidden_input_unlock(app) || !app->get_unlock_memory_limit()) return 1;
      for (const int page : {0, 1}) {
        app->set_selected_page(0); app->set_parameter_preset_index(page);
        const auto memory = find_one(app, english ? "Memory limit" : "内存限制", Role::TextInput);
        if (!memory || !memory->accessible_enabled().value_or(false))
          return fail("解除自动预算后仍应允许手动输入预算。");
        const auto value = memory->accessible_value();
        if (!value || *value != (page ? "3.75" : "2.25"))
          return fail("解除模式没有在实际输入框中保留两套手动内存值。");
        if (page == 1 && !find_one(app, english ? "New sessions keep the menu budget" : "新会话沿用菜单预算", Role::Text))
          return fail("菜单参数没有说明：新进程仍使用保存预算，不持久化本会话解除状态。");
      }
      app->set_selected_page(2);
      unlock = find_one(app, english ? "Lift the working-set memory budget" : "解除工作集内存预算", Role::Checkbox);
      if (!unlock) return fail("切换页面后工作集解除开关丢失。");
      app->set_running(true);
      if (unlock->accessible_enabled().value_or(true) || verify_hidden_input_unlock(app))
        return fail("运行中内存解除状态仍可独立修改。");
      app->set_running(false);
      unlock->invoke_accessible_default_action();
      if (verify_hidden_input_unlock(app) || app->get_unlock_memory_limit() ||
          app->get_memory_limit_text() != "2.25" || app->get_menu_memory_limit_text() != "3.75")
        return fail("关闭解除后没有同时恢复保护并保留两套手动值。");
      for (const int page : {0, 1}) {
        app->set_selected_page(0); app->set_parameter_preset_index(page);
        const auto memory = find_one(app, english ? "Memory limit" : "内存限制", Role::TextInput);
        if (!memory || !memory->accessible_enabled().value_or(false))
          return fail("关闭解除后手动内存输入没有恢复。");
        const auto value = memory->accessible_value();
        if (!value || *value != (page ? "3.75" : "2.25"))
          return fail("恢复保护后实际内存输入框没有恢复原有手动值。");
      }
      app->hide();
      std::printf("memory-unlock scale=%.2f theme=%d language=%s width=%.0f linked=true manual-preserved=true result=passed\n",
          double(scale), theme, english ? "en" : "zh", double(width));
    }
  return 0;
}

int verify_parameter_hint_policy() {
  slint::testing::init();
  for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) for (const int theme : {1, 2})
    for (const bool english : {false, true}) for (const float width : {800.0f, 1220.0f}) {
      auto app = AwjStudio::create();
      if (!slint::select_bundled_translation(english ? "en" : "")) return fail("参数说明测试翻译缺失。");
      app->set_theme_index(theme); app->set_language_index(english ? 1 : 0);
      app->window().window_handle().set_const_scale_factor(scale);
      app->window().set_size(slint::PhysicalSize({static_cast<std::uint32_t>(std::lround(width * scale)),
                                               static_cast<std::uint32_t>(std::lround(2000 * scale))}));
      app->set_selected_page(0); app->set_format_index(0); app->set_menu_format_index(0); app->show();
      for (const int page : {0, 1}) for (const int mode : {0, 1}) {
        app->set_parameter_preset_index(page);
        const auto staging = find_one(app, english ? "Disk staging" : "磁盘暂存",
            slint::language::AccessibleRole::Combobox);
        if (!staging) return fail("AVIF 资源限制缺少磁盘暂存选项。");
        staging->invoke_accessible_default_action();
        send_key(app, slint::platform::key_codes::Home);
        if (mode) send_key(app, slint::platform::key_codes::DownArrow);
        send_key(app, slint::platform::key_codes::Return);
        slint::private_api::testing::mock_elapsed_time(1);
        if ((page ? app->get_menu_disk_spill_index() : app->get_disk_spill_index()) != mode)
          return fail("磁盘暂存选项没有回写。");
        const auto dimensions = find_one(app, english ? "Image size limit" : "图片尺寸限制",
            slint::language::AccessibleRole::Combobox);
        if (!dimensions) return fail("缺少可操作的尺寸下拉框。");
        dimensions->invoke_accessible_default_action();
        send_key(app, slint::platform::key_codes::Home);
        if (mode) send_key(app, slint::platform::key_codes::DownArrow);
        send_key(app, slint::platform::key_codes::Return);
        slint::private_api::testing::mock_elapsed_time(1);
        if ((page ? app->get_menu_size_limit_index() : app->get_size_limit_index()) != mode)
          return fail("实际选择尺寸下拉框后没有回写普通/菜单的对应状态。");
        if (verify_parameter_hint_rows(app, english)) return 1;
      }
      app->hide();
      std::printf("parameter-hints scale=%.2f theme=%d language=%s width=%.0f pages=2 auto-unlimited=passed\n",
          double(scale), theme, english ? "en" : "zh", double(width));
    }
  return 0;
}

int verify_visual_detail_pixels(const slint::ComponentHandle<AwjStudio>& app,
    const auto& snapshot, bool english, int theme, float scale) {
  using Role = slint::language::AccessibleRole;
  const auto detail = find_one(app, visual_quality_detail(english), Role::Text);
  if (!detail) return fail("原生截图缺少视觉质量说明正文。");
  const auto position = detail->absolute_position();
  const auto size = detail->size();
  const int left = static_cast<int>(std::ceil((position.x + 1) * scale));
  const int right = static_cast<int>(std::floor((position.x + size.width - 1) * scale));
  const int top = static_cast<int>(std::ceil((position.y + 1) * scale));
  const int bottom = static_cast<int>(std::floor((position.y + size.height - 1) * scale));
  if (left < 0 || top < 0 || right <= left || bottom <= top ||
      right > static_cast<int>(snapshot.width()) || bottom > static_cast<int>(snapshot.height()))
    return fail("视觉质量说明的实际截图区域被裁切。");
  // 与 StudioTheme.text-muted 一致；检查整个正文区域，避免抗锯齿偶然命中单个像素。
  const std::array<int, 3> muted = theme == 2 ? std::array{173, 173, 173} : std::array{100, 116, 139};
  std::size_t matching = 0, wrong_foreground = 0;
  for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
    const auto& pixel = snapshot.begin()[static_cast<std::size_t>(y) * snapshot.width() + static_cast<std::size_t>(x)];
    const std::array<int, 3> channels{int(pixel.r), int(pixel.g), int(pixel.b)};
    bool exact_tint = true, out_of_range = false;
    for (std::size_t channel = 0; channel < channels.size(); ++channel) {
      exact_tint = exact_tint && std::abs(channels[channel] - muted[channel]) <= 4;
      out_of_range = out_of_range || (theme == 2
          ? channels[channel] > muted[channel] + 4 : channels[channel] < muted[channel] - 4);
    }
    matching += exact_tint;
    wrong_foreground += out_of_range;
  }
  std::printf("parameter-detail-pixels theme=%d language=%s scale=%.2f muted=%zu out-of-range=%zu\n",
      theme, english ? "en" : "zh", double(scale), matching, wrong_foreground);
  if (matching < 16 || wrong_foreground != 0)
    return fail("视觉质量正文像素没有使用同类说明的 text-muted 主题色。");
  return 0;
}

bool element_inside_window(const slint::ComponentHandle<AwjStudio>& app,
    const slint::testing::ElementHandle& element) {
  const auto position = element.absolute_position();
  const auto size = element.size();
  const auto window = app->window().size();
  const auto scale = app->window().scale_factor();
  return size.width > 0 && size.height > 0 && position.x >= 0 && position.y >= 0 &&
      (position.x + size.width) * scale <= window.width + 1 &&
      (position.y + size.height) * scale <= window.height + 1;
}

int verify_native_memory_controls(const slint::ComponentHandle<AwjStudio>& app,
    bool english, int view, bool unlocked) {
  using Role = slint::language::AccessibleRole;
  if (verify_hidden_input_unlock(app) || app->get_unlock_memory_limit() != unlocked) return 1;
  if (view == 2) {
    const auto checkbox = find_one(app,
        english ? "Lift the working-set memory budget" : "解除工作集内存预算", Role::Checkbox);
    if (!checkbox || checkbox->accessible_checked() != std::optional{unlocked} ||
        !checkbox->accessible_enabled().value_or(false) || !element_inside_window(app, *checkbox))
      return fail("原生设置页的主开关缺失、被裁切或实际勾选状态错误。");
    return 0;
  }
  const auto memory = find_one(app, english ? "Memory limit" : "内存限制", Role::TextInput);
  if (!memory || !element_inside_window(app, *memory) ||
      memory->accessible_enabled() != std::optional{true})
    return fail("原生参数页内存输入不可见，或解除优先级未反映到实际控件。");
  const auto value = memory->accessible_value();
  if (!value || *value != (view == 1 ? "3.75" : "2.25"))
    return fail("原生参数页的实际输入值未保留。");
  if (unlocked && (!find_one(app, english ? "Manual limit takes priority" : "手动值优先", Role::Text) ||
      !find_one(app, view == 1 ? (english ? "New sessions keep the menu budget" : "新会话沿用菜单预算")
                               : (english ? "Manual value preserved" : "保留手动值"), Role::Text)))
    return fail("原生参数页没有显示解除状态或对应的手动预算说明。");
  return verify_parameter_hint_rows(app, english);
}

int verify_memory_policy_native_snapshots(const std::filesystem::path& directory,
    float scale, float width) {
  if ((scale != 1 && scale != 1.25f && scale != 1.5f && scale != 2) ||
      !std::isfinite(width) || width < 800 || width > 1800)
    return fail("内存截图的缩放或逻辑宽度不受支持。");
  if (!std::filesystem::create_directory(directory)) return fail("内存截图目录必须为新目录。");
  bool saw_wgpu = false;
  auto app = AwjStudio::create();
  app->window().window_handle().set_const_scale_factor(scale);
  app->set_current_version(AWJ_UI_VERSION);
  app->set_size_limit_index(1); app->set_menu_size_limit_index(1);
  app->set_memory_limit_text("2.25"); app->set_menu_memory_limit_text("3.75");
  app->set_format_index(0); app->set_menu_format_index(0);
  const slint::PhysicalSize requested{{static_cast<std::uint32_t>(std::lround(width * scale)),
                                       static_cast<std::uint32_t>(std::lround(1000 * scale))}};
  if (app->window().set_rendering_notifier([&](slint::RenderingState, slint::GraphicsAPI api) {
        saw_wgpu = saw_wgpu || api == slint::GraphicsAPI::Inaccessible;
      })) return fail("内存参数像素验证需要真实原生渲染器。");
  std::optional<std::string> error;
  int state = 0, captured = 0, frame_attempts = 0;
  bool size_requested = false, configured = false, scrolled = false;
  auto changed_at = std::chrono::steady_clock::now();
  const auto finish = [&](std::string message) {
    if (!message.empty()) error = std::move(message);
    app->hide();
    slint::quit_event_loop();
  };
  slint::Timer frames;
  // Winit 必须先运行事件循环才能创建窗口和恢复 Skia 表面。
  frames.start(slint::TimerMode::Repeated, std::chrono::milliseconds{50}, [&] {
    try {
      if (!size_requested) {
        app->window().set_size(requested);
        size_requested = true;
        return;
      }
      const auto snapshot = app->window().take_snapshot();
      const auto actual = app->window().size();
      if (!snapshot || snapshot->width() != requested.width || snapshot->height() != requested.height ||
          actual.width != requested.width || actual.height != requested.height || !saw_wgpu) {
        if (++frame_attempts < 60) return;
        std::fprintf(stderr, "memory-native requested=%ux%u window=%ux%u snapshot=%ux%u opengl=%s\n",
            requested.width, requested.height, actual.width, actual.height,
            snapshot ? snapshot->width() : 0, snapshot ? snapshot->height() : 0,
            saw_wgpu ? "yes" : "no");
        finish("原生窗口没有生成请求尺寸的 Skia 帧。");
        return;
      }
      frame_attempts = 0;
      if (std::fabs(app->window().scale_factor() - scale) > 0.001f) {
        finish("内存参数原生窗口缩放与请求不符。");
        return;
      }
#ifdef _WIN32
      if (!app->window().win32_hwnd()) {
        finish("内存参数截图缺少真实 Win32 窗口。");
        return;
      }
#endif
      const int language = state / 12;
      const int theme = (state / 6) % 2 + 1;
      const int stage = (state / 3) % 2;
      const int view = state % 3;
      const int page = view == 2 ? 2 : 0;
      if (!configured) {
        if (!slint::select_bundled_translation(language ? "en" : "")) {
          finish("内存参数原生截图缺少翻译。");
          return;
        }
        app->set_language_index(language); app->set_theme_index(theme);
        app->set_unlock_memory_limit(stage != 0);
        app->set_selected_page(page); app->set_parameter_preset_index(view == 1 ? 1 : 0);
        configured = true; scrolled = false;
        changed_at = std::chrono::steady_clock::now();
        return;
      }
      if (std::chrono::steady_clock::now() - changed_at < std::chrono::milliseconds{250}) return;
      if (!scrolled) {
        app->window().dispatch_pointer_scroll_event(slint::LogicalPosition({width - 30, 500}),
            0, view == 2 ? -100000 : 100000);
        scrolled = true;
        changed_at = std::chrono::steady_clock::now();
        return;
      }
      const int checked = verify_native_memory_controls(app, language != 0, view, stage != 0) ||
          (view != 2 && verify_visual_detail_pixels(app, *snapshot, language != 0, theme, scale));
      if (checked) {
        (void)write_snapshot_ppm(directory / awj::compat::format(
            "failed-lang{}-theme{}-view{}-unlocked{}.ppm", language, theme, view, stage), *snapshot);
        finish("原生控件、说明或正文像素检查失败；失败帧已保留。");
        return;
      }
      // 三页/两状态均验证，仅保留普通参数页和设置页解除后的八张代表帧。
      if (stage && view != 1) {
        if (!write_snapshot_ppm(directory / awj::compat::format(
            "lang{}-theme{}-page{}-format0-unlocked.ppm", language, theme, page), *snapshot)) {
          finish("无法保存聚焦内存界面的原生帧。");
          return;
        }
        ++captured;
      }
      std::printf("memory-native language=%s theme=%d view=%d unlocked=%d size=%ux%u scale=%.2f api=Skia/wgpu controls=passed\n",
          language ? "en" : "zh", theme, view, stage, snapshot->width(), snapshot->height(), double(scale));
      std::fflush(stdout);
      ++state;
      if (state == 24) { finish({}); return; }
      configured = false;
    } catch (const std::exception& exception) {
      finish(exception.what());
    }
  });
  app->window().on_close_requested([&] {
    error = "原生内存截图窗口在验证完成前关闭。";
    slint::quit_event_loop();
    return slint::CloseRequestResponse::HideWindow;
  });
  slint::Timer timeout;
  timeout.start(slint::TimerMode::SingleShot, std::chrono::seconds{45}, [&] {
    finish("等待聚焦内存界面原生截图超时。");
  });
  app->show();
  slint::run_event_loop();
  frames.stop(); timeout.stop();
  if (error) return fail(*error);
  if (state != 24 || captured != 8 || !saw_wgpu)
    return fail("原生内存截图未完成中英、明暗、普通/菜单/设置与解除前后全部检查。");
  std::printf("memory-policy-snapshots scale=%.2f states=%d representative-frames=%d result=passed\n",
      double(scale), state, captured);
  return 0;
}

int verify_fixed_size_inputs() {
  using Role = slint::language::AccessibleRole;
  slint::testing::init();
  for (const float scale : {1.0f, 1.5f}) for (const int theme : {1, 2})
    for (const bool english : {false, true}) {
      auto app = AwjStudio::create();
      if (!slint::select_bundled_translation(english ? "en" : "")) return fail("尺寸互斥测试翻译缺失。");
      app->set_theme_index(theme); app->set_language_index(english ? 1 : 0);
      app->window().window_handle().set_const_scale_factor(scale);
      app->set_selected_page(0); app->set_format_index(1); app->set_menu_format_index(1);
      for (const int page : {0, 1}) for (const float width : {800.0f, 1800.0f}) {
        app->set_parameter_preset_index(page);
        const slint::PhysicalSize size{{static_cast<std::uint32_t>(std::lround(width * scale)),
                                        static_cast<std::uint32_t>(std::lround(2000 * scale))}};
        app->window().set_size(size); app->show();
        if (app->window().size().width != size.width || std::fabs(app->window().scale_factor() - scale) > 0.001f)
          return fail("尺寸互斥测试的实际窗口缩放不符。");
        const auto dimensions = [&](const std::array<const char*, 4>& values) {
          if (page) {
            app->set_menu_max_width_text(values[0]); app->set_menu_max_height_text(values[1]);
            app->set_menu_max_long_edge_text(values[2]); app->set_menu_max_short_edge_text(values[3]);
          } else {
            app->set_max_width_text(values[0]); app->set_max_height_text(values[1]);
            app->set_max_long_edge_text(values[2]); app->set_max_short_edge_text(values[3]);
          }
        };
        const auto percent = [&](const char* value) {
          if (page) app->set_menu_scale_percent_text(value); else app->set_scale_percent_text(value);
        };
        const auto mode = [&](int value) {
          if (page) app->set_menu_size_limit_index(value); else app->set_size_limit_index(value);
        };
        const auto check = [&](bool dimension_enabled, bool percent_enabled) {
          slint::private_api::testing::mock_elapsed_time(1);
          const std::array zh{"宽度", "高度", "长边", "短边", "缩放比例"};
          const std::array en{"Width", "Height", "Long edge", "Short edge", "Scale percent"};
          for (std::size_t i = 0; i < zh.size(); ++i) {
            const auto field = find_one(app, english ? en[i] : zh[i], Role::TextInput);
            const bool expected = i == 4 ? percent_enabled : dimension_enabled;
            if (!field || field->accessible_enabled() != std::optional{expected})
              return fail(awj::compat::format("尺寸互斥状态错误：scale={} theme={} language={} page={} width={} field={} expected={}",
                  scale, theme, english ? "en" : "zh", page, width, en[i], expected));
            if (field->size().width <= 0 || field->absolute_position().x < 0 ||
                field->absolute_position().x + field->size().width > width + 1)
              return fail("尺寸互斥输入框在宽窄布局中被裁切。");
          }
          return 0;
        };
        dimensions({"", "", "", ""}); percent(""); mode(4);
        if (check(true, true)) return 1;
        for (std::size_t i = 0; i < 4; ++i) {
          std::array<const char*, 4> values{"", "", "", ""}; values[i] = "512";
          dimensions(values);
          if (check(true, false)) return 1;
          dimensions({"", "", "", ""});
          if (check(true, true)) return 1;
        }
        percent("200.5");
        if (check(false, true)) return 1;
        app->set_running(true);
        if (check(false, false)) return 1;
        app->set_running(false);
        if (check(false, true)) return 1;
        percent("");
        if (check(true, true)) return 1;
        for (const int manual : {2, 3}) {
          mode(manual); dimensions({"512", "256", "512", "256"}); percent("200.5");
          if (check(true, true)) return 1;
        }
        mode(4);
        if (check(true, false) || !(page ? app->get_menu_scale_percent_text() : app->get_scale_percent_text()).empty())
          return fail("从组合缩放切换固定尺寸时没有清除冲突比例。");
        dimensions({"", "", "", ""}); mode(3); percent("25"); mode(4);
        if (check(false, true) || (page ? app->get_menu_scale_percent_text() : app->get_scale_percent_text()) != "25")
          return fail("切换固定模式丢弃了单独填写的比例。");
        dimensions({"512", "", "", ""}); percent("100");
        if (check(true, false)) return 1;
        dimensions({"", "", "", ""});
        if (check(false, true)) return 1;
        percent("");
        if (check(true, true)) return 1;
        std::printf("fixed-size-inputs scale=%.2f theme=%d language=%s page=%d width=%.0f passed\n",
            double(scale), theme, english ? "en" : "zh", page, double(width));
      }
      app->hide();
    }
  return 0;
}

int verify_template_token_layout(const slint::ComponentHandle<AwjStudio>& app,
                                 float window_width, bool english) {
  app->window().set_size(slint::LogicalSize({window_width, 560.0f}));
  const auto collision = find_one(app, english ? "On conflict" : "重复处理",
                                  slint::language::AccessibleRole::Combobox);
  if (!collision || collision->absolute_position().x + collision->size().width > window_width - 10) {
    return fail(awj::compat::format("collision dropdown overflows: window={} right={}", window_width, collision ? collision->absolute_position().x + collision->size().width : -1));
  }
  const std::array<std::string_view, 6> zh{"参数", "日期", "时间", "随机", "哈希", "SHA"};
  const std::array<std::string_view, 6> en{"Params", "Date", "Time", "Rand", "Hash", "SHA"};
  const auto& labels = english ? en : zh;
  std::vector<slint::testing::ElementHandle> buttons;
  buttons.reserve(labels.size());
  for (const auto label : labels) {
    auto button = find_one(app, label, slint::language::AccessibleRole::Button);
    if (!button) {
      return fail(awj::compat::format("template token button '{}' is missing", label));
    }
    buttons.push_back(*button);
  }

  const float expected_width = buttons.front().size().width;
  if (std::fabs(expected_width - (english ? 68.0f : 70.0f)) > 0.5f) {
    return fail(awj::compat::format("template token button width changed: {:.1f}px",
                            expected_width));
  }
  for (const auto& button : buttons) {
    if (std::fabs(button.size().width - expected_width) > 0.5f) {
      return fail("template token buttons are not equal width");
    }
  }

  const auto y = [&buttons](std::size_t index) {
    return buttons[index].absolute_position().y;
  };
  const auto x = [&buttons](std::size_t index) {
    return buttons[index].absolute_position().x;
  };
  for (std::size_t index = 1; index < buttons.size(); ++index) {
    if (std::fabs(y(index) - y(0)) > 0.5f || x(index) <= x(index - 1)) {
      return fail("template token buttons did not form one aligned row");
    }
  }
  const float sha_right = x(5) + buttons[5].size().width;
  const float collision_right = collision->absolute_position().x + collision->size().width;
  if (window_width == 747.0f && std::fabs(sha_right - collision_right) > 1.0f)
    return fail(awj::compat::format("SHA and collision dropdown are not aligned: {:.1f}px", sha_right - collision_right));
  if (sha_right > window_width - 10.0f)
    return fail("SHA button overflows the queue header");
  const auto format = find_one(app, english ? "Queue output format" : "队列输出格式",
                               slint::language::AccessibleRole::Combobox);
  const auto preset = find_one(app, english ? "Queue preset" : "队列预设",
                               slint::language::AccessibleRole::Combobox);
  if (!format || !preset || std::fabs(format->size().width - preset->size().width) > 0.5f ||
      std::fabs(preset->absolute_position().x + preset->size().width - sha_right) > 1.0f)
    return fail("fixed queue selectors do not share the SHA right edge");
  return 0;
}

int verify_menu_toolbar_layout(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  app->set_selected_page(0);
  app->set_parameter_preset_index(1);
  for (const int language : {0, 1}) {
    slint::select_bundled_translation(language ? "en" : "");
    app->set_language_index(language);
    std::array<float, 2> narrow_widths{};
    for (const float width : {747.0f, 1171.0f, 1800.0f}) {
      app->window().set_size(slint::LogicalSize({width, 560.0f}));
      const auto install = find_one(app, language ? "Install context menu" : "安装右键菜单", Role::Button);
      const auto remove = find_one(app, language ? "Remove context menu" : "移除右键菜单", Role::Button);
      const auto save = find_one(app, language ? "Save parameters" : "保存参数", Role::Button);
      const auto preset = find_one(app, language ? "Parameter preset" : "参数预设", Role::Combobox);
      const auto save_preset = find_one(app, language ? "Save preset" : "保存预设", Role::Button);
      const auto delete_preset = find_one(app, language ? "Delete preset" : "删除预设", Role::Button);
      const auto heading = find_one(app, language ? "Common parameters" : "常用参数", Role::Text);
      if (!install || !remove || save || !preset || !save_preset || !delete_preset || !heading)
        return fail("context menu toolbar control is missing");
      const std::array buttons{*install, *remove};
      for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (width == 747.0f) narrow_widths[i] = buttons[i].size().width;
        else if (std::fabs(buttons[i].size().width - narrow_widths[i]) > 0.5f)
          return fail("context menu action button stretched with the window");
        if (buttons[i].size().width < 60.0f || buttons[i].size().width > 190.0f)
          return fail("context menu action button is not text-sized");
        if (i && (std::fabs(buttons[i].absolute_position().y - buttons[0].absolute_position().y) > 0.5f ||
                  buttons[i].absolute_position().x < buttons[i - 1].absolute_position().x + buttons[i - 1].size().width))
          return fail("context menu action buttons overlap or wrap");
      }
      const float action_right = remove->absolute_position().x + remove->size().width;
      const float preset_left = preset->absolute_position().x;
      const float preset_y = preset->absolute_position().y;
      const float action_y = install->absolute_position().y;
      if (width == 747.0f ? preset_y <= action_y + 40.0f :
          (std::fabs(preset_y - action_y) > 2.5f || preset_left <= action_right))
        return fail("context menu toolbar did not use the expected one/two-row layout");
      if (save_preset->absolute_position().x < preset_left + preset->size().width ||
          delete_preset->absolute_position().x < save_preset->absolute_position().x + save_preset->size().width ||
          std::fabs(delete_preset->absolute_position().y - preset_y) > 0.5f ||
          delete_preset->absolute_position().x + delete_preset->size().width > width - 10.0f ||
          heading->absolute_position().y < preset_y + preset->size().height)
        return fail("context menu preset controls overlap or precede common parameters");
      if (width != 747.0f) {
        const float menu_heading_y = heading->absolute_position().y;
        app->set_parameter_preset_index(0);
        const auto builtin_heading = find_one(app, language ? "Common parameters" : "常用参数", Role::Text);
        if (!builtin_heading ||
            std::fabs(builtin_heading->absolute_position().y - menu_heading_y) > 1.0f)
          return fail("built-in and menu presets have different top spacing");
        app->set_parameter_preset_index(1);
      }
    }
    app->set_parameter_preset_index(2);
    if (!find_one(app, language ? "Install context menu" : "安装右键菜单", Role::Button) ||
        !find_one(app, language ? "Remove context menu" : "移除右键菜单", Role::Button))
      return fail("user preset did not show context menu actions");
    app->set_shell_menu_injection_supported(false);
    if (find_one(app, language ? "Install context menu" : "安装右键菜单", Role::Button))
      return fail("Linux user preset showed unsupported injection action");
    app->set_shell_menu_injection_supported(true);
    app->set_parameter_preset_index(1);
  }
  slint::select_bundled_translation("");
  app->set_language_index(0);
  return 0;
}

std::shared_ptr<slint::VectorModel<ComboOption>> font_options() {
  std::vector<ComboOption> options;
  options.reserve(15);
  for (int index = 0; index < 15; ++index) {
    options.push_back(ComboOption{
        .text = slint::SharedString{awj::compat::format(
            "Smoke Font {:02} With A Deliberately Long Family Name", index)},
        .enabled = true});
  }
  return std::make_shared<slint::VectorModel<ComboOption>>(std::move(options));
}

std::shared_ptr<slint::VectorModel<TaskRow>> task_rows() {
  std::vector<TaskRow> rows;
  rows.push_back(TaskRow{
      .order = "1",
      .filename =
          "failed-image-with-a-very-long-name-that-must-stay-contained.webp",
      .suffix = "webp",
      .folder = "C:\\smoke\\input\\a-very-long-folder-name",
      .size = "4.2 MiB",
      .output_size = "-",
      .status = "失败",
      .output = "failed.avif",
      .log = "完整错误：测试 worker 返回了可滚动的详细错误文本。",
      .warning = true,
      .locked = true,
      .state = 3,
      .input_path = "C:\\smoke\\input\\failed-image.webp",
      .output_path = "C:\\smoke\\output\\failed-image.avif",
      .encoder = "aom",
      .threads = "1",
      .stage_timings =
          "decode 0.010s · resize 0.125s (workers 4) · prepare 0.002s · encode 1.250s · write 0.004s"});
  rows.push_back(TaskRow{.order = "2",
                         .filename = "completed.png",
                         .suffix = "png",
                         .folder = "C:\\smoke\\input",
                         .size = "1.0 MiB",
                         .output_size = "256.0 KiB",
                         .status = "完成",
                         .output = "completed.avif",
                         .log = {},
                         .warning = false,
                         .locked = true,
                         .state = 2,
                         .input_path = "C:\\smoke\\input\\completed.png",
                         .output_path = "C:\\smoke\\output\\completed.avif",
                         .encoder = "aom",
                         .threads = "1",
                         .stage_timings =
                             "decode 0.008s · resize 0.000s (workers 0) · prepare 0.001s · encode 0.900s · write 0.003s"});
  return std::make_shared<slint::VectorModel<TaskRow>>(std::move(rows));
}

int verify_queue_stage_detail(const slint::ComponentHandle<AwjStudio>& app,
                              float window_width, bool english) {
  using Role = slint::language::AccessibleRole;
  for (const int index : {0, 1}) {
    app->set_selected_queue_index(index);
    slint::private_api::testing::mock_elapsed_time(250);
    const auto row = app->get_task_rows()->row_data(static_cast<std::size_t>(index));
    if (!row) return fail("queue timing fixture is missing");
    const auto stage_label = std::string{english ? "Stages: " : "阶段："} +
                             row->stage_timings.data();
    const auto timing = find_one(app, stage_label, Role::Text);
    const auto encoder = find_one(app, english ? "Encoder: aom  ·  Threads: 1"
                                              : "编码器：aom  ·  线程：1", Role::Text);
    if (!timing || !encoder)
      return fail(awj::compat::format("Missing queue timing text: width={} english={} row={} stages={} encoder={}",
          window_width, english, index, timing.has_value(), encoder.has_value()));
    const auto position = timing->absolute_position();
    const auto size = timing->size();
    if (position.x < 0 || size.width <= 0 || size.height <= 0 ||
        position.x + size.width > window_width + 1.0f)
      return fail("five-stage queue timing text escaped its wrapping layout");
  }
  app->set_selected_queue_index(0);
  return 0;
}

int verify_shell_stage_detail(float scale, bool dark, bool english) {
  auto app = awj_shell_timing_test::ShellConvertWindow::create();
  if (!slint::select_bundled_translation(english ? "en" : ""))
    return fail("右键阶段计时布局测试无法切换语言");
  app->set_dark_mode(dark);
  app->window().window_handle().set_const_scale_factor(scale);
  const std::array<std::string_view, 3> values{
      "decode 1234.567s · resize 9876.543s (workers 8) · prepare 2345.678s · encode 8765.432s · write 123.456s",
      "decode 0.010s · resize 0.000s (workers 0) · prepare 0.002s · encode 1.250s · write 0.004s",
      "decode 0.010s · resize - · prepare 0.002s · encode 1.250s · write 0.004s"};
  app->show();
  for (const auto text : values) {
    auto rows = std::make_shared<slint::VectorModel<awj_shell_timing_test::TaskRow>>(
        std::vector<awj_shell_timing_test::TaskRow>{{.order = "1", .filename = "timing.png",
          .folder = "C:/timing", .size = "1 MiB", .status = "成功", .output = "timing.jpg",
          .encoder = "jpegli", .threads = "1", .stage_timings = slint::SharedString{text}}});
    app->set_task_rows(rows);
    for (const float width : {680.0f, 840.0f, 1171.0f}) {
      app->window().set_size(slint::LogicalSize({width, 560.0f}));
      slint::private_api::testing::mock_elapsed_time(250);
      const auto stage = find_one(app, std::string{english ? "Stages: " : "阶段："} + std::string{text},
                                  slint::language::AccessibleRole::Text);
      const auto encoder = find_one(app, english ? "Encoder: jpegli  ·  Threads: 1" : "编码器：jpegli  ·  线程：1",
                                    slint::language::AccessibleRole::Text);
      if (!stage || !encoder) return fail("右键窗口未展示独立编码器信息与五阶段耗时");
      for (const auto label : {"timing.png", "C:/timing", "成功", "timing.jpg"}) {
        const auto original = find_one(app, label, slint::language::AccessibleRole::Text);
        if (!original || original->size().height <= 0 ||
            original->absolute_position().y + original->size().height >
                encoder->absolute_position().y + 0.5f)
          return fail("右键窗口原文件信息与新增编码器行重叠");
      }
      const auto position = stage->absolute_position();
      const auto size = stage->size();
      if (size.width <= 0 || size.height <= 0 || position.x < 0 ||
          position.x + size.width > width + 1.0f || position.y + size.height > 560.5f ||
          position.y < encoder->absolute_position().y + encoder->size().height - 0.5f)
        return fail("右键阶段文本换行越界或与编码器信息重叠");
    }
  }
  app->hide();
  return 0;
}

int verify_changelog_models() {
  using awj::ui::changelog_block_rows;
  const auto matches_markdown = [](const ChangelogBlockRow& row, std::string_view expected) {
    const auto parsed = slint::StyledText::from_markdown(expected);
    return parsed && row.text == *parsed;
  };
  const auto inline_code = changelog_block_rows("```literal```");
  if (inline_code->row_count() != 1 || inline_code->row_data(0)->kind != 0 ||
      !matches_markdown(*inline_code->row_data(0), "```literal```"))
    return fail("行内反引号被错误识别为围栏");
  const auto headings = changelog_block_rows(
      "# **粗体** [Docs][ref]\n\n## Two\n### Three\n#### Four\n##### Five\n###### Six\n\n"
      "[ref]: https://example.com/\n");
  if (headings->row_count() != 6 ||
      !matches_markdown(*headings->row_data(0), "[ref]: https://example.com/\n\n**粗体** [Docs][ref]"))
    return fail("标题行内样式或跨标题引用式链接没有进入真实 StyledText 模型");
  for (std::size_t i = 0; i < 6; ++i) {
    if (headings->row_data(i)->kind != static_cast<int>(i + 1))
      return fail("标题层级丢失");
  }
  constexpr std::string_view references = "[Docs][ref]\n\n[ref]: https://example.com/";
  const auto same_block = changelog_block_rows(references);
  if (same_block->row_count() != 1 || !matches_markdown(*same_block->row_data(0), references))
    return fail("空行断开了引用式链接与定义");
  const auto first_definition = changelog_block_rows(
      "[ref]: https://first.example/\n\n# [Docs][ref]\n\n[ref]: https://second.example/\n");
  if (first_definition->row_count() != 1 || !matches_markdown(*first_definition->row_data(0),
          "[ref]: https://first.example/\n\n[Docs][ref]"))
    return fail("跨标题重复引用定义没有遵守首次定义优先");
  const auto adjacent_definition = changelog_block_rows(
      "# [Docs][ref]\n\n[ref]:\n  <https://example.com/>\nAdjacent prose\n");
  if (adjacent_definition->row_count() != 2 ||
      !matches_markdown(*adjacent_definition->row_data(0),
                        "[Docs](https://example.com/)"))
    return fail("多行引用定义与邻接正文不能同时保留");
  const auto fenced = changelog_block_rows("```md\n# literal <u>x</u>\n[ref]: https://fake.example/\n```\n\n# [Docs][ref]");
  if (fenced->row_count() != 2 || fenced->row_data(0)->kind != 7 ||
      std::string_view{fenced->row_data(0)->font_family}.empty() ||
      !(fenced->row_data(0)->text == slint::StyledText::from_plain_text(
          "# literal <u>x</u>\n[ref]: https://fake.example/")) ||
      !matches_markdown(*fenced->row_data(1), "[Docs][ref]"))
    return fail("代码块不再是纯文本，或伪引用定义泄漏到标题");
  const auto comparison = changelog_block_rows(
      "- **Compare** a < b and `a < b`\n\n<u>literal</u>\n\n![image](https://example.com/a)");
  if (comparison->row_count() != 1 || !matches_markdown(*comparison->row_data(0),
          "- **Compare** a \\< b and `a < b`\n\n\\<u>literal\\</u>\n\n\\!\\[image](https://example.com/a)"))
    return fail("安全转义破坏了列表、比较符或行内代码");
  const auto reference_image = changelog_block_rows(
      "- **List**\n\n![image][ref]\n\n[ref]: https://example.com/image\n");
  if (reference_image->row_count() != 1 || !matches_markdown(*reference_image->row_data(0),
          "- **List**\n\n\\!\\[image\\]\\[ref\\]\n\n[ref]: https://example.com/image\n"))
    return fail("引用式图片被加载或退化成隐藏原文的链接");
  for (const auto literal : {"1. item\n---", "> quote\n---", "`open\n\n<u>x</u>\n\n`",
      "[x](https://example.com/ \"`title\") <font color=\"#00000000\">HIDDEN</font> `",
      "[x](https://example.com/ \"a) `title\") <u>visible</u> `"}) {
    const auto fallback = changelog_block_rows(literal);
    if (fallback->row_count() != 1 || fallback->row_data(0)->kind != 0 ||
        !(fallback->row_data(0)->text == slint::StyledText::from_plain_text(literal)))
      return fail("不支持的块上下文回退时丢失原文");
  }

  for (const unsigned count : {0u, 1u, 10u, 11u}) {
    awj::update::Manifest manifest;
    for (unsigned i = 0; i < count; ++i) {
      manifest.entries.push_back({.version = {99, 0, i}, .changelog = {.zh_cn = "完整历史"}});
    }
    const auto rows = awj::ui::changelog_history_rows(manifest, {});
    if (rows.size() != std::min<unsigned>(count, 10) || manifest.entries.size() != count ||
        (!rows.empty() && std::string_view{rows.front().version} !=
                            awj::update::to_string(awj::update::Version{99, 0, count - 1})))
      return fail("真实历史模型的 0/1/10/11 展示边界或语义版本排序错误");
  }
  awj::update::Manifest manifest;
  const std::string complete = std::string(20000, 'x') + "完整末行";
  manifest.entries = {
      {.version = {99, 0, 9}, .channel = awj::update::Channel::prerelease,
       .published_at = "2026-11-11", .changelog = {.zh_cn = complete}},
      {.version = {99, 0, 10}, .changelog = {.en = "English only"}}};
  const auto rows = awj::ui::changelog_history_rows(manifest,
      {{.version = "99.0.9", .changelog_zh_cn = "embedded"},
       {.version = "99.0.9", .changelog_zh_cn = "duplicate"},
       {.version = "legacy", .changelog_zh_cn = "旧历史"}});
  if (rows.size() != 3 || std::string_view{rows[0].version} != "99.0.10" ||
      std::string_view{rows[1].version} != "99.0.9" ||
      std::string_view{rows[1].channel} != "prerelease" ||
      std::string_view{rows[1].published_at} != "2026-11-11" ||
      std::string_view{rows[1].changelog_zh_cn} != complete ||
      std::string_view{rows[1].changelog_en} != complete ||
      std::string_view{rows[0].changelog_zh_cn} != "English only" ||
      std::string_view{rows[0].changelog_en} != "English only" ||
      rows[1].blocks_zh_cn->row_count() != 1 ||
      std::string_view{rows[1].blocks_zh_cn->row_data(0)->plain_text} != complete ||
      manifest.entries[0].changelog.zh_cn != complete)
    return fail("历史去重、验签覆盖、双向语言回退或完整正文保留失败");
  return 0;
}

int verify_changelog_layout(float scale, int theme, bool english) {
  auto app = AwjStudio::create();
  if (!slint::select_bundled_translation(english ? "en" : ""))
    return fail("日志测试无法切换界面语言");
  app->set_language_index(english ? 1 : 0);
  app->set_theme_index(theme);
  app->set_selected_page(4);
  app->set_show_update_changelog(true);
  app->window().window_handle().set_const_scale_factor(scale);
  const std::string source = "# **更新标题**\n\n[Docs][ref]\n\n"
      "- **粗体 / Bold** a < b and `x < y`\n\n" + std::string(300, 'W') +
      "\n\n```txt\n" + std::string(400, 'M') +
      "\nWWW iii 中文等宽代码\n```\n\n[ref]: https://example.com/docs\n";
  const auto english_source = std::string{"# **Release heading**"} + source.substr(source.find('\n'));
  awj::update::Manifest manifest;
  for (unsigned i = 0; i < 11; ++i) {
    manifest.entries.push_back({.version = {99, 0, i},
                                .changelog = {.zh_cn = source, .en = english_source}});
  }
  auto rows = awj::ui::changelog_history_rows(manifest, {});
  if (rows.size() != 10) return fail("日志布局输入没有限制为最近十个版本卡片");
  app->set_update_history(std::make_shared<slint::VectorModel<UpdateHistoryRow>>(std::move(rows)));
  int clicks = 0;
  std::string clicked_url;
  app->on_changelog_link_clicked([&](slint::SharedString url) {
    ++clicks;
    clicked_url = std::string{std::string_view{url}};
  });
  app->show();
  for (const float width : {820.0f, 1171.0f}) {
    app->window().set_size(slint::LogicalSize({width, 720.0f}));
    const auto scrolls = slint::testing::ElementHandle::find_by_element_id(app, "AwjStudio::changelog-scroll");
    if (scrolls.size() != 1) return fail("日志缺少独立滚动区域");
    const auto scroll_position = scrolls[0].absolute_position();
    const auto scroll_size = scrolls[0].size();
    const slint::LogicalPosition point{{scroll_position.x + scroll_size.width / 2,
                                        scroll_position.y + scroll_size.height / 2}};
    app->window().dispatch_pointer_scroll_event(point, 0, 100000);
    slint::private_api::testing::mock_elapsed_time(300);
    const auto text = slint::testing::ElementHandle::find_by_element_id(app, "AwjStudio::changelog-block-text");
    const auto code = slint::testing::ElementHandle::find_by_element_id(app, "AwjStudio::changelog-code-text");
    if (text.empty() || code.empty()) return fail("日志没有使用真实 StyledText 与独立等宽代码文本");
    for (const auto& elements : {text, code}) for (const auto& element : elements) {
      const auto position = element.absolute_position();
      const auto size = element.size();
      if (!std::isfinite(size.width) || !std::isfinite(size.height) || size.width <= 0 || size.height <= 0 ||
          position.x < scroll_position.x || position.x + size.width > scroll_position.x + scroll_size.width + 1)
        return fail("日志长行换行、代码块尺寸或水平边界无效");
    }
    if (code[0].size().height < 3 * 13.0f)
      return fail("代码长行没有换行，或高度被截断");
    std::optional<slint::testing::ElementHandle> link;
    bool correct_language = false;
    for (const auto& element : text) {
      const auto label = element.accessible_label();
      if (!label) continue;
      if (std::string_view{*label} == (english ? "**Release heading**" : "**更新标题**"))
        correct_language = true;
      if (!link && std::string_view{*label}.starts_with("[Docs][ref]")) link = element;
    }
    if (!correct_language) return fail("日志没有选择当前语言的真实 Markdown 模型");
    if (!link) return fail("引用式链接正文没有出现在日志展示中");
    const auto position = link->absolute_position();
    if (width == 820.0f && clicks != 0) return fail("日志链接在用户点击前被主动打开");
    const int before = clicks;
    const slint::LogicalPosition link_point{{position.x + 5, position.y + 6}};
    app->window().dispatch_pointer_press_event(link_point, slint::PointerEventButton::Left);
    app->window().dispatch_pointer_release_event(link_point, slint::PointerEventButton::Left);
    if (clicks != before + 1 || clicked_url != "https://example.com/docs")
      return fail("主动点击日志链接没有触发独立回调");
    const auto top_before_scroll = text[0].absolute_position().y;
    app->window().dispatch_pointer_scroll_event(point, 0, -300);
    slint::private_api::testing::mock_elapsed_time(300);
    if (!text[0].is_valid() || text[0].absolute_position().y >= top_before_scroll - 10)
      return fail("日志滚动没有移动完整历史内容");
  }
  app->hide();
  std::printf("changelog scale=%.2f theme=%d language=%s widths=2 result=passed\n",
              double(scale), theme, english ? "en" : "zh");
  return 0;
}

std::shared_ptr<slint::VectorModel<UpdateHistoryRow>> update_history_rows() {
  std::vector<UpdateHistoryRow> rows;
  rows.push_back(UpdateHistoryRow{
      .version = "1.0.2",
      .channel = "prerelease",
      .published_at = "2026-08-10T00:00:00Z",
      .release_url = "https://github.com/Dominic485649/AWJimage/releases/tag/1.0.2",
      .changelog_zh_cn = "更新测试版",
      .changelog_en = "Update test build"});
  rows.push_back(UpdateHistoryRow{
      .version = "1.0.1",
      .channel = "stable",
      .published_at = "2026-08-09T00:00:00Z",
      .release_url = "https://github.com/Dominic485649/AWJimage/releases/tag/1.0.1",
      .changelog_zh_cn = "稳定版测试记录",
      .changelog_en = "Stable test release"});
  return std::make_shared<slint::VectorModel<UpdateHistoryRow>>(std::move(rows));
}

template<class T>
void settle_combo_popup(const slint::ComponentHandle<T>& app) {
  const auto popups = slint::testing::ElementHandle::find_by_element_id(app, "SoftComboBox::popup-container");
  for (const auto& popup : popups) (void)popup.size();
  // running 的 change handler 先注册 Timer，再触发开场动画并求值几何。
  slint::private_api::testing::mock_elapsed_time(1);
  slint::private_api::testing::mock_elapsed_time(60);
  for (const auto& popup : popups) (void)popup.size();
  slint::private_api::testing::mock_elapsed_time(300);
}

int verify_chroma_popup(const slint::ComponentHandle<AwjStudio>& app,
                        int format, bool menu, bool english) {
  using Role = slint::language::AccessibleRole;
  const auto set_chroma = [&](int index) {
    if (menu) app->set_menu_chroma_index(index); else app->set_chroma_index(index);
  };
  const auto chroma_index = [&] {
    return menu ? app->get_menu_chroma_index() : app->get_chroma_index();
  };
  const auto set_representation = [&](int index) {
    if (menu) app->set_menu_color_representation_index(index);
    else app->set_color_representation_index(index);
  };
  slint::cbindgen_private::slint_testing_use_native_popup(&app->window().window_handle(), false);
  for (const int representation : {0, 1, 2}) {
    if (format == 3 && representation != 0) continue;
    set_representation(0);
    set_chroma(4); // Valid AVIF 400, or a restored obsolete JPG 400 UI selection.
    set_representation(representation);
    slint::private_api::testing::mock_elapsed_time(1);
    const int rows = format == 3 ? 4 : representation == 2 ? 2 : 5;
    if (representation == 2 && chroma_index() != 0)
      return fail("forcing AVIF Identity did not normalize an unsupported chroma selection to auto");
    const auto combo = find_one(app, english ? "Chroma subsampling" : "色度采样", Role::Combobox);
    if (!combo) return fail("chroma combobox is missing from a supported format");
    combo->invoke_accessible_default_action();
    settle_combo_popup(app);
    if (slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) != 1)
      return fail("chroma popup did not expand");
    const bool has_400 = slint::testing::ElementHandle::find_by_accessible_label(app, "400").size() > 0;
    if (has_400 != (rows == 5) ||
        (rows == 2 && (slint::testing::ElementHandle::find_by_accessible_label(app, "422").size() > 0 ||
                       slint::testing::ElementHandle::find_by_accessible_label(app, "420").size() > 0)))
      return fail("unsupported chroma was still present in expanded popup items");
    int visible_popups = 0;
    for (const auto& popup : slint::testing::ElementHandle::find_by_element_id(app, "SoftComboBox::popup-container")) {
      if (popup.size().height < 1 || popup.size().width < 1) continue;
      ++visible_popups;
      if (std::fabs(popup.size().height - (rows * 36.0f + 8.0f)) > 1.0f)
        return fail("filtered chroma model retained an unsupported or blank popup row");
    }
    if (visible_popups != 1) return fail(awj::compat::format(
        "chroma popup row geometry is unavailable: format={} menu={} english={} representation={} rows={} visible={} matches={}",
        format, menu, english, representation, rows, visible_popups,
        slint::testing::ElementHandle::find_by_element_id(app, "SoftComboBox::popup-container").size()));
    send_key(app, slint::platform::key_codes::End);
    send_key(app, slint::platform::key_codes::Return);
    if (chroma_index() != rows - 1)
      return fail("filtered chroma dropdown changed persisted auto/444/422/420/400 values");
    combo->invoke_accessible_default_action();
    send_key(app, slint::platform::key_codes::Home);
    send_key(app, slint::platform::key_codes::Return);
    if (chroma_index() != 0) return fail("chroma Home selection did not retain stored auto=0");
  }
  set_representation(0);
  set_chroma(0);
  return 0;
}

int verify_size_matrix(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  for (const bool english : {false, true}) {
    if (!slint::select_bundled_translation(english ? "en" : "")) return fail("尺寸参数翻译缺失。");
    app->set_language_index(english ? 1 : 0);
    for (const int page : {0, 1}) {
      app->set_selected_page(0); app->set_parameter_preset_index(page);
      app->set_format_index(1); app->set_menu_format_index(1);
      for (const float width : {1000.0f, 1800.0f}) {
        app->window().set_size(slint::LogicalSize({width, 2000.0f}));
        for (int mode = 0; mode < 5; ++mode) {
          if (page) { app->set_menu_scale_percent_text("200.5"); app->set_menu_size_limit_index(mode); }
          else { app->set_scale_percent_text("200.5"); app->set_size_limit_index(mode); }
          slint::private_api::testing::mock_elapsed_time(1);
          const std::array zh{"宽度", "高度", "长边", "短边", "缩放比例"};
          const std::array en{"Width", "Height", "Long edge", "Short edge", "Scale percent"};
          for (std::size_t i = 0; i < zh.size(); ++i) {
            const auto field = find_one(app, english ? en[i] : zh[i], Role::TextInput);
            if (field.has_value() != (mode >= 2)) return fail("新尺寸模式字段显隐错误。");
            if (field && (field->size().width <= 0 || field->absolute_position().x < 0 ||
                field->absolute_position().x + field->size().width > width + 1)) return fail("尺寸参数在宽窄布局中被裁切。");
          }
          if (mode == 4 && (page ? app->get_menu_scale_percent_text() : app->get_scale_percent_text()) != "200.5")
            return fail("固定模式丢弃了单独填写的比例。");
        }
      }
    }
  }
  app->window().set_size(slint::LogicalSize({1220.0f, 2000.0f}));
  app->set_size_limit_index(0); app->set_menu_size_limit_index(0);
  app->set_scale_percent_text(""); app->set_menu_scale_percent_text("");
  return 0;
}

int verify_parameter_matrix(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  app->window().set_size(slint::LogicalSize({1220.0f, 2000.0f}));
  for (const int language : {0, 1}) {
    if (!slint::select_bundled_translation(language ? "en" : "")) return fail("missing matrix translation");
    app->set_language_index(language);
    for (const int theme : {1, 2}) {
      app->set_theme_index(theme);
      for (const int page : {0, 1}) {
        app->set_selected_page(0);
        app->set_parameter_preset_index(page);
        for (int format = 0; format < 5; ++format) {
          if (page == 0) app->set_format_index(format);
          else app->set_menu_format_index(format);
          const auto check = [&](std::string_view zh, std::string_view en, Role role, bool expected) {
            const auto control = find_one(app, language ? en : zh, role);
            if (control.has_value() != expected) {
              return fail(awj::compat::format("parameter matrix: language={} theme={} page={} format={} control={} expected={}",
                                      language, theme, page, format, en, expected));
            }
            if (control && (control->size().width <= 0 || control->size().height <= 0 ||
                            control->absolute_position().x + control->size().width > 1221 ||
                            control->absolute_position().y + control->size().height > 2001))
              return fail(awj::compat::format("parameter control is clipped: {}", en));
            return 0;
          };
          if (check("质量", "Quality", Role::TextInput, true) ||
              check("1–100，越大质量越高。100 为无损", "1–100, higher is better. 100 is lossless",
                    Role::Text, format != 2 && format != 3) ||
              check("1–100，越大质量越高。RGB(A) 在 100 时无损", "1–100, higher is better. RGB(A) is lossless at 100",
                    Role::Text, format == 2) ||
              check("1–100，越大质量越高。JPG 始终有损", "1–100, higher is better. JPG is always lossy",
                    Role::Text, format == 3) ||
              check("AVIF 编码器", "AVIF encoder", Role::Combobox, false) ||
              check("动画 tune", "Animation tune", Role::Combobox, false) ||
              check("关键帧间隔", "Keyframe interval", Role::Text, false) ||
              check("视觉质量", "Visual quality", Role::TextInput, format != 4) ||
              check("速度", "Speed", Role::TextInput, format < 3) ||
              check("线程", "Threads", Role::TextInput, true) ||
              check("内存限制", "Memory limit", Role::TextInput, true) ||
              check("右键菜单选项", "Context menu options", Role::Text, page == 1) ||
              check("位深", "Bit depth", Role::Combobox, format == 0 || format == 2 || format == 4) ||
              check("色度采样", "Chroma subsampling", Role::Combobox, format == 0 || format == 3) ||
              check("JPG 渐进级别", "JPG progressive level", Role::Combobox, format == 3) ||
              check("颜色表示", "Color representation", Role::Combobox, format == 0 || format == 2 || format == 3) ||
              check("HDR增益图", "HDR Gainmap", Role::Combobox, format == 0 || format == 2 || format == 3)) return 1;
          if (format == 2) {
            const auto lossless = find_one(app, language ? "Reversible transcoding" : "可逆转封装", Role::Text);
            const auto depth = find_one(app, language ? "Source-based 10 / 12 / 16-bit" : "按源 10 / 12 / 16-bit", Role::Text);
            if (!lossless || !depth || std::fabs(lossless->absolute_position().x - depth->absolute_position().x) > 1.0f)
              return fail("JXL lossless JPG and bit depth hints must share the same left edge.");
          }
          if ((format == 0 || format == 3) && verify_chroma_popup(app, format, page == 1, language == 1)) return 1;
          if (theme == 1 && format == 0) {
            for (const float width : {1220.0f, 1800.0f}) {
              app->window().set_size(slint::LogicalSize({width, 2000.0f}));
              const auto common = find_one(app, language ? "Common parameters" : "常用参数", Role::Text);
              const auto format_label = find_one(app, language ? "Edit format" : "编辑格式", Role::Text);
              const auto format_control = find_one(app, language ? "Edit format" : "编辑格式", Role::Combobox);
              const auto resource = find_one(app, language ? "Resource limits" : "资源限制", Role::Text);
              const auto thread_label = find_one(app, language ? "Threads" : "线程", Role::Text);
              const auto thread_control = find_one(app, language ? "Threads" : "线程", Role::TextInput);
              const auto advanced = find_one(app, language ? "Advanced format options" : "格式高级选项", Role::Text);
              const auto depth_label = find_one(app, language ? "Bit depth" : "位深", Role::Text);
              const auto depth_control = find_one(app, language ? "Bit depth" : "位深", Role::Combobox);
              if (!common || !format_label || !format_control || !resource || !thread_label ||
                  !thread_control || !advanced || !depth_label || !depth_control)
                return fail("section alignment controls missing");
              const auto center_y = [](const auto& element) {
                return element->absolute_position().y + element->size().height / 2.0f;
              };
              if (std::fabs(center_y(format_label) - center_y(format_control)) > 1.0f ||
                  std::fabs(center_y(thread_label) - center_y(thread_control)) > 1.0f ||
                  std::fabs(center_y(depth_label) - center_y(depth_control)) > 1.0f ||
                  std::fabs(common->size().height - 30.0f) > 1.0f ||
                  std::fabs(resource->size().height - 30.0f) > 1.0f ||
                  std::fabs(advanced->size().height - 30.0f) > 1.0f ||
                  format_control->absolute_position().y < common->absolute_position().y + common->size().height + 9.0f ||
                  thread_control->absolute_position().y < resource->absolute_position().y + resource->size().height + 9.0f ||
                  depth_control->absolute_position().y < advanced->absolute_position().y + advanced->size().height + 9.0f)
                return fail("section first rows are not centered or spaced consistently");
            }
            app->window().set_size(slint::LogicalSize({1220.0f, 2000.0f}));
          }
          if (format == 3) {
            for (const int progressive : {0, 1, 2}) {
              if (page == 0) app->set_jpegli_progressive_index(progressive);
              else app->set_menu_jpegli_progressive_index(progressive);
              slint::private_api::testing::mock_elapsed_time(1);
              if (check("优化哈夫曼表", "Optimize Huffman tables", Role::Checkbox, progressive == 0)) return 1;
              if (progressive > 0 && !(page == 0 ? app->get_jpegli_optimize_huffman() : app->get_menu_jpegli_optimize_huffman()))
                return fail("progressive JPG did not force Huffman optimization");
            }
          }
        }
      }
    }
  }
  if (const int result = verify_size_matrix(app)) return result;
  slint::select_bundled_translation("");
  app->set_language_index(0);
  app->set_format_index(0);
  app->set_menu_format_index(0);
  app->set_parameter_preset_index(0);
  return 0;
}

int verify_font_hover_stability() {
  auto app = awj_font_hover_test::FontComboHover::create();
  std::vector<awj_font_hover_test::ComboOption> options;
  for (int i = 0; i < 25; ++i)
    options.push_back({.text = slint::SharedString{awj::compat::format("Long Font {:02}", i)}, .enabled = true});
  app->set_options(std::make_shared<slint::VectorModel<awj_font_hover_test::ComboOption>>(std::move(options)));
  app->set_selected_index(8);
  app->show();
  slint::cbindgen_private::slint_testing_use_native_popup(&app->window().window_handle(), false);
  const auto combo = slint::testing::ElementHandle::find_by_element_id(app, "FontComboHover::combo");
  if (combo.size() != 1) return fail("font hover fixture combobox is missing");
  const auto verify_entrance = [&]() -> int {
    slint::private_api::testing::mock_elapsed_time(1);
    slint::private_api::testing::mock_elapsed_time(1);
    const auto popup = slint::testing::ElementHandle::find_by_element_id(app, "SoftComboBox::popup-container");
    if (popup.size() != 1 || popup[0].size().height >= 10.0f)
      return fail("font popup skipped its initial collapsed frame");
    slint::private_api::testing::mock_elapsed_time(65);
    const float middle = popup[0].size().height;
    if (middle <= 1.0f || middle >= 367.5f || app->get_scrollbar_visible())
      return fail("font popup did not open through a partial frame with a hidden scrollbar");
    slint::private_api::testing::mock_elapsed_time(240);
    if (std::fabs(popup[0].size().height - 368.0f) > 0.5f)
      return fail("font popup did not complete its opening animation");
    return 0;
  };
  combo[0].invoke_accessible_default_action();
  if (!app->get_popup_open() || app->get_scrollbar_visible())
    return fail("long font popup did not open with its scrollbar hidden");
  if (const int result = verify_entrance()) return result;
  if (app->get_scrollbar_visible()) return fail("opening the font popup showed its scrollbar");
  const float initial_scroll = app->get_scroll_y();
  if (initial_scroll >= -1.0f) return fail("long font list did not initially scroll to selected item");
  // Enter the list, traverse rows, then return to the selected font repeatedly.
  // Hover must never change the viewport or the selected value.
  const auto position = combo[0].absolute_position();
  std::array<bool, 25> hovered{};
  for (int repeat = 0; repeat < 10; ++repeat) {
    for (int row : {0, 3, 7, 2, 5, 1, 8, 3}) {
      const float x = position.x + 60.0f;
      const float y = position.y + 40.0f + 8.0f + 4.0f + row * 36.0f + 18.0f;
      app->window().dispatch_pointer_move_event(slint::LogicalPosition({x, y}));
      slint::private_api::testing::mock_elapsed_time(20);
      if (const int index = app->get_hovered_index(); index >= 0 && index < 25) hovered[index] = true;
      if (!app->get_popup_open() || app->get_selected_index() != 8 ||
          std::fabs(app->get_scroll_y() - initial_scroll) > 0.5f)
        return fail("font popup scrolled, closed, or selected during mouse hover");
    }
  }
  if (!hovered[8] || std::count(hovered.begin(), hovered.end(), true) < 4)
    return fail("font hover test did not traverse the selected font and multiple rows");
  const float popup_x = position.x + 60.0f;
  const float popup_y = position.y + 40.0f + 8.0f + 4.0f + 18.0f;
  const auto move_to_row = [&](int row) {
    app->window().dispatch_pointer_move_event(slint::LogicalPosition({popup_x, popup_y + row * 36.0f}));
    slint::private_api::testing::mock_elapsed_time(1);
  };
  move_to_row(1);
  const auto highlight = slint::testing::ElementHandle::find_by_element_id(app, "SoftComboBox::combo-option-highlight");
  if (highlight.size() != 1) return fail("font popup does not have a single moving highlight");
  (void)highlight[0].absolute_position();
  slint::private_api::testing::mock_elapsed_time(220);
  const float first_y = highlight[0].absolute_position().y;
  move_to_row(2);
  (void)highlight[0].absolute_position();
  slint::private_api::testing::mock_elapsed_time(45);
  const float middle_y = highlight[0].absolute_position().y;
  slint::private_api::testing::mock_elapsed_time(220);
  const float last_y = highlight[0].absolute_position().y;
  if (middle_y <= first_y + 0.5f || middle_y >= last_y - 0.5f || std::fabs(last_y - first_y - 36.0f) > 0.5f)
    return fail("font popup highlight did not slide from one option to the next");

  app->window().dispatch_pointer_scroll_event(slint::LogicalPosition({popup_x, popup_y}), 0.0f, 36.0f);
  slint::private_api::testing::mock_elapsed_time(45);
  const float middle_scroll = app->get_scroll_y();
  slint::private_api::testing::mock_elapsed_time(300);
  if (middle_scroll <= initial_scroll || middle_scroll >= app->get_scroll_y() || !app->get_scrollbar_visible())
    return fail("font wheel scrolling did not interpolate or show its scrollbar");
  if (app->get_scroll_y() <= initial_scroll + 1.0f || app->get_selected_index() != 8)
    return fail(awj::compat::format("font popup mouse wheel did not scroll independently of selection: before={} after={} selected={}",
        initial_scroll, float(app->get_scroll_y()), app->get_selected_index()));
  slint::private_api::testing::mock_elapsed_time(2100);
  if (!app->get_scrollbar_visible()) return fail("font scrollbar hid before three seconds");
  const slint::LogicalPosition scrollbar{{position.x + combo[0].size().width - 5.0f, popup_y + 54.0f}};
  app->window().dispatch_pointer_move_event(scrollbar);
  slint::private_api::testing::mock_elapsed_time(800);
  if (!app->get_scrollbar_visible()) return fail("font scrollbar hid while the pointer was over it");
  app->window().dispatch_pointer_move_event(slint::LogicalPosition({popup_x, popup_y}));
  slint::private_api::testing::mock_elapsed_time(1);
  if (app->get_scrollbar_visible()) return fail("expired font scrollbar remained visible after the pointer left");
  const auto key = [&](std::u8string_view value) {
    const slint::SharedString text{value};
    app->window().dispatch_key_press_event(text);
    app->window().dispatch_key_release_event(text);
  };
  key(slint::platform::key_codes::Home);
  slint::private_api::testing::mock_elapsed_time(400);
  if (std::fabs(app->get_scroll_y()) > 0.5f || app->get_hovered_index() != 0)
    return fail("font Home did not scroll highlighted option into view");
  key(slint::platform::key_codes::End);
  slint::private_api::testing::mock_elapsed_time(400);
  if (app->get_hovered_index() != 24 || app->get_scroll_y() >= -500.0f)
    return fail("font End did not scroll to the last option");
  key(slint::platform::key_codes::Return);
  if (app->get_selected_index() != 24 || app->get_popup_open())
    return fail("font Enter did not commit keyboard selection");
  combo[0].invoke_accessible_default_action();
  settle_combo_popup(app);
  app->window().dispatch_pointer_move_event(slint::LogicalPosition({popup_x, popup_y}));
  app->window().dispatch_pointer_press_event(slint::LogicalPosition({popup_x, popup_y}), slint::PointerEventButton::Left);
  app->window().dispatch_pointer_release_event(slint::LogicalPosition({popup_x, popup_y}), slint::PointerEventButton::Left);
  if (app->get_selected_index() != 15 || app->get_popup_open())
    return fail("font popup click did not select the first visible row");
  for (const bool outside : {false, true}) {
    combo[0].invoke_accessible_default_action();
    if (const int result = verify_entrance()) return result;
    const auto popup = slint::testing::ElementHandle::find_by_element_id(app, "SoftComboBox::popup-container");
    if (popup.size() != 1) return fail("font popup did not reopen for dismissal");
    const float open_height = popup[0].size().height;
    if (outside) {
      const slint::LogicalPosition point{{400, 20}};
      app->window().dispatch_pointer_press_event(point, slint::PointerEventButton::Left);
      app->window().dispatch_pointer_release_event(point, slint::PointerEventButton::Left);
    } else {
      key(slint::platform::key_codes::Escape);
    }
    slint::private_api::testing::mock_elapsed_time(1);
    (void)popup[0].size();
    slint::private_api::testing::mock_elapsed_time(60);
    const float closing_height = popup[0].size().height;
    if (app->get_popup_open() || closing_height <= 0 || closing_height >= open_height - 1)
      return fail(outside ? "outside click did not animate the font popup closed" : "Escape did not animate the font popup closed");
    slint::private_api::testing::mock_elapsed_time(260);
    slint::private_api::testing::mock_elapsed_time(1);
    if (slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) != 0)
      return fail("font popup was retained after its exit animation");
  }
  combo[0].invoke_accessible_default_action();
  if (const int result = verify_entrance()) return result;
  key(slint::platform::key_codes::Escape);
  slint::private_api::testing::mock_elapsed_time(60);
  combo[0].invoke_accessible_default_action();
  if (const int result = verify_entrance()) return result;
  if (!app->get_popup_open() || slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) != 1)
    return fail("reopening during the font popup exit lost the active popup");
  return 0;
}

int verify_language_options(const slint::ComponentHandle<AwjStudio>& app) {
  app->set_selected_page(2);
  app->on_language_selection_requested([weak = slint::ComponentWeakHandle(app)](int preference) {
    if (auto window = weak.lock()) (*window)->set_language_preference(preference);
  });
  for (const bool english : {false, true}) {
    slint::select_bundled_translation(english ? "en" : "");
    app->set_language_index(english ? 1 : 0);
    const auto combo = find_one(app, english ? "Language" : "语言", slint::language::AccessibleRole::Combobox);
    if (!combo) return fail("Missing language selector.");
    const std::string_view labels[]{english ? "System default" : "系统默认", "中文", "English"};
    constexpr int preferences[]{2, 0, 1};
    for (const int row : {1, 2, 0}) {
      combo->invoke_accessible_default_action();
      send_key(app, slint::platform::key_codes::Home);
      for (int i = 0; i < row; ++i) send_key(app, slint::platform::key_codes::DownArrow);
      send_key(app, slint::platform::key_codes::Return);
      slint::private_api::testing::mock_elapsed_time(1);
      const auto label = combo->accessible_value();
      if (!label || std::string_view{*label} != labels[row] || app->get_language_preference() != preferences[row])
        return fail("Language list order or saved preference changed.");
    }
  }
  return 0;
}

int verify_manual_update(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  app->set_selected_page(2);
  int checks = 0;
  app->on_check_update_requested([&] { ++checks; });
  for (const int language : {0, 1}) {
    slint::select_bundled_translation(language ? "en" : "");
    app->set_language_index(language);
    for (const float width : {747.0f, 796.0f, 1171.0f, 1440.0f, 1834.0f}) {
      app->window().set_size(slint::LogicalSize({width, 2000.0f}));
      app->set_update_checking(false);
      const auto button = find_one(app, language ? "Check for updates" : "检查更新", Role::Button);
      if (!button || button->size().width < 95 || button->size().width > 145 ||
          button->absolute_position().x + button->size().width > width - 10)
        return fail("manual update button is missing, oversized, or clipped");
      {
        const auto checkbox = find_one(app, language ? "Show changelog only after updates" : "仅在更新后显示更新日志", Role::Checkbox);
        if (!checkbox || button->absolute_position().x < checkbox->absolute_position().x + checkbox->size().width ||
            std::fabs(button->absolute_position().y - checkbox->absolute_position().y) > 8.0f)
          return fail("manual update button is not directly right of the changelog checkbox");
      }
      const int previous = checks;
      button->invoke_accessible_default_action();
      if (checks != previous + 1) return fail("manual check callback was not dispatched");
      app->set_update_checking(true);
      button->invoke_accessible_default_action();
      if (checks != previous + 1) return fail("checking allowed a duplicate request");
    }
  }
  app->on_check_update_requested([] {});
  app->set_update_checking(false);
  slint::select_bundled_translation("");
  app->set_language_index(0);
  return 0;
}

std::array<bool, 6> queue_session_switches(const slint::ComponentHandle<AwjStudio>& app) {
  return {app->get_strip_metadata(), app->get_write_log(), app->get_delete_source(),
      app->get_preserve_creation_time(), app->get_preserve_modification_time(), app->get_preserve_access_time()};
}

int verify_queue_session_switches(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  app->set_selected_page(1);
  app->set_timestamp_ui_visible(true);
  app->window().set_size(slint::LogicalSize({1440.0f, 827.0f}));
  app->set_strip_metadata(false);
  app->set_write_log(false);
  app->set_delete_source(false);
  app->set_preserve_creation_time(false);
  app->set_preserve_modification_time(false);
  app->set_preserve_access_time(false);
  const std::array<std::string_view, 6> zh{"移除元数据", "写入运行日志", "删除源文件", "保留创建时间", "保留修改时间", "保留访问时间"};
  const std::array<std::string_view, 6> en{"Strip metadata", "Write run log", "Delete source files", "Preserve creation time", "Preserve modification time", "Preserve access time"};
  for (const int language : {0, 1}) {
    slint::select_bundled_translation(language ? "en" : "");
    app->set_language_index(language);
    const auto& labels = language ? en : zh;
    for (std::size_t i = 0; i < labels.size(); ++i) {
      const auto checkbox = find_one(app, labels[i], Role::Checkbox);
      if (!checkbox) return fail("会话开关缺失");
      checkbox->invoke_accessible_default_action();
      std::array<bool, 6> expected{};
      expected[i] = true;
      if (queue_session_switches(app) != expected) return fail("会话开关不能独立勾选");
      app->set_running(true);
      checkbox->invoke_accessible_default_action();
      app->set_running(false);
      if (queue_session_switches(app) != expected) return fail("运行时仍可修改会话开关");
      checkbox->invoke_accessible_default_action();
      if (queue_session_switches(app) != std::array<bool, 6>{}) return fail("会话开关不能取消");
    }
  }
  app->set_strip_metadata(true);
  app->set_write_log(true);
  app->set_delete_source(true);
  app->set_preserve_creation_time(true);
  app->set_preserve_modification_time(true);
  app->set_preserve_access_time(true);
  const auto selected = queue_session_switches(app);
  for (const int theme : {1, 2}) for (const int language : {0, 1}) {
    app->set_theme_index(theme);
    app->set_language_index(language);
    slint::select_bundled_translation(language ? "en" : "");
    if (queue_session_switches(app) != selected) return fail("切换主题或语言清空了会话开关");
  }
  if (queue_session_switches(AwjStudio::create()) != std::array<bool, 6>{})
    return fail("新组件继承了上一会话的开关");
  return 0;
}

int verify_queue_option_layout(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  const std::array<std::string_view, 6> zh{"移除元数据", "写入运行日志", "删除源文件", "保留创建时间", "保留修改时间", "保留访问时间"};
  const std::array<std::string_view, 6> en{"Strip metadata", "Write run log", "Delete source files", "Preserve creation time", "Preserve modification time", "Preserve access time"};
  app->set_selected_page(1);
  for (const int language : {0, 1}) {
    slint::select_bundled_translation(language ? "en" : "");
    app->set_language_index(language);
    for (const bool timestamps : {true, false})
    for (const float width : {747.0f, 796.0f, 960.0f, 1171.0f, 1440.0f}) {
      app->set_timestamp_ui_visible(timestamps);
      app->window().set_size(slint::LogicalSize({width, 827.0f}));
      const auto& labels = language ? en : zh;
      const std::size_t option_count = timestamps ? 6 : 3;
      std::array<float, 6> tops{}, lefts{};
      float required_width = static_cast<float>((option_count - 1) * 10);
      float content_left = 0;
      float option_width = 0;
      for (std::size_t i = 0; i < option_count; ++i) {
        const auto option = find_one(app, labels[i], Role::Checkbox);
        if (!option) return fail("queue option is missing");
        if (i == 0) { content_left = option->absolute_position().x; option_width = option->size().width; }
        else if (std::fabs(option->size().width - option_width) > 0.5f) return fail("queue options are not equal width");
        tops[i] = option->absolute_position().y;
        lefts[i] = option->absolute_position().x;
        required_width += option->size().width;
        if (option->size().width <= 20 ||
            option->absolute_position().x + option->size().width > width - 25.5f)
          return fail("queue option is clipped or has no text space");
      }
      if (find_one(app, language ? "Write CSV report" : "写入 CSV 报告", Role::Checkbox))
        return fail("independent CSV checkbox is still exposed");
      if (find_one(app, "日志同时包含 CSV 报告；删除源文件仅在成功编码后移入回收站，不会永久删除。", Role::Text) ||
          find_one(app, "Logs include CSV. Sources go to the Recycle Bin only after encoding succeeds, never deleted permanently.", Role::Text))
        return fail("队列不应再显示已删除的日志和回收站说明行");
      const auto log = find_one(app, labels[1], Role::Checkbox);
      const auto recycle = find_one(app, labels[2], Role::Checkbox);
      app->set_write_log(false);
      app->set_delete_source(false);
      log->invoke_accessible_default_action();
      if (!app->get_write_log() || app->get_delete_source())
        return fail("run-log checkbox changed recycling instead of logging");
      recycle->invoke_accessible_default_action();
      if (!app->get_write_log() || !app->get_delete_source())
        return fail("source checkbox did not control recycling independently");
      log->invoke_accessible_default_action();
      if (app->get_write_log() || !app->get_delete_source())
        return fail("disabling logging changed the recycling choice");
      app->set_running(true);
      recycle->invoke_accessible_default_action();
      log->invoke_accessible_default_action();
      app->set_running(false);
      if (app->get_write_log() || !app->get_delete_source())
        return fail("queue checkboxes stayed active during encoding");
      recycle->invoke_accessible_default_action();
      if (app->get_delete_source()) return fail("recycling could not be disabled");
      const float available = width - 26 - content_left;
      const int columns = required_width <= available + 0.5f ? static_cast<int>(option_count) : option_width * 3 + 20 <= available + 0.5f ? 3 : option_width * 2 + 10 <= available + 0.5f ? 2 : 1;
      for (std::size_t i = 0; i < option_count; ++i) {
        if (std::fabs(tops[i] - tops[(i / columns) * columns]) > 0.5f ||
            std::fabs(lefts[i] - content_left - static_cast<float>(i % columns) * (option_width + 10)) > 0.5f ||
            (i >= columns && tops[i] <= tops[i - columns]))
          return fail("queue options do not use the available equal-width columns");
      }
      const auto format = find_one(app, language ? "Queue output format" : "队列输出格式", Role::Combobox);
      const auto preset = find_one(app, language ? "Queue preset" : "队列预设", Role::Combobox);
      const auto collision = find_one(app, language ? "On conflict" : "重复处理", Role::Combobox);
      const auto sha = find_one(app, "SHA", Role::Button);
      const auto input = find_one(app, language ? "Input path" : "输入路径", Role::TextInput);
      const auto params = find_one(app, language ? "Params" : "参数", Role::Button);
      if (!format || !preset || !collision || !sha || !input || !params)
        return fail("queue alignment control is missing");
      const float edge = collision->absolute_position().x + collision->size().width;
      if (std::fabs(format->size().width - preset->size().width) > 0.5f ||
          std::fabs(preset->absolute_position().x + preset->size().width - sha->absolute_position().x - sha->size().width) > 0.5f ||
          (width == 747.0f && std::fabs(sha->absolute_position().x + sha->size().width - edge) > 0.5f) ||
          std::fabs(params->absolute_position().x - input->absolute_position().x) > 0.5f)
        return fail("queue controls do not share the path and collision edges");
    }
  }
  slint::select_bundled_translation("");
  app->set_language_index(0);
  app->set_timestamp_ui_visible(true);
  return 0;
}

int verify_queue_collision_choices(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  app->set_selected_page(1);
  for (const int language : {0, 1}) {
    slint::select_bundled_translation(language ? "en" : "");
    app->set_language_index(language);
    const auto collision = find_one(app, language ? "On conflict" : "重复处理", Role::Combobox);
    if (!collision) return fail("collision selector is missing");
    for (int index = 0; index <= 4; ++index) {
      collision->invoke_accessible_default_action();
      send_key(app, slint::platform::key_codes::Home);
      for (int step = 0; step < index; ++step) send_key(app, slint::platform::key_codes::DownArrow);
      send_key(app, slint::platform::key_codes::Return);
      if (app->get_collision_index() != index)
        return fail("collision selector lost a legacy index or the appended numbering choice");
    }
  }
  slint::select_bundled_translation("");
  app->set_language_index(0);
  return 0;
}

int verify_queue_pointer_dispatch(const slint::ComponentHandle<AwjStudio>& app) {
  app->set_selected_page(1);
  app->set_selected_queue_index(-1);
  app->set_queue_failed_only(false);
  app->window().set_size(slint::LogicalSize({1171.0f, 900.0f}));
  auto rows = std::make_shared<slint::VectorModel<TaskRow>>();
  awj::ui::bind_queue_model(*app, rows);
  int downs = 0, ups = 0, menu_actions = 0;
  bool invalid = false, recording = false;
  std::vector<std::pair<int, int>> pointer_events;
  app->on_queue_row_pointer_event([&](int index, int button, int kind, float) {
    if (!recording) return;
    invalid = invalid || index != 0 || (kind != 2 && button != 0);
    pointer_events.emplace_back(button, kind);
    if (kind == 0) ++downs;
    if (kind == 1) ++ups;
  });
  app->on_queue_menu_action([&](int, slint::SharedString) { ++menu_actions; });
  for (const int state : {0, 1, 2, 3, 4}) {
    app->set_running(state == 1);
    rows->set_vector({TaskRow{.order = "1", .filename = "double-click.png",
        .folder = "queue", .size = "1 KiB", .status = "fixture",
        .locked = state != 0, .state = state, .input_path = "queue/double-click.png",
        .output_path = "queue/double-click(7).avif"}});
    // Preselect and settle the detail panel so a 1px hover move stays on the same row.
    app->set_selected_queue_index(0);
    slint::private_api::testing::mock_elapsed_time(250);
    const auto touches = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::row-touch");
    if (touches.size() != 1) return fail("queue row pointer target is missing");
    const auto position = touches[0].absolute_position();
    const auto extent = touches[0].size();
    const slint::LogicalPosition point{{position.x + std::min(50.0f, extent.width / 2),
                                       position.y + extent.height / 2}};
    for (const bool micro_move : {false, true}) {
      const int before_down = downs, before_up = ups;
      pointer_events.clear();
      recording = true;
      app->window().dispatch_pointer_press_event(point, slint::PointerEventButton::Left);
      app->window().dispatch_pointer_release_event(point, slint::PointerEventButton::Left);
      const slint::LogicalPosition second{{point.x + (micro_move ? 1.0f : 0.0f), point.y}};
      if (micro_move) app->window().dispatch_pointer_move_event(second);
      app->window().dispatch_pointer_press_event(second, slint::PointerEventButton::Left);
      app->window().dispatch_pointer_release_event(second, slint::PointerEventButton::Left);
      recording = false;
      if (invalid || downs != before_down + 2 || ups != before_up + 2 || menu_actions != 0)
        return fail("real double click did not reach the row pointer callback independently of the menu");
      int releases = 0;
      bool saw_hover_move = false;
      for (const auto& [button, kind] : pointer_events) {
        if (button == 0 && kind == 1) {
          ++releases;
        } else if (releases == 1) {
          // This is the reset predicate used by both actual platform handlers,
          // not a second implementation of double-click state in this fixture.
          if (awj::studio::queue_pointer_resets_double_click(button, kind))
            return fail("event between left releases would reset the platform double-click record");
          saw_hover_move = saw_hover_move || (button == 2 && kind == 2);
        }
      }
      if (micro_move && !saw_hover_move)
        return fail("1px movement did not exercise Slint's no-button Other/Move callback");
    }
  }
  app->on_queue_row_pointer_event([](int, int, int, float) {});
  app->on_queue_menu_action([](int, slint::SharedString) {});
  app->set_running(false);
  awj::ui::bind_queue_model(*app, std::make_shared<slint::VectorModel<TaskRow>>());
  std::puts("queue-pointer-dispatch: fixed and 1px Other/Move between left releases passed");
  return 0;
}

int verify_queue_filter(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  auto rows = task_rows();
  rows->push_back(TaskRow{.order = "3", .filename = "a.jpeg", .suffix = "jpeg", .state = 3});
  rows->push_back(TaskRow{.order = "4", .filename = "b.JPG", .suffix = "JPG"});
  awj::ui::bind_queue_model(*app, rows);
  if (app->get_queue_formats()->row_count() != 3) return fail("JPG 和 JPEG 没有合并");
  auto button = find_one(app, "筛选", Role::Button);
  if (!button) return fail("缺少筛选按钮");
  const auto x = button->absolute_position().x;
  app->set_queue_failed_count(12345);
  if (button->absolute_position().x <= x) return fail("筛选按钮没有跟随失败计数");
  button->invoke_accessible_default_action();
  slint::private_api::testing::mock_elapsed_time(1);
  slint::private_api::testing::mock_elapsed_time(25);
  slint::private_api::testing::mock_elapsed_time(250);
  auto jpg = find_one(app, "JPG", Role::Checkbox);
  auto webp = find_one(app, "WEBP", Role::Checkbox);
  if (!jpg || !webp || !jpg->accessible_checked().value_or(false)) return fail("筛选菜单缺少已选格式");
  app->set_selected_queue_index(0);
  webp->invoke_accessible_default_action();
  if (app->get_selected_queue_index() != -1 || app->get_visible_task_rows()->row_count() != 3 ||
      app->invoke_visible_row_source_index(0) != 1 || app->get_failed_task_rows()->row_count() != 1 ||
      app->invoke_failed_row_source_index(0) != 2) return fail("筛选后原行索引或失败交集错误");
  jpg->invoke_accessible_default_action();
  send_key(app, slint::platform::key_codes::Escape);
  app->set_running(true);
  app->invoke_toggle_queue_format(1);
  if (app->get_visible_task_rows()->row_count() != 1) return fail("运行期间筛选未锁定");
  app->set_running(false);
  app->invoke_toggle_queue_format(1);
  if (app->get_visible_task_rows()->row_count() || rows->row_count() != 4)
    return fail("取消全选后仍显示文件或丢失原队列");
  rows->push_back(TaskRow{.order = "5", .filename = "c.dng", .suffix = "dng"});
  awj::ui::sync_queue_formats(*app, rows);
  if (app->get_visible_task_rows()->row_count()) return fail("新后缀扩大了筛选范围");
  app->invoke_toggle_queue_format(1);
  if (app->get_visible_task_rows()->row_count() != 2 || app->invoke_visible_row_source_index(0) != 2)
    return fail("重新勾选 JPG 未恢复两种后缀");
  app->set_queue_failed_count(1);
  return 0;
}

// Exercise pointer capture while each handle moves with its column edge.
int verify_queue_column_resize(const slint::ComponentHandle<AwjStudio>& app) {
  using Role = slint::language::AccessibleRole;
  const auto finish_page_entrance = [&] {
    slint::private_api::testing::mock_elapsed_time(1);
    slint::private_api::testing::mock_elapsed_time(20);
    for (const auto& page : slint::testing::ElementHandle::find_by_element_id(app, "AwjStudio::page-content"))
      (void)page.absolute_position();
    slint::private_api::testing::mock_elapsed_time(270);
  };
  app->set_selected_page(1);
  app->set_queue_failed_only(false);
  awj::ui::bind_queue_model(*app, task_rows());
  app->set_selected_queue_index(-1);
  app->set_queue_index_width(40.0f);
  app->set_queue_filename_width(170.0f);
  app->set_queue_dir_width(180.0f);
  app->set_queue_size_width(110.0f);
  app->set_queue_output_size_width(110.0f);
  app->set_queue_status_width(104.0f);
  app->set_queue_log_width(220.0f);
  app->window().set_size(slint::LogicalSize({1500.0f, 827.0f}));
  slint::select_bundled_translation("");
  finish_page_entrance();

  if (app->window().scale_factor() == 1.0f) {
    if (const int result = verify_queue_filter(app)) return result;
    awj::ui::bind_queue_model(*app, task_rows());
  }
  if (app->get_queue_suffix_visible()) return fail("后缀列应默认隐藏");
  app->set_queue_suffix_visible(true);
  const std::array<std::string_view, 8> titles{
      "#", "文件名", "后缀", "目录", "源文件大小", "输出大小", "状态", "输出或日志"};
  const std::array<std::string_view, 8> values{
      "2", "completed.png", "png", "C:\\smoke\\input", "1.0 MiB", "256.0 KiB", "完成", "completed.avif"};
  const auto widths = [&] {
    return std::array<float, 8>{app->get_queue_index_width(), app->get_queue_filename_width(), app->get_queue_suffix_width(),
        app->get_queue_dir_width(), app->get_queue_size_width(), app->get_queue_output_size_width(),
        app->get_queue_status_width(), app->get_queue_log_width()};
  };
  const auto visibility = [&] {
    return std::array<bool, 8>{app->get_queue_index_visible(), app->get_queue_filename_visible(), app->get_queue_suffix_visible(),
        app->get_queue_dir_visible(), app->get_queue_size_visible(), app->get_queue_output_size_visible(),
        app->get_queue_status_visible(), app->get_queue_log_visible()};
  };
  // Slint 的无障碍查询不返回完全裁剪的单元格，先在宽窗保留句柄，再核对屏外几何。
  std::array<std::optional<slint::testing::ElementHandle>, 8> header_cells, row_cells;
  for (std::size_t i = 0; i < titles.size(); ++i) {
    header_cells[i] = find_one(app, titles[i], Role::Text);
    row_cells[i] = find_one(app, values[i], Role::Text);
  }
  const auto aligned = [&] {
    const auto sizes = widths();
    for (std::size_t i = 0; i < titles.size(); ++i) {
      const auto& header = header_cells[i];
      const auto& row = row_cells[i];
      if (!header || !row) {
        std::fprintf(stderr, "queue-column lookup index=%zu header=%s row=%s\n", i,
                     header ? "yes" : "no", row ? "yes" : "no");
        return false;
      }
      if (std::fabs(header->absolute_position().x - row->absolute_position().x) > 1 ||
          std::fabs(header->size().width - row->size().width) > 1 ||
          std::fabs(header->size().width - (sizes[i] - 20)) > 1) {
        std::fprintf(stderr, "queue-column geometry index=%zu header=(%.2f,%.2f) row=(%.2f,%.2f) expected=%.2f\n", i,
                     header->absolute_position().x, header->size().width,
                     row->absolute_position().x, row->size().width, sizes[i] - 20);
        return false;
      }
    }
    return true;
  };
  if (!aligned()) return fail("队列表头与数据行的固定列未对齐或缺少源/输出大小");
  const auto drag = [&](const auto& header, float delta) {
    const auto position = header->absolute_position();
    const float x = position.x + header->size().width + 9.0f;
    const float y = position.y + header->size().height / 2;
    app->window().dispatch_pointer_press_event(slint::LogicalPosition({x, y}), slint::PointerEventButton::Left);
    for (int step = 1; step <= 6; ++step)
      app->window().dispatch_pointer_move_event(slint::LogicalPosition({x + delta * step / 6, y}));
    app->window().dispatch_pointer_release_event(slint::LogicalPosition({x + delta, y}), slint::PointerEventButton::Left);
  };
  const std::array<float, 8> deltas{12, 60, 10, 35, 24, 18, -18, 44};
  for (std::size_t i = 0; i < titles.size(); ++i) {
    const auto before = widths();
    const auto header = find_one(app, titles[i], Role::Text);
    if (!header) return fail("拖动前缺少队列表头");
    drag(header, deltas[i]);
    const auto after = widths();
    for (std::size_t j = 0; j < after.size(); ++j)
      if (std::fabs(after[j] - before[j] - (i == j ? deltas[i] : 0)) > 1)
        return fail(awj::compat::format("拖动列 {} 改变了非目标列 {} 或没有生效", i, j));
    if (!aligned()) return fail("拖动后表头与数据行错位");
  }
  const auto filename_before_minimum = app->get_queue_filename_width();
  const auto filename_for_minimum = find_one(app, "文件名", Role::Text);
  if (!filename_for_minimum) return fail("最小列宽检查缺少文件名表头");
  drag(filename_for_minimum, -1000);
  if (app->get_queue_filename_width() != 40.0f) return fail("列宽未限制为可操作的最小值");
  app->set_queue_filename_width(filename_before_minimum);
  const auto fixed_widths = widths();
  for (const float window_width : {1920.0f, 747.0f, 1100.0f, 820.0f}) {
    app->window().set_size(slint::LogicalSize({window_width, 827.0f}));
    slint::private_api::testing::mock_elapsed_time(300);
    const auto actual_widths = widths();
    if (actual_widths != fixed_widths) {
      for (std::size_t i = 0; i < actual_widths.size(); ++i)
        std::fprintf(stderr, "queue-column width window=%.0f index=%zu before=%.2f after=%.2f\n",
                     window_width, i, fixed_widths[i], actual_widths[i]);
      return fail("窗口缩放重新分配了队列列宽");
    }
    if (!aligned()) return fail(awj::compat::format("窗口宽度 {} 时表头与正文不对齐", window_width));
  }

  const auto lists = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-list");
  const auto headers = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-header");
  if (lists.size() != 1 || headers.size() != 1) return fail("队列滚动区或表头缺失");
  const auto list_pos = lists[0].absolute_position();
  const auto list_size = lists[0].size();
  const slint::LogicalPosition scrollbar_point{{list_pos.x + list_size.width / 2, list_pos.y + list_size.height - 6}};
  const auto filename_header = find_one(app, "文件名", Role::Text);
  if (!filename_header) return fail("横向滚动前缺少文件名表头");
  const auto before_scroll_x = filename_header->absolute_position().x;
  const auto header_y = headers[0].absolute_position().y;
  app->window().dispatch_pointer_scroll_event(scrollbar_point, -360, 0);
  slint::private_api::testing::mock_elapsed_time(45);
  const float during_scroll_x = filename_header->absolute_position().x;
  slint::private_api::testing::mock_elapsed_time(300);
  const float after_scroll_x = filename_header->absolute_position().x;
  if (during_scroll_x >= before_scroll_x - 0.5f || during_scroll_x <= after_scroll_x + 0.5f)
    return fail("鼠标在滚动条上转动滚轮时，队列没有平滑滚动");
  if (after_scroll_x >= before_scroll_x - 10 || !aligned() ||
      std::fabs(headers[0].absolute_position().y - header_y) > 0.5f || widths() != fixed_widths)
    return fail("横向滚动条没有同步移动表头/正文，或改变了列宽");

  const auto source_header = find_one(app, "源文件大小", Role::Text);
  if (!source_header) return fail("滚动后缺少源文件大小表头");
  drag(source_header, 30);
  auto resized_widths = fixed_widths;
  resized_widths[4] += 30;
  if (widths() != resized_widths || !aligned()) return fail("横向滚动后拖动没有只调整左列");
  app->window().dispatch_pointer_scroll_event(scrollbar_point, 100000, 0);
  slint::private_api::testing::mock_elapsed_time(300);
  const float source_x = source_header->absolute_position().x;
  app->set_queue_dir_visible(false);
  slint::private_api::testing::mock_elapsed_time(20);
  if (std::fabs(source_header->absolute_position().x - source_x + app->get_queue_dir_width()) > 1 ||
      widths() != resized_widths) return fail("隐藏列留下空隙或修改了列宽");
  app->set_selected_page(2);
  if (!slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-header").empty())
    return fail("切换页面没有真正移除队列组件");
  app->set_selected_page(1);
  finish_page_entrance();
  if (app->get_queue_dir_visible() || widths() != resized_widths) return fail("切换页面丢失列宽或显隐状态");
  const auto restored_filename = find_one(app, "文件名", Role::Text);
  const auto restored_source = find_one(app, "源文件大小", Role::Text);
  const auto restored_row_source = find_one(app, "1.0 MiB", Role::Text);
  if (!restored_filename || !restored_source || !restored_row_source || find_one(app, "目录", Role::Text) ||
      std::fabs(restored_filename->size().width - (resized_widths[1] - 20)) > 1 ||
      std::fabs(restored_source->size().width - (resized_widths[4] - 20)) > 1 ||
      std::fabs(restored_source->absolute_position().x - restored_filename->absolute_position().x - resized_widths[1] - resized_widths[2]) > 1 ||
      std::fabs(restored_source->absolute_position().x - restored_row_source->absolute_position().x) > 1)
    return fail("队列组件重建后没有恢复实际列几何与显隐绑定");
  app->set_queue_dir_visible(true);

  const auto open_menu = [&] {
    const auto header = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-header");
    if (header.size() != 1) return false;
    const auto pos = header[0].absolute_position();
    const slint::LogicalPosition point{{pos.x + 16, pos.y + 16}};
    app->window().dispatch_pointer_press_event(point, slint::PointerEventButton::Right);
    app->window().dispatch_pointer_release_event(point, slint::PointerEventButton::Right);
    if (slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) != 1)
      return false;
    // 列菜单现在也有开场动画，先推进真实绑定和计时器，再验证完成后的键盘操作。
    const auto surfaces = slint::testing::ElementHandle::find_by_element_id(app, "AwjStudio::queue-column-menu-surface");
    for (const auto& surface : surfaces) (void)surface.size();
    slint::private_api::testing::mock_elapsed_time(1);
    slint::private_api::testing::mock_elapsed_time(25);
    for (const auto& surface : surfaces) (void)surface.size();
    slint::private_api::testing::mock_elapsed_time(250);
    return slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) == 1;
  };
  // 全部列均允许隐藏，空白表头仍能右键恢复；空队列也必须可以配置列。
  awj::ui::bind_queue_model(*app, std::make_shared<slint::VectorModel<TaskRow>>());
  for (const bool show : {false, true}) {
    if (!open_menu()) return fail("空队列或全隐藏表头无法打开列菜单");
    for (std::size_t i = 0; i < titles.size(); ++i) {
      send_key(app, slint::platform::key_codes::Space);
      const auto visible = visibility();
      for (std::size_t j = 0; j < visible.size(); ++j)
        if (visible[j] != (j <= i ? show : !show)) return fail("列菜单复选框没有切换对应列");
      if (slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) != 1)
        return fail("勾选列时菜单意外关闭");
      if (i + 1 < titles.size()) send_key(app, slint::platform::key_codes::Tab);
    }
    send_key(app, slint::platform::key_codes::Escape);
    if (slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) != 0)
      return fail("列菜单未响应 Escape");
    if (widths() != resized_widths) return fail("切换列显隐丢失调整后的宽度");
  }
  awj::ui::bind_queue_model(*app, task_rows());
  app->window().set_size(slint::LogicalSize({1500.0f, 827.0f}));
  for (const int theme : {1, 2}) {
    app->set_theme_index(theme);
    for (const int language : {0, 1}) {
      slint::select_bundled_translation(language ? "en" : "");
      app->set_language_index(language);
      const auto separators = slint::testing::ElementHandle::find_by_element_id(app, "ColumnResizer::separator");
      if (separators.size() != titles.size()) return fail("并非所有队列列都有拖动分隔线");
      const auto scale = app->window().scale_factor();
      for (const auto& separator : separators) {
        if (std::fabs(separator.size().width * scale - 1) > 0.01f)
          return fail("标题分隔线不是单个物理像素");
        const auto physical_x = separator.absolute_position().x * scale;
        if (std::fabs(physical_x - std::round(physical_x)) > 0.01f)
          return fail("标题分隔线没有对齐物理像素网格");
      }
      if (!find_one(app, language ? "Source size" : "源文件大小", Role::Text) ||
          !find_one(app, language ? "Output size" : "输出大小", Role::Text) || widths() != resized_widths)
        return fail("主题或语言切换丢失大小列或固定列宽");
    }
  }
  slint::select_bundled_translation("");
  app->set_language_index(0);
  return 0;
}

// 只覆盖表头细线的真实 GPU 像素，不加载控制器、用户配置或系统右键菜单。
int verify_queue_separator_snapshots(const std::filesystem::path& directory, float scale) {
  if (scale != 1 && scale != 1.25f && scale != 1.5f && scale != 2)
    return fail("分隔线截图缩放必须为 1、1.25、1.5 或 2");
  if (!std::filesystem::create_directory(directory)) return fail("分隔线截图目录必须为新目录");
  std::ofstream metrics{directory / "pixels.tsv"};
  metrics << "theme\tseparator\tscale\tx\ty\tlogical_x\tlogical_width\tline_r\tline_g\tline_b\tbg_r\tbg_g\tbg_b\n";
  if (!metrics) return fail("无法创建分隔线像素记录");
  bool saw_wgpu = false;
  auto app = AwjStudio::create();
  app->set_current_version(AWJ_UI_VERSION);
  app->set_selected_page(1);
  app->set_selected_queue_index(-1);
  // 仅测试夹具缩窄目录列，让全部分隔线同时位于截图视口内；产品默认宽度不变。
  app->set_queue_dir_width(160);
  awj::ui::bind_queue_model(*app, std::make_shared<slint::VectorModel<TaskRow>>());
  slint::select_bundled_translation("");
  app->window().window_handle().set_const_scale_factor(scale);
  const slint::PhysicalSize size{{static_cast<std::uint32_t>(std::lround(1171 * scale)),
                                  static_cast<std::uint32_t>(std::lround(800 * scale))}};
  if (app->window().set_rendering_notifier([&](slint::RenderingState, slint::GraphicsAPI api) {
        saw_wgpu = saw_wgpu || api == slint::GraphicsAPI::Inaccessible;
      })) return fail("分隔线像素回归需要原生 Skia 渲染器");
  std::optional<std::string> error;
  int theme = 1, captures = 0, frame_attempts = 0;
  std::size_t checked_separators = 0;
  bool size_requested = false, theme_set = false;
  auto changed_at = std::chrono::steady_clock::now();
  const auto finish = [&](std::string message) {
    if (!message.empty()) error = std::move(message);
    app->hide();
    slint::quit_event_loop();
  };
  slint::Timer frames;
  frames.start(slint::TimerMode::Repeated, std::chrono::milliseconds{50}, [&] {
    try {
      if (!size_requested) {
        app->window().set_size(size);
        size_requested = true;
        return;
      }
      const auto snapshot = app->window().take_snapshot();
      const auto window_size = app->window().size();
      if (!snapshot || snapshot->width() != size.width || snapshot->height() != size.height ||
          window_size.width != size.width || window_size.height != size.height || !saw_wgpu) {
        if (++frame_attempts < 80) return;
        finish("分隔线像素回归未获取请求尺寸的原生 GPU 帧");
        return;
      }
      frame_attempts = 0;
      if (std::fabs(app->window().scale_factor() - scale) > 0.001f) {
        finish("分隔线像素回归未使用指定缩放比例");
        return;
      }
#ifdef _WIN32
      if (!app->window().win32_hwnd()) { finish("分隔线像素回归没有真实 Win32 窗口"); return; }
#endif
      if (!theme_set) {
        app->set_theme_index(theme);
        theme_set = true;
        changed_at = std::chrono::steady_clock::now();
        return;
      }
      if (std::chrono::steady_clock::now() - changed_at < std::chrono::milliseconds{350}) return;
      const auto separators = slint::testing::ElementHandle::find_by_element_id(app, "ColumnResizer::separator");
      if (separators.size() != 7) { finish("原生截图没有包含全部队列分隔线"); return; }
      const auto line = theme == 2 ? std::array{105, 105, 105} : std::array{158, 172, 192};
      const auto background = theme == 2 ? std::array{48, 48, 48} : std::array{251, 253, 255};
      const auto pixel_matches = [&](int x, int y, const std::array<int, 3>& expected) {
        const auto& pixel = snapshot->begin()[static_cast<std::size_t>(y) * snapshot->width() + x];
        return std::abs(int(pixel.r) - expected[0]) <= 2 &&
               std::abs(int(pixel.g) - expected[1]) <= 2 &&
               std::abs(int(pixel.b) - expected[2]) <= 2;
      };
      for (std::size_t i = 0; i < separators.size(); ++i) {
        const auto position = separators[i].absolute_position();
        const auto extent = separators[i].size();
        const auto physical_x = position.x * scale;
        const int x = static_cast<int>(std::lround(physical_x));
        const int y = static_cast<int>(std::lround((position.y + extent.height / 2) * scale));
        if (std::fabs(extent.width * scale - 1) > 0.01f ||
            std::fabs(physical_x - std::round(physical_x)) > 0.01f ||
            x < 1 || x + 1 >= static_cast<int>(snapshot->width()) ||
            y < 0 || y >= static_cast<int>(snapshot->height()) ||
            !pixel_matches(x, y, line) || !pixel_matches(x - 1, y, background) ||
            !pixel_matches(x + 1, y, background)) {
          (void)write_snapshot_ppm(directory / awj::compat::format("failed-theme{}.ppm", theme), *snapshot);
          finish(awj::compat::format("分隔线像素错误：theme={} separator={} x={} y={} width={:.4f}",
              theme, i, x, y, extent.width * scale));
          return;
        }
        metrics << awj::compat::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n",
            theme, i, scale, x, y, position.x, extent.width, line[0], line[1], line[2],
            background[0], background[1], background[2]);
        ++checked_separators;
      }
      if (!write_snapshot_ppm(directory / awj::compat::format("theme{}.ppm", theme), *snapshot)) {
        finish("无法保存分隔线原生截图");
        return;
      }
      ++captures;
      if (theme == 2) { finish({}); return; }
      theme = 2;
      theme_set = false;
    } catch (const std::exception& exception) { finish(exception.what()); }
  });
  app->window().on_close_requested([&] {
    error = "分隔线回归窗口在完成前关闭";
    slint::quit_event_loop();
    return slint::CloseRequestResponse::HideWindow;
  });
  slint::Timer timeout;
  timeout.start(slint::TimerMode::SingleShot, std::chrono::seconds{20}, [&] { finish("分隔线像素回归超时"); });
  app->show();
  slint::run_event_loop();
  frames.stop();
  timeout.stop();
  metrics.flush();
  if (error) return fail(*error);
  if (captures != 2 || checked_separators != 14 || !saw_wgpu || !metrics)
    return fail("分隔线像素回归未覆盖全部主题和列");
  std::printf("queue-separators scale=%.2f themes=%d separators=%zu physical_width=1 api=Skia/wgpu result=passed\n",
              double(scale), captures, checked_separators);
  return 0;
}

// 直接渲染生产组件，覆盖所有列的键盘焦点和勾选状态；不加载用户配置或同步系统菜单。
int verify_menu_rendering_snapshots(const std::filesystem::path& directory, float scale) {
  if (scale != 1 && scale != 1.25f && scale != 1.5f && scale != 2)
    return fail("菜单截图缩放必须为 1、1.25、1.5 或 2");
  if (!std::filesystem::create_directory(directory)) return fail("菜单截图目录必须为新目录");
  bool saw_wgpu = false;
  auto app = AwjStudio::create();
  app->set_current_version(AWJ_UI_VERSION);
  app->set_selected_page(1);
  app->set_selected_queue_index(-1);
  awj::ui::bind_queue_model(*app, task_rows());
  slint::select_bundled_translation("");
  app->window().window_handle().set_const_scale_factor(scale);
  const slint::PhysicalSize size{{static_cast<std::uint32_t>(std::lround(1171 * scale)),
                                  static_cast<std::uint32_t>(std::lround(800 * scale))}};
  app->window().set_size(size);
  app->set_queue_suffix_visible(true);
  struct MenuCase { int theme; int column; bool checked; };
  std::vector<MenuCase> cases;
  for (const int theme : {1, 2}) {
    for (int column = 0; column < 8; ++column) {
      cases.push_back({theme, column, true});
      cases.push_back({theme, column, false});
    }
    cases.push_back({theme, -1, true});
  }
  constexpr float menu_x = 300, menu_y = 200;
  if (app->window().set_rendering_notifier([&](slint::RenderingState, slint::GraphicsAPI api) {
        saw_wgpu = saw_wgpu || api == slint::GraphicsAPI::Inaccessible;
      })) return fail("菜单像素回归需要原生 Skia 渲染器");
  std::optional<std::string> error;
  std::size_t case_index = 0;
  int captures = 0, frame_attempts = 0;
  bool case_open = false, case_keyboard_sent = false;
  auto changed_at = std::chrono::steady_clock::now();
  const auto finish = [&](std::string message) {
    if (!message.empty()) error = std::move(message);
    app->hide();
    slint::quit_event_loop();
  };
  slint::Timer frames;
  frames.start(slint::TimerMode::Repeated, std::chrono::milliseconds{50}, [&] {
    try {
      const auto snapshot = app->window().take_snapshot();
      const auto window_size = app->window().size();
      // A native window can be clamped by the desktop. The complete menu sample region must still fit.
      const bool menu_fits = window_size.width > (menu_x + 212) * scale &&
                             window_size.height > (menu_y + 251) * scale;
      if (!snapshot || snapshot->width() != window_size.width || snapshot->height() != window_size.height ||
          !menu_fits || !saw_wgpu) {
        if (++frame_attempts < 80) return;
        finish(awj::compat::format("菜单像素回归未获取请求尺寸的原生 GPU 帧：requested={}x{} window={}x{} snapshot={}x{} wgpu={}",
            size.width, size.height, window_size.width, window_size.height,
            snapshot ? snapshot->width() : 0, snapshot ? snapshot->height() : 0, saw_wgpu));
        return;
      }
      frame_attempts = 0;
      if (std::fabs(app->window().scale_factor() - scale) > 0.001f) {
        finish("菜单像素回归未使用指定缩放比例");
        return;
      }
#ifdef _WIN32
      if (!app->window().win32_hwnd()) { finish("菜单像素回归没有真实 Win32 窗口"); return; }
#endif
      const auto current = cases.at(case_index);
      if (!case_open) {
        app->set_theme_index(current.theme);
        if (current.column >= 0) app->invoke_open_queue_column_menu(menu_x, menu_y);
        else app->invoke_open_queue_menu(0, menu_x, menu_y);
        case_open = true;
        case_keyboard_sent = false;
        changed_at = std::chrono::steady_clock::now();
        return;
      }
      if (std::chrono::steady_clock::now() - changed_at < std::chrono::milliseconds{350}) return;
      if (current.column >= 0 && !case_keyboard_sent) {
        // 开场完成后再操作，随后等待新增的焦点底色过渡，避免采到动画中的颜色。
        for (int i = 0; i < current.column; ++i) send_key(app, slint::platform::key_codes::Tab);
        if (!current.checked) send_key(app, slint::platform::key_codes::Space);
        const std::array<bool, 8> checked{app->get_queue_index_visible(), app->get_queue_filename_visible(), app->get_queue_suffix_visible(),
            app->get_queue_dir_visible(), app->get_queue_size_visible(), app->get_queue_output_size_visible(),
            app->get_queue_status_visible(), app->get_queue_log_visible()};
        if (checked[static_cast<std::size_t>(current.column)] != current.checked) {
          finish("原生列菜单未响应对应选项的键盘切换");
          return;
        }
        case_keyboard_sent = true;
        changed_at = std::chrono::steady_clock::now();
        return;
      }
      const auto pixel_matches = [&](float x, float y, const std::array<int, 3>& expected) {
        const int px = static_cast<int>(std::floor((menu_x + x) * scale));
        const int py = static_cast<int>(std::floor((menu_y + y) * scale));
        const auto& pixel = snapshot->begin()[static_cast<std::size_t>(py) * snapshot->width() + px];
        return std::abs(int(pixel.r) - expected[0]) <= 8 &&
               std::abs(int(pixel.g) - expected[1]) <= 8 &&
               std::abs(int(pixel.b) - expected[2]) <= 8;
      };
      const std::array<int, 3> panel = current.theme == 2 ? std::array{40, 40, 40} : std::array{255, 255, 255};
      const auto failed_frame = [&](std::string message) {
        (void)write_snapshot_ppm(directory / awj::compat::format("failed-theme{}-column{}-checked{}.ppm",
            current.theme, current.column, current.checked), *snapshot);
        finish(std::move(message));
      };
      if (!pixel_matches(3, 80, panel) || !pixel_matches(3, 160, panel) || !pixel_matches(3, 250, panel)) {
        failed_frame(awj::compat::format("菜单背景像素未跟随主题：theme={} column={}", current.theme, current.column));
        return;
      }
      if (current.column >= 0) {
        const std::array<int, 3> focus = current.theme == 2 ? std::array{20, 50, 91} : std::array{231, 241, 255};
        const float center_y = 34 + 34 * static_cast<float>(current.column) + 16;
        // 取整行最右侧的内部像素，避开标签和勾选框；标准 FocusBorder 在这里会产生白/黑边。
        if (!pixel_matches(210.5f, center_y, focus) || !pixel_matches(209, center_y, focus)) {
          failed_frame(awj::compat::format("列菜单仍有外框或焦点底色错误：theme={} column={} checked={}",
              current.theme, current.column, current.checked));
          return;
        }
      }
      if (current.column == -1) {
        const auto highlight = current.theme == 2 ? std::array{36, 50, 72} : std::array{231, 241, 255};
        if (!pixel_matches(205, 25, panel) ||
            !pixel_matches(205, 65, case_keyboard_sent ? highlight : panel) ||
            !pixel_matches(207, 65, case_keyboard_sent ? highlight : panel)) {
          failed_frame("文件右键菜单初始选中或悬停底色错误");
          return;
        }
        if (!case_keyboard_sent) {
          app->window().dispatch_pointer_move_event(slint::LogicalPosition{{menu_x + 100, menu_y + 65}});
          case_keyboard_sent = true;
          changed_at = std::chrono::steady_clock::now();
          return;
        }
      }
      if (current.column == -1 || (current.column == 0 && current.checked) ||
          (current.column == 4 && !current.checked)) {
        const auto name = current.column == -1 ? awj::compat::format("tasks-theme{}.ppm", current.theme)
            : awj::compat::format("columns-theme{}-column{}.ppm", current.theme, current.column);
        if (!write_snapshot_ppm(directory / name, *snapshot)) { finish("无法保存菜单原生截图"); return; }
        ++captures;
      }
      if (current.column >= 0 && !current.checked) send_key(app, slint::platform::key_codes::Space);
      send_key(app, slint::platform::key_codes::Escape);
      case_open = false;
      if (++case_index == cases.size()) finish({});
    } catch (const std::exception& exception) { finish(exception.what()); }
  });
  app->window().on_close_requested([&] {
    error = "菜单回归窗口在完成前关闭";
    slint::quit_event_loop();
    return slint::CloseRequestResponse::HideWindow;
  });
  slint::Timer timeout;
  timeout.start(slint::TimerMode::SingleShot, std::chrono::seconds{45}, [&] { finish("菜单像素回归超时"); });
  app->show();
  slint::run_event_loop();
  frames.stop();
  timeout.stop();
  if (error) return fail(*error);
  if (case_index != cases.size() || captures != 6 || !saw_wgpu) return fail("菜单像素回归未覆盖全部状态");
  std::printf("menu-rendering scale=%.2f cases=%zu snapshots=%d api=Skia/wgpu result=passed\n",
              double(scale), case_index, captures);
  return 0;
}

int run_scale(const slint::ComponentHandle<AwjStudio>& app,
              float scale_factor) {
  {
    int loads = 0;
    awj::ui::DeferredModel<int> deferred;
    deferred.set_loader([&loads] { ++loads; return std::vector<int>{1, 2}; });
    if (loads != 0 || deferred.row_count() != 2 || loads != 1 || deferred.row_data(1) != 2) {
      return fail("deferred history was loaded eagerly or returned the wrong row");
    }
    deferred.set_loader([&loads] { ++loads; return std::vector<int>{3}; });
    if (loads != 1 || deferred.row_data(0) != 3 || loads != 2) {
      return fail("deferred history did not invalidate on a verified update");
    }
  }
  app->window().window_handle().set_const_scale_factor(scale_factor);
  if (std::fabs(app->window().scale_factor() - scale_factor) > 0.001f)
    return fail("UI 回归没有使用请求的实际缩放比例");
  app->window().set_size(slint::LogicalSize({820.0f, 560.0f}));
  app->set_ui_font_options(font_options());
  awj::ui::bind_queue_model(*app, task_rows());
  app->set_update_history(update_history_rows());
  app->set_queue_failed_count(1);
  app->set_queue_success_count(1);
  app->set_queue_failed_only(false);
  app->set_selected_queue_index(0);
  app->set_current_version("1.0.1");
  app->set_update_available(true);
  app->set_update_version("1.0.2");
  app->set_update_published_at("2026-08-10T00:00:00Z");
  app->set_update_changelog_zh_cn("更新测试版");
  app->set_update_changelog_en("Update test build");
  app->set_update_summary_zh_cn("更新测试版");
  app->set_update_summary_en("Update test build");
  app->set_show_update_changelog(true);
  int retries = 0;
  int version_clicks = 0;
  app->on_retry_failed([&retries] { ++retries; });
  app->on_version_clicked([&version_clicks] { ++version_clicks; });
  const std::array pages{
      std::pair{"编码队列", 1}, std::pair{"参数设置", 0},
      std::pair{"更新日志", 4}, std::pair{"设置", 2}};
  for (const auto& [label, page] : pages) {
    auto element =
        find_one(app, label, slint::language::AccessibleRole::Tab);
    if (!element || element->accessible_role() !=
                        slint::language::AccessibleRole::Tab) {
      const auto window_size = app->window().size();
      const auto matches =
          slint::testing::ElementHandle::find_by_accessible_label(app, label);
      std::fprintf(stderr,
                   "navigation diagnostic: scale=%.1f window=%ux%u label=%s "
                   "matches=%zu\n",
                   static_cast<double>(scale_factor), window_size.width,
                   window_size.height, label, matches.size());
      for (const auto& match : matches) {
        const auto position = match.absolute_position();
        const auto size = match.size();
        std::fprintf(stderr,
                     "  role=%d pos=(%.1f,%.1f) size=(%.1f,%.1f)\n",
                     match.accessible_role()
                         ? static_cast<int>(*match.accessible_role())
                         : -1,
                     static_cast<double>(position.x),
                     static_cast<double>(position.y),
                     static_cast<double>(size.width),
                     static_cast<double>(size.height));
      }
      return fail("navigation item is missing its tab role or name");
    }
    element->invoke_accessible_default_action();
    if (app->get_selected_page() != page) {
      return fail("navigation accessibility action did not switch page");
    }
  }

  app->set_selected_page(1);
  send_key(app, slint::platform::key_codes::Tab);
  send_key(app, slint::platform::key_codes::Return);
  send_key(app, slint::platform::key_codes::DownArrow);
  send_key(app, slint::platform::key_codes::Return);
  if (app->get_selected_page() != 0) {
    return fail("Tab/Down/Enter navigation failed");
  }
  send_key(app, slint::platform::key_codes::End);
  send_key(app, slint::platform::key_codes::Return);
  if (app->get_selected_page() != 2) {
    return fail("End navigation failed");
  }
  send_key(app, slint::platform::key_codes::UpArrow);
  send_text_key(app, " ");
  if (app->get_selected_page() != 4) {
    return fail("Up/Space navigation did not reach the changelog page");
  }
  send_key(app, slint::platform::key_codes::UpArrow);
  send_text_key(app, " ");
  if (app->get_selected_page() != 0) {
    return fail("second Up/Space navigation did not reach parameters");
  }
  send_key(app, slint::platform::key_codes::Home);
  send_key(app, slint::platform::key_codes::Return);
  if (app->get_selected_page() != 1) {
    return fail("Home navigation failed");
  }

  app->set_selected_page(0);
  if (find_one(app, "菜单参数", slint::language::AccessibleRole::Tab))
    return fail("menu parameters still occupy a separate navigation page");
  if (find_one(app, "编码参数", slint::language::AccessibleRole::Button) ||
      find_one(app, "菜单参数", slint::language::AccessibleRole::Button))
    return fail("legacy parameter mode buttons are still present");
  auto parameter_options = std::make_shared<slint::VectorModel<ComboOption>>(
      std::vector<ComboOption>{{.text = "内置默认", .enabled = true},
                               {.text = "右键菜单", .enabled = true},
                               {.text = "测试用户预设", .enabled = true}});
  app->set_parameter_preset_options(parameter_options);
  auto queue_options = std::make_shared<slint::VectorModel<ComboOption>>(
      std::vector<ComboOption>{{.text = "内置默认", .enabled = true},
                               {.text = "测试用户预设", .enabled = true}});
  app->set_queue_preset_options(queue_options);
  if (app->get_parameter_preset_options()->row_count() != 3 ||
      std::string_view{app->get_parameter_preset_options()->row_data(0)->text} != "内置默认" ||
      std::string_view{app->get_parameter_preset_options()->row_data(1)->text} != "右键菜单" ||
      std::string_view{app->get_parameter_preset_options()->row_data(2)->text} != "测试用户预设" ||
      app->get_queue_preset_options()->row_count() != 2)
    return fail("parameter and queue preset option order is wrong");
  app->on_parameter_preset_selected([&](int index) { app->set_parameter_preset_index(index); });
  int installs = 0;
  int removals = 0;
  app->on_install_context_menu_requested([&] { ++installs; });
  app->on_remove_context_menu_requested([&] { ++removals; });
  const auto builtin_install = find_one(app, "安装右键菜单", slint::language::AccessibleRole::Button);
  const auto builtin_remove = find_one(app, "移除右键菜单", slint::language::AccessibleRole::Button);
  if (!find_one(app, "参数预设", slint::language::AccessibleRole::Combobox) ||
      !find_one(app, "保存预设", slint::language::AccessibleRole::Button) ||
      !builtin_install || !builtin_remove)
    return fail("built-in preset page is wrong");
  builtin_install->invoke_accessible_default_action();
  builtin_remove->invoke_accessible_default_action();
  if (installs != 0 || removals != 0)
    return fail("built-in preset menu actions must be disabled");
  app->set_preset_editor_open(true);
  app->set_preset_editor_existing(false);
  app->set_preset_editor_special_menu(false);
  if (!find_one(app, "预设名称", slint::language::AccessibleRole::TextInput) ||
      find_one(app, "删除", slint::language::AccessibleRole::Button))
    return fail("built-in save-as editor is wrong");
  app->set_preset_editor_open(false);
  const auto original_quality = app->get_quality_text();
  const auto original_menu_quality = app->get_menu_quality_text();
  app->set_quality_text("73");
  app->set_menu_quality_text("61");
  app->invoke_parameter_preset_selected(1);
  if (app->get_selected_page() != 0 ||
      !find_one(app, "参数预设", slint::language::AccessibleRole::Combobox) ||
      !find_one(app, "安装右键菜单", slint::language::AccessibleRole::Button))
    return fail("context menu preset did not show menu controls");
  if (const int result = verify_menu_toolbar_layout(app); result != 0) return result;
  app->set_preset_editor_open(true);
  app->set_preset_editor_existing(true);
  app->set_preset_editor_special_menu(true);
  app->set_preset_editor_name("右键菜单");
  app->set_preset_editor_description("测试简介");
  app->window().set_size(slint::LogicalSize({1220.0f, 1000.0f}));
  if (!find_one(app, "预设名称", slint::language::AccessibleRole::TextInput) ||
      !find_one(app, "预设简介", slint::language::AccessibleRole::TextInput) ||
      find_one(app, "删除", slint::language::AccessibleRole::Button))
    return fail("context menu preset editor is wrong");
  const auto panels = slint::testing::ElementHandle::find_by_element_id(app, "PresetEditor::preset-editor-panel");
  const auto editor_save = find_one(app, "保存", slint::language::AccessibleRole::Button);
  if (panels.size() != 1 || !editor_save) return fail("preset editor panel geometry is unavailable");
  const float bottom_gap = panels[0].absolute_position().y + panels[0].size().height -
                           editor_save->absolute_position().y - editor_save->size().height;
  if (bottom_gap < 10.0f || bottom_gap > 32.0f)
    return fail(awj::compat::format("preset editor retained {:.1f}px below its buttons", bottom_gap));
  app->set_preset_editor_open(false);
  int preset_saves = 0;
  app->on_open_preset_editor([&] { ++preset_saves; });
  find_one(app, "安装右键菜单", slint::language::AccessibleRole::Button)->invoke_accessible_default_action();
  find_one(app, "移除右键菜单", slint::language::AccessibleRole::Button)->invoke_accessible_default_action();
  find_one(app, "保存预设", slint::language::AccessibleRole::Button)->invoke_accessible_default_action();
  if (installs != 1 || removals != 1 || preset_saves != 1)
    return fail("menu mode lost an installation or save action");
  int repairs = 0;
  app->on_context_menu_warning_clicked([&] { ++repairs; });
  app->set_context_menu_warning("右键菜单版本不兼容，请点击修复。");
  const auto repair = find_one(app, "右键菜单版本不兼容，请点击修复。",
                               slint::language::AccessibleRole::Button);
  if (!repair || find_one(app, "保存参数", slint::language::AccessibleRole::Button))
    return fail("incompatible menu warning did not replace the removed action slot");
  const auto remove_action = find_one(app, "移除右键菜单", slint::language::AccessibleRole::Button);
  if (!remove_action ||
      std::fabs(repair->absolute_position().y - remove_action->absolute_position().y) > 0.5f ||
      repair->absolute_position().x < remove_action->absolute_position().x + remove_action->size().width)
    return fail("incompatible menu warning did not occupy the removed action position");
  repair->invoke_accessible_default_action();
  if (repairs != 1) return fail("incompatible menu warning lost its repair callback");
  app->set_running(true);
  find_one(app, "保存预设", slint::language::AccessibleRole::Button)->invoke_accessible_default_action();
  repair->invoke_accessible_default_action();
  app->set_running(false);
  if (preset_saves != 1 || repairs != 1) return fail("menu controls stayed active during a run");
  app->set_context_menu_warning({});
  app->invoke_parameter_preset_selected(2);
  if (app->get_selected_page() != 0 ||
      !find_one(app, "参数预设", slint::language::AccessibleRole::Combobox) ||
      !find_one(app, "安装右键菜单", slint::language::AccessibleRole::Button) ||
      app->get_quality_text() != "73" || app->get_menu_quality_text() != "61")
    return fail("switching presets mixed normal and menu parameter controls");
  find_one(app, "安装右键菜单", slint::language::AccessibleRole::Button)->invoke_accessible_default_action();
  find_one(app, "移除右键菜单", slint::language::AccessibleRole::Button)->invoke_accessible_default_action();
  if (installs != 2 || removals != 2)
    return fail("user preset context menu actions are not wired");
  app->invoke_parameter_preset_selected(0);
  app->set_quality_text(original_quality);
  app->set_menu_quality_text(original_menu_quality);

  auto settings =
      find_one(app, "设置", slint::language::AccessibleRole::Tab);
  settings->invoke_accessible_default_action();
  if (find_one(app, "GPU 加速视觉质量", slint::language::AccessibleRole::Checkbox))
    return fail("已删除的 GPU 视觉质量开关仍显示在设置页。");
  // A tall window must leave its spare space below the settings cards.
  app->window().set_size(slint::LogicalSize({1220.0f, 2000.0f}));
  auto theme_control = find_one(app, "主题", slint::language::AccessibleRole::Combobox);
  auto font_control = find_one(app, "字体", slint::language::AccessibleRole::Combobox);
  auto show_log = find_one(app, "显示更新日志", slint::language::AccessibleRole::Checkbox);
  auto only_updates = find_one(app, "仅在更新后显示更新日志", slint::language::AccessibleRole::Checkbox);
  auto check_updates = find_one(app, "检查更新", slint::language::AccessibleRole::Button);
  auto github = find_one(app, "https://github.com/Dominic485649/AWJimage", slint::language::AccessibleRole::Button);
  auto qq = find_one(app, "https://qm.qq.com/q/Wt4Ssh1igi", slint::language::AccessibleRole::Button);
  if (!theme_control || !font_control || !show_log || !only_updates || !check_updates || !github || !qq)
    return fail("settings controls or accessible links are missing");
  if (find_one(app, "AWJ的GitHub仓库地址：", slint::language::AccessibleRole::Button) ||
      find_one(app, "问题反馈/Q群交流：", slint::language::AccessibleRole::Button))
    return fail("About descriptions must not be clickable links");
  if (theme_control->absolute_position().y > 120 || font_control->absolute_position().y > 240 ||
      qq->absolute_position().y - github->absolute_position().y > 60)
    return fail("settings cards stretched their internal spacing in a tall window");
  const auto center_y = [](const auto& item) { return item->absolute_position().y + item->size().height / 2; };
  if (std::fabs(center_y(show_log) - center_y(only_updates)) > 2 ||
      std::fabs(center_y(show_log) - center_y(check_updates)) > 2)
    return fail("update controls are not on the same row");
  app->window().set_size(slint::LogicalSize({820.0f, 560.0f}));
  int menu_toggles = 0;
  app->on_shell_menu_compatibility_requested([&] { ++menu_toggles; });
  app->set_shell_menu_compatibility(false);
  auto compatibility = find_one(app, "兼容性右键菜单", slint::language::AccessibleRole::Checkbox);
  if (!compatibility) return fail("compatibility checkbox has no standalone label");
  compatibility->invoke_accessible_default_action();
  if (!app->get_shell_menu_compatibility() || menu_toggles != 1)
    return fail("compatibility checkbox could not be enabled");
  compatibility->invoke_accessible_default_action();
  if (app->get_shell_menu_compatibility() || menu_toggles != 2)
    return fail("compatibility checkbox could not be disabled");
  app->on_shell_menu_compatibility_requested([] {});
  const auto elevation_notice = "正在应用右键菜单设置；修改机器菜单时需要管理员权限。";
  app->set_menu_operation_active(true);
  app->set_menu_elevation_required(false);
  if (find_one(app, elevation_notice)) return fail("ordinary menu operation showed elevation overlay");
  app->set_menu_elevation_required(true);
  if (!find_one(app, elevation_notice)) return fail("elevated menu operation lost its notice");
  app->set_menu_operation_active(false);
  app->set_menu_elevation_required(false);
  if (find_one(app, elevation_notice)) return fail("completed menu operation retained its notice");
  auto font =
      find_one(app, "字体", slint::language::AccessibleRole::Combobox);
  if (!font || font->accessible_role() !=
                   slint::language::AccessibleRole::Combobox) {
    return fail("font combobox is missing its role or name");
  }
  slint::cbindgen_private::slint_testing_use_native_popup(
      &app->window().window_handle(), false);
  font->invoke_accessible_default_action();
  if (slint::cbindgen_private::slint_testing_active_popup_count(
          &app->window().window_handle()) != 1) {
    return fail("font popup did not open");
  }
  send_key(app, slint::platform::key_codes::End);
  send_key(app, slint::platform::key_codes::Return);
  if (app->get_ui_font_index() != 14) {
    return fail("font End selection did not reach the last item");
  }
  font->invoke_accessible_default_action();
  send_key(app, slint::platform::key_codes::Home);
  send_key(app, slint::platform::key_codes::Return);
  if (app->get_ui_font_index() != 0) {
    return fail("font Home selection did not reach the first item");
  }
  font->invoke_accessible_default_action();
  send_key(app, slint::platform::key_codes::Escape);
  slint::private_api::testing::mock_elapsed_time(1);
  slint::private_api::testing::mock_elapsed_time(230);
  if (slint::cbindgen_private::slint_testing_active_popup_count(
          &app->window().window_handle()) != 0) {
    return fail("font Escape did not close the popup");
  }
  const auto font_position = font->absolute_position();
  const auto font_size = font->size();
  app->window().dispatch_pointer_scroll_event(
      slint::LogicalPosition(
          {font_position.x + font_size.width / 2.0f,
           font_position.y + font_size.height / 2.0f}),
      0.0f, -36.0f);
  if (app->get_ui_font_index() != 1) {
    return fail(awj::compat::format(
        "focused font combobox did not handle the mouse wheel: scale={:.1f} "
        "index={} pos=({:.1f},{:.1f}) size=({:.1f},{:.1f})",
        scale_factor, app->get_ui_font_index(), font_position.x,
        font_position.y, font_size.width, font_size.height));
  }

  app->set_theme_index(1);
  if (app->get_theme_index() != 1) {
    return fail("light theme did not apply");
  }
  app->set_theme_index(2);
  if (app->get_theme_index() != 2) {
    return fail("dark theme did not apply");
  }

  app->set_selected_page(4);
  app->set_show_update_changelog(false);
  if (find_one(app, "更新日志", slint::language::AccessibleRole::Tab)) {
    return fail("hidden changelog remains in the accessible navigation tree");
  }
  auto version = find_one(app, "当前版本 1.0.1",
                          slint::language::AccessibleRole::Button);
  if (!version) {
    return fail("hiding the changelog also hid the version/update control");
  }
  version->invoke_accessible_default_action();
  if (version_clicks != 1) {
    return fail("version accessibility action did not fire");
  }
  app->set_selected_page(2);
  app->set_show_update_changelog(true);

  // 界面语言切换。中文是 @tr() 的 msgid 原文（语言索引 0），English 来自
  // ui/translations/en/LC_MESSAGES/awj.po 的 bundled 翻译。
  // select_bundled_translation 写 translations_dirty 这个真实属性，所有 @tr()
  // 绑定都会重算——可访问名也是 @tr() 的，所以这里直接用它来证明切换生效，
  // 而不是只检查那个 int 属性被写进去了。
  app->set_selected_page(0);
  if (!slint::select_bundled_translation("")) {
    return fail("could not select the Chinese default translation");
  }
  app->set_language_index(0);
  if (!find_one(app, "编辑格式", slint::language::AccessibleRole::Combobox)) {
    return fail("Chinese is not the default UI language");
  }
  if (!slint::select_bundled_translation("en")) {
    return fail("no bundled English translation; check ui/translations and the "
                "--bundle-translations flag in CMakeLists.txt");
  }
  app->set_language_index(1);
  if (!find_one(app, "Edit format", slint::language::AccessibleRole::Combobox)) {
    return fail("switching to English did not retranslate accessible names");
  }
  app->set_parameter_preset_index(1);
  if (!find_one(app, "Parameter preset", slint::language::AccessibleRole::Combobox) ||
      !find_one(app, "Install context menu", slint::language::AccessibleRole::Button))
    return fail("context menu preset did not translate");
  if (!find_one(app, "Changelog", slint::language::AccessibleRole::Tab)) {
    return fail("the new changelog navigation item was not translated");
  }
  if (find_one(app, "编辑格式", slint::language::AccessibleRole::Combobox)) {
    return fail("Chinese accessible name survived the switch to English");
  }
  app->set_selected_page(2);
  if (!find_one(app, "Compatibility context menu", slint::language::AccessibleRole::Checkbox))
    return fail("compatibility checkbox English translation is missing");
  // 切回中文：后面的断言仍按中文可访问名查找。
  if (!slint::select_bundled_translation("")) {
    return fail("could not switch back to the Chinese default language");
  }
  app->set_language_index(0);
  app->set_selected_page(0);
  app->set_parameter_preset_index(1);
  if (find_one(app, "查看说明", slint::language::AccessibleRole::Button) ||
      !find_one(app, "安装右键菜单", slint::language::AccessibleRole::Button))
    return fail("menu page did not start with its installation controls");
  if (!find_one(app, "编辑格式", slint::language::AccessibleRole::Combobox)) {
    return fail("switching back to Chinese did not restore the msgid text");
  }
  app->set_parameter_preset_index(0);

  app->set_selected_page(1);
  app->window().set_size(slint::LogicalSize({1220.0f, 827.0f}));
  app->set_selected_queue_index(-1);
  slint::private_api::testing::mock_elapsed_time(1);
  slint::private_api::testing::mock_elapsed_time(20);
  const auto table = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-table");
  const auto header = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-header");
  const auto viewport = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-viewport");
  if (table.size() != 1 || header.size() != 1 || viewport.size() != 1)
    return fail("queue geometry elements are missing");
  // Realize the first frame, then let the page entrance settle before measuring the list.
  (void)viewport[0].absolute_position();
  slint::private_api::testing::mock_elapsed_time(270);
  const auto table_position = table[0].absolute_position();
  const auto table_size = table[0].size();
  const auto regions = app->get_drop_regions();
  if (regions->row_count() != 3) return fail("native drop target regions are missing");
  const std::array<std::string_view, 2> drop_labels{"输入路径", "输出目录"};
  for (std::size_t i = 0; i < drop_labels.size(); ++i) {
    const auto field = find_one(app, drop_labels[i], slint::language::AccessibleRole::TextInput);
    const auto region = regions->row_data(i);
    if (!field || !region) return fail("drop target field is missing");
    const auto position = field->absolute_position();
    const auto size = field->size();
    if (std::fabs(region->x - position.x) > 1 || std::fabs(region->y - position.y) > 1 ||
        std::fabs(region->width - size.width) > 1 || std::fabs(region->height - size.height) > 1)
      return fail("native drop region does not match its logical input field");
  }
  const auto queue_region = *regions->row_data(2);
  if (std::fabs(queue_region.x - table_position.x) > 1 ||
      std::fabs(queue_region.y - table_position.y) > 1 ||
      std::fabs(queue_region.width - table_size.width) > 1 ||
      std::fabs(queue_region.height - table_size.height) > 1)
    return fail("native drop region does not match the queue");
  if (std::fabs(header[0].absolute_position().y - table_position.y) > 0.5f)
    return fail("queue header is not anchored to the top of its table");
  const auto closed_top = viewport[0].absolute_position().y;
  app->set_selected_queue_index(0);
  slint::private_api::testing::mock_elapsed_time(250);
  const auto detail = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-detail");
  if (detail.size() != 1) return fail("queue detail geometry is missing");
  const auto card = detail[0].absolute_position();
  const auto card_size = detail[0].size();
  const auto open_top = viewport[0].absolute_position().y;
  if (open_top < card.y + card_size.height || open_top > card.y + card_size.height + 8.5f ||
      std::fabs(table[0].size().height - table_size.height) > 0.5f)
    return fail("queue detail overlaps its list or resizes the queue table");
  const slint::LogicalPosition click{{card.x + card_size.width / 2, card.y + card_size.height / 2}};
  app->window().dispatch_pointer_press_event(click, slint::PointerEventButton::Left);
  if (app->get_selected_queue_index() != 0) return fail("queue detail closed before pointer release");
  app->window().dispatch_pointer_release_event(click, slint::PointerEventButton::Left);
  if (app->get_selected_queue_index() != -1) return fail("queue detail click did not close on release");
  slint::private_api::testing::mock_elapsed_time(90);
  const auto intermediate_top = viewport[0].absolute_position().y;
  if (intermediate_top <= closed_top || intermediate_top >= open_top)
    return fail("queue viewport does not animate when closing details");
  slint::private_api::testing::mock_elapsed_time(160);
  if (std::fabs(viewport[0].absolute_position().y - closed_top) > 0.5f)
    return fail("queue viewport did not recover after closing details");
  std::vector<TaskRow> scrolling_rows(80, *task_rows()->row_data(0));
  for (std::size_t i = 0; i < scrolling_rows.size(); ++i)
    scrolling_rows[i].filename = slint::SharedString{awj::compat::format("scroll-row-{:03}", i)};
  awj::ui::bind_queue_model(*app, std::make_shared<slint::VectorModel<TaskRow>>(std::move(scrolling_rows)));
  app->set_selected_queue_index(0);
  slint::private_api::testing::mock_elapsed_time(250);
  const auto scrolled_top = viewport[0].absolute_position();
  app->window().dispatch_pointer_scroll_event(
      slint::LogicalPosition({scrolled_top.x + 60, scrolled_top.y + 50}), 0, -340);
  slint::private_api::testing::mock_elapsed_time(250);
  const auto first_visible = [&] {
    std::string label;
    float first_y = 1e9f;
    const auto top = viewport[0].absolute_position().y;
    slint::testing::ElementHandle::visit_elements(app, [&](auto element) {
      const auto y = element.absolute_position().y;
      if (element.accessible_role() == slint::language::AccessibleRole::ListItem &&
          y >= top && y < first_y && element.accessible_label()) {
        first_y = y;
        label = element.accessible_label()->data();
      }
    });
    return label;
  };
  const auto anchor = first_visible();
  if (anchor.empty() || anchor.starts_with("scroll-row-000")) return fail("queue scroll check did not leave the first row");
  app->set_selected_queue_index(-1);
  slint::private_api::testing::mock_elapsed_time(250);
  if (first_visible() != anchor) return fail("closing details lost the scrolled queue anchor");
  awj::ui::bind_queue_model(*app, task_rows());
  app->set_selected_queue_index(0);
  for (const int language : {0, 1}) {
    slint::select_bundled_translation(language ? "en" : "");
    app->set_language_index(language);
    float previous_selector_width = -1.0f;
    for (const float width : {747.0f, 1171.0f, 1800.0f}) {
      if (const int result = verify_template_token_layout(app, width, language == 1);
          result != 0) return result;
      // Stage text in the scroll view must be visible to the accessibility query.
      app->window().set_size(slint::LogicalSize({width, 720.0f}));
      if (const int result = verify_queue_stage_detail(app, width, language == 1);
          result != 0) return result;
      const auto selector = find_one(app, language ? "Queue preset" : "队列预设",
                                     slint::language::AccessibleRole::Combobox);
      if (!selector) return fail("queue preset selector disappeared after resize");
      if (previous_selector_width >= 0.0f &&
          std::fabs(selector->size().width - previous_selector_width) > 0.5f)
        return fail("queue selector changed its fixed width");
      previous_selector_width = selector->size().width;
    }
  }
  slint::select_bundled_translation("");
  app->set_language_index(0);
  app->window().set_size(slint::LogicalSize({820.0f, 560.0f}));
  slint::private_api::testing::mock_elapsed_time(16);
  (void)viewport[0].absolute_position();
  slint::private_api::testing::mock_elapsed_time(250);
  if (!find_one(app, "输入路径",
                slint::language::AccessibleRole::TextInput) ||
      !find_one(app, "输出目录",
                slint::language::AccessibleRole::TextInput)) {
    return fail("queue path fields are missing accessible names or roles");
  }
  auto queue_list =
      find_one(app, "编码任务", slint::language::AccessibleRole::List);
  if (!queue_list || queue_list->accessible_item_count() != 2) {
    return fail("queue list is missing its role, name, or item count");
  }
  if (queue_list->size().height < 34.0f) {
    return fail(awj::compat::format(
        "queue list has less than one visible row at minimum size: {:.1f}px (table {:.1f}px, viewport {:.1f}px)",
        queue_list->size().height, table[0].size().height, viewport[0].size().height));
  }
  app->set_queue_failed_only(true);
  if (app->get_failed_task_rows()->row_count() != 1 ||
      app->invoke_failed_row_source_index(0) != 0) {
    return fail("failure filter lost its source queue index");
  }
  {
    auto source = task_rows();
    awj::ui::bind_queue_model(*app, source);
    source->insert(0, TaskRow{});
    if (app->invoke_failed_row_source_index(0) != 1) {
      return fail("inserting a non-failed task broke filtered source indices");
    }
    source->erase(0);
    auto failed = *source->row_data(0);
    failed.state = 2;
    awj::ui::replace_queue_row(*app, source, 0, failed);
    if (app->get_failed_task_rows()->row_count() != 0 || app->get_queue_failed_count() != 0) {
      return fail("finishing a failed task did not update the projection and counters");
    }
    failed.state = 3;
    awj::ui::replace_queue_row(*app, source, 0, failed);
    if (app->get_failed_task_rows()->row_count() != 1 || app->get_queue_failed_count() != 1) {
      return fail("failed task did not return to the projection");
    }
    awj::ui::bind_queue_model(*app, task_rows());
  }
  if (!app->get_queue_failed_only() ||
      queue_list->accessible_item_count() != 1) {
    return fail("failed-only filter did not update the accessible item count");
  }
  auto retry =
      find_one(app, "重试失败", slint::language::AccessibleRole::Button);
  if (!retry || retry->accessible_role() !=
                    slint::language::AccessibleRole::Button) {
    return fail("retry button is missing its role or name");
  }
  retry->invoke_accessible_default_action();
  if (retries != 1) {
    return fail("retry accessibility action did not fire");
  }
  if (!find_one(app, "关闭详情", slint::language::AccessibleRole::Button)) {
    return fail("selected-item details did not open");
  }

  app->set_queue_failed_only(false);
  app->set_selected_queue_index(0);
  app->invoke_open_queue_menu(1, 360.0f, 220.0f);
  if (app->get_selected_queue_index() != 0) {
    return fail("opening a queue context menu changed the detail selection");
  }
  app->invoke_open_queue_menu(0, 360.0f, 220.0f);
  if (slint::cbindgen_private::slint_testing_active_popup_count(
          &app->window().window_handle()) != 1) {
    return fail("queue context menu did not open");
  }
  send_key(app, slint::platform::key_codes::End);
  send_key(app, slint::platform::key_codes::Escape);
  if (slint::cbindgen_private::slint_testing_active_popup_count(
          &app->window().window_handle()) != 0) {
    return fail("queue context menu did not handle End/Escape");
  }

  bool invalid_geometry = false;
  slint::testing::ElementHandle::visit_elements(
      app, [&invalid_geometry, scale_factor](slint::testing::ElementHandle element) {
        if (!element.accessible_role() ||
            *element.accessible_role() ==
                slint::language::AccessibleRole::None) {
          return;
        }
        const auto size = element.size();
        const auto position = element.absolute_position();
        if (size.width <= 0.0f || size.height <= 0.0f ||
            position.x + size.width < 0.0f ||
            position.y + size.height < 0.0f || position.x > 820.0f ||
            position.y > 560.0f) {
          invalid_geometry = true;
          const auto label = element.accessible_label();
          const auto id = element.id();
          std::fprintf(
              stderr,
              "clipped accessible control: scale=%.1f pos=(%.1f,%.1f) "
              "size=(%.1f,%.1f) label=%s id=%s\n",
              static_cast<double>(scale_factor), static_cast<double>(position.x),
              static_cast<double>(position.y), static_cast<double>(size.width),
              static_cast<double>(size.height),
              label ? label->data() : "<unnamed>", id ? id->data() : "<none>");
        }
      });
  if (invalid_geometry) {
    return fail("an accessible control is clipped outside the minimum window");
  }

  // 混合完成/等待行的真实 UI 投影；生产扫描与编码闭环另由平台队列测试覆盖。
  {
    auto complete = *task_rows()->row_data(1);
    complete.filename = "B.png";
    complete.state = 2;
    complete.output_path = "B-output.png";
    auto again = complete;
    again.filename = "A.png";
    auto source = std::make_shared<slint::VectorModel<TaskRow>>(std::vector{complete, again});
    awj::ui::bind_queue_model(*app, source);
    app->set_queue_success_count(2);
    app->set_queue_failed_count(0);
    app->set_queue_running_count(0);
    app->set_queue_pending_count(0);
    again.state = 0;
    again.status = "等待编码";
    again.output_path = "";
    again.output_size = "";
    awj::ui::replace_queue_row(*app, source, 1, again);
    auto added = again;
    added.filename = "C.png";
    source->push_back(added);
    awj::ui::adjust_queue_count(*app, added.state, 1);
    app->set_progress(0);
    app->set_selected_queue_index(1);
    app->set_queue_failed_only(false);
    if (app->get_queue_success_count() != 1 || app->get_queue_pending_count() != 2 ||
        app->get_failed_task_rows()->row_count() != 0 ||
        source->row_data(0)->output_path != slint::SharedString{"B-output.png"} ||
        !source->row_data(1)->output_path.empty() || app->get_progress() != 0 ||
        !find_one(app, "关闭详情", slint::language::AccessibleRole::Button))
      return fail("重新入队的混合行破坏了结果、计数、详情或进度投影");
    app->invoke_open_queue_menu(1, 360.0f, 220.0f);
    app->invoke_close_queue_menu();
    if (slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle()) != 0)
      return fail("重新导入后队列位置菜单未关闭");
    app->set_queue_failed_only(true);
    app->set_selected_queue_index(-1);
    const auto filtered = find_one(app, "编码任务", slint::language::AccessibleRole::List);
    if (!filtered || filtered->accessible_item_count() != 0)
      return fail("等待编码行仍出现在失败过滤中");
    awj::ui::bind_queue_model(*app, task_rows());
    app->set_queue_success_count(1);
    app->set_queue_failed_count(1);
    app->set_queue_pending_count(0);
    app->set_queue_failed_only(false);
    app->set_selected_queue_index(0);
  }
  if (const int result = verify_parameter_matrix(app)) return result;
  if (const int result = verify_language_options(app)) return result;
  if (const int result = verify_manual_update(app)) return result;
  if (const int result = verify_queue_option_layout(app)) return result;
  return verify_queue_column_resize(app);
}

int verify_highlight_travel(const slint::ComponentHandle<AwjStudio>& app, std::string_view id,
                            slint::LogicalPosition from, slint::LogicalPosition to) {
  app->window().dispatch_pointer_move_event(from);
  slint::private_api::testing::mock_elapsed_time(1);
  auto highlights = slint::testing::ElementHandle::find_by_element_id(app, id);
  if (highlights.size() != 1) return fail(awj::compat::format("高光控件数量错误 {}", id));
  (void)highlights[0].absolute_position();
  slint::private_api::testing::mock_elapsed_time(180);
  const float start = highlights[0].absolute_position().y;
  app->window().dispatch_pointer_move_event(to);
  slint::private_api::testing::mock_elapsed_time(1);
  (void)highlights[0].absolute_position();
  slint::private_api::testing::mock_elapsed_time(45);
  const float middle = highlights[0].absolute_position().y;
  slint::private_api::testing::mock_elapsed_time(180);
  const float end = highlights[0].absolute_position().y;
  if (std::fabs(end - start - (to.y - from.y)) > 1.0f ||
      middle <= std::min(start, end) + 0.5f || middle >= std::max(start, end) - 0.5f)
    return fail(awj::compat::format("高光缺少连续移动 {} [{:.1f}, {:.1f}, {:.1f}]", id, start, middle, end));
  return 0;
}

int verify_page_entrance(const slint::ComponentHandle<AwjStudio>& app) {
  using Element = slint::testing::ElementHandle;
  const auto viewport = Element::find_by_element_id(app, "AwjStudio::content-viewport");
  const auto content = Element::find_by_element_id(app, "AwjStudio::page-content");
  if (viewport.size() != 1 || content.size() != 1) return fail("未找到侧栏页面视口");
  const auto offset = [&] {
    return content[0].absolute_position().y - viewport[0].absolute_position().y;
  };
  const auto verify_direction = [&](float sign) -> bool {
    if (std::abs(offset() - sign * 24) > 0.5f) return false;
    slint::private_api::testing::mock_elapsed_time(16);
    (void)offset();
    slint::private_api::testing::mock_elapsed_time(70);
    const float middle = offset() * sign;
    slint::private_api::testing::mock_elapsed_time(260);
    return middle > 0.5f && middle < 23.5f && std::abs(offset()) < 0.5f;
  };
  if (!verify_direction(-1)) return fail("首次打开时页面未从上往下滑入");
  app->set_selected_page(2);
  slint::private_api::testing::mock_elapsed_time(1);
  if (!verify_direction(1)) return fail("切向下方的侧栏项时页面未从下往上滑入");
  app->set_selected_page(1);
  slint::private_api::testing::mock_elapsed_time(1);
  if (!verify_direction(-1)) return fail("切向上方的侧栏项时页面未从上往下滑入");

  const auto marker = Element::find_by_element_id(app, "AwjStudio::nav-selection-highlight");
  const auto params = Element::find_by_element_id(app, "AwjStudio::params-nav");
  if (marker.size() != 1 || params.size() != 1) return fail("侧栏选中高光缺失");
  const auto original_y = marker[0].absolute_position().y;
  const auto params_position = params[0].absolute_position();
  app->window().dispatch_pointer_move_event(slint::LogicalPosition({params_position.x + 24, params_position.y + 20}));
  slint::private_api::testing::mock_elapsed_time(220);
  if (app->get_selected_page() != 1 || std::fabs(marker[0].absolute_position().y - original_y) > 0.5f)
    return fail("鼠标悬停移动了侧栏选中高光");
  app->set_selected_page(0);
  slint::private_api::testing::mock_elapsed_time(1);
  (void)marker[0].absolute_position();
  slint::private_api::testing::mock_elapsed_time(220);
  if (std::fabs(marker[0].absolute_position().y - params_position.y) > 0.5f)
    return fail("侧栏高光未随当前页面移动");

  app->set_selected_page(1);
  slint::private_api::testing::mock_elapsed_time(1);
  if (!verify_direction(-1)) return fail("侧栏动效测试未恢复到编码队列");
  return 0;
}

// 使用生产组件和模拟时钟验证菜单动效。
int verify_queue_menu_animation(const slint::ComponentHandle<AwjStudio>& app,
                                bool english) {
  using Role = slint::language::AccessibleRole;
  app->set_selected_page(1);
  app->set_selected_queue_index(-1);
  awj::ui::bind_queue_model(*app, task_rows());
  app->window().set_size(slint::LogicalSize({1171.0f, 800.0f}));
  slint::cbindgen_private::slint_testing_use_native_popup(&app->window().window_handle(), false);
  const auto active_popups = [&] {
    return slint::cbindgen_private::slint_testing_active_popup_count(&app->window().window_handle());
  };
  const auto list = slint::testing::ElementHandle::find_by_element_id(app, "QueuePage::queue-list");
  if (list.size() != 1) return fail("队列平滑高光测试找不到列表");
  const auto list_position = list[0].absolute_position();
  if (const int result = verify_highlight_travel(app, "QueuePage::queue-hover-highlight",
          slint::LogicalPosition({list_position.x + 40, list_position.y + 17}),
          slint::LogicalPosition({list_position.x + 40, list_position.y + 51})))
    return result;

  const auto verify_open = [&](bool columns, float x, float y) -> int {
    if (columns) app->invoke_open_queue_column_menu(x, y);
    else app->invoke_open_queue_menu(0, x, y);
    if (active_popups() != 1) return fail("菜单互斥打开后弹窗数量错误");
    const auto id = columns ? "AwjStudio::queue-column-menu-surface" : "AwjStudio::queue-menu-surface";
    const auto surfaces = slint::testing::ElementHandle::find_by_element_id(app, id);
    if (surfaces.size() != 1) return fail(awj::compat::format("未找到动画菜单表面 {}", id));
    const auto& surface = surfaces[0];
    const auto initial = surface.size();
    const auto initial_position = surface.absolute_position();
    if (initial.width > 1 || initial.height > 1)
      return fail("右键菜单没有从折叠状态开始展开");
    slint::private_api::testing::mock_elapsed_time(1);
    slint::private_api::testing::mock_elapsed_time(25);
    (void)surface.size();
    slint::private_api::testing::mock_elapsed_time(50);
    const auto middle = surface.size();
    const float expected_width = columns ? 220.0f : 216.0f;
    const float expected_height = columns ? 314.0f : 338.0f;
    if (!(middle.width > 1 && middle.width < expected_width - 0.1f &&
          middle.height > 1 && middle.height < expected_height - 0.1f))
      return fail(awj::compat::format("菜单缺少展开动画中间帧：columns={} size=({}, {})",
                              columns, middle.width, middle.height));
    slint::private_api::testing::mock_elapsed_time(250);
    const auto final_size = surface.size();
    const auto final_position = surface.absolute_position();
    if (std::fabs(final_size.width - expected_width) > 0.5f ||
        std::fabs(final_size.height - expected_height) > 0.5f)
      return fail("菜单动画结束后尺寸错误");
    if (initial_position.x < final_position.x - 0.5f || initial_position.y < final_position.y - 0.5f)
      return fail("菜单展开起点超出点击位置方向");
    return 0;
  };
  for (const auto point : {slint::LogicalPosition{{300, 200}}, slint::LogicalPosition{{1160, 790}}}) {
    for (int reopen = 0; reopen < 2; ++reopen) {
      if (const int result = verify_open(true, point.x, point.y)) return result;
      const auto option = find_one(app, "#", Role::Checkbox);
      if (!option || !option->accessible_checked() || !*option->accessible_checked())
        return fail("列菜单的勾选状态丢失");
      send_key(app, slint::platform::key_codes::Space);
      if (app->get_queue_index_visible()) return fail("动画后的列菜单不响应键盘切换");
      send_key(app, slint::platform::key_codes::Space);
      if (!app->get_queue_index_visible()) return fail("列菜单无法恢复勾选状态");
      if (const int result = verify_open(false, point.x, point.y)) return result;
      if (const int result = verify_open(true, point.x, point.y)) return result;
      send_key(app, slint::platform::key_codes::Escape);
      if (active_popups() != 0) return fail("列菜单不响应 Escape");
    }
  }
  app->invoke_open_queue_column_menu(300, 200);
  send_key(app, slint::platform::key_codes::Escape);
  slint::private_api::testing::mock_elapsed_time(300);
  if (active_popups() != 0) return fail("开场计时器在关闭后重新打开菜单");
  if (const int result = verify_open(true, 300, 200)) return result;
  if (const int result = verify_highlight_travel(app, "AwjStudio::column-menu-highlight",
          slint::LogicalPosition({330, 250}), slint::LogicalPosition({330, 284})))
    return result;
  const slint::LogicalPosition outside{{30, 200}};
  app->window().dispatch_pointer_press_event(outside, slint::PointerEventButton::Left);
  app->window().dispatch_pointer_release_event(outside, slint::PointerEventButton::Left);
  if (active_popups() != 0) return fail("列菜单不响应外部点击关闭");
  std::string action;
  app->on_queue_menu_action([&](int, const slint::SharedString& name) {
    action = std::string{std::string_view{name}};
  });
  if (const int result = verify_open(false, 40, 35)) return result;
  send_key(app, slint::platform::key_codes::Return);
  if (!action.empty()) return fail("文件右键菜单打开后立即按 Enter 执行了操作");
  if (const int result = verify_highlight_travel(app, "AwjStudio::queue-menu-highlight",
          slint::LogicalPosition({70, 62}), slint::LogicalPosition({70, 102})))
    return result;
  send_key(app, slint::platform::key_codes::DownArrow);
  send_key(app, slint::platform::key_codes::Return);
  if (action != "open-folder") return fail("文件右键菜单无法用方向键选择第一项");
  slint::private_api::testing::mock_elapsed_time(1);
  slint::private_api::testing::mock_elapsed_time(200);
  if (active_popups() != 0) return fail("文件右键菜单执行后未关闭");
  if (app->get_selected_queue_index() != -1) return fail("打开菜单修改了队列详情选择");
  std::printf("queue-menu-animation language=%s result=passed\n", english ? "en" : "zh");
  return 0;
}

// Reproducible public screenshots. Keep personal paths, failure fixtures and user data out of the docs.
int render_documentation_pages(const std::filesystem::path& directory) {
  if (!std::filesystem::create_directory(directory)) return fail("snapshot directory must be fresh");
  struct Photo { const char* name; const char* size; };
  constexpr Photo photos[] = {
      {"Lake_01.heic", "3.8 MiB"}, {"Lake_02.heic", "4.1 MiB"}, {"Bridge.jpg", "5.2 MiB"},
      {"Sunset.jxr", "9.3 MiB"}, {"Campfire.png", "6.4 MiB"}, {"Moonlight.webp", "1.8 MiB"}};
  for (const bool english : {false, true}) {
    for (const bool dark : {false, true}) for (const int page : {1, 0}) {
      auto app = AwjStudio::create();
      if (!slint::select_bundled_translation(english ? "en" : "")) return fail("missing translation");
      app->set_language_index(english ? 1 : 0);
      app->set_theme_index(dark ? 2 : 1);
      app->set_current_version(AWJ_UI_VERSION);
      app->set_selected_page(page);
      app->set_input_mode_index(1);
      const char* folder = english ? "D:\\Photos\\Camping" : "D:\\照片\\湖边露营";
      app->set_input_path(folder);
      app->set_collision_index(1);
      app->set_output_dir(english ? "D:\\Photos\\Share" : "D:\\照片\\分享");
      app->set_template_text("{name}");
      app->set_format_index(3);
      app->set_quality_text("90");
      app->set_color_representation_index(2);
      app->set_queue_format_index(0);
      std::vector<TaskRow> rows;
      for (const auto& photo : photos) {
        rows.push_back(TaskRow{
            .order = slint::SharedString{std::to_string(rows.size() + 1)},
            .filename = photo.name, .folder = folder, .size = photo.size, .output_size = "-",
            .status = english ? "Pending" : "待处理",
            .output = slint::SharedString{std::filesystem::path(photo.name).replace_extension(".avif").string()}});
      }
      app->set_queue_pending_count(static_cast<int>(rows.size()));
      awj::ui::bind_queue_model(*app, std::make_shared<slint::VectorModel<TaskRow>>(std::move(rows)));
      app->window().window_handle().set_const_scale_factor(1.0f);
      const slint::PhysicalSize size{{1200u, page == 1 ? 792u : 1020u}};
      app->window().set_size(size);
      app->show();
      (void)app->window().take_snapshot();
      // The zero-delay startup timer begins the slide on the next frame.
      slint::private_api::testing::mock_elapsed_time(16);
      (void)app->window().take_snapshot();
      slint::private_api::testing::mock_elapsed_time(350);
      const auto pixels = app->window().take_snapshot();
      const auto name = awj::compat::format("{}-{}-{}.ppm", english ? "en" : "zh",
                                            page == 1 ? "queue" : "jpg", dark ? "dark" : "light");
      if (!pixels || !write_snapshot_ppm(directory / name, *pixels)) return fail("snapshot failed");
      app->hide();
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::string_view{argv[1]} == "--docs-snapshots")
    return render_documentation_pages(std::filesystem::path{argv[2]});
  if (argc >= 2 && std::string_view{argv[1]} == "--changelog-only") {
    if (argc != 2) return fail("日志定向回归不接受额外参数");
    slint::testing::init();
    if (const int result = verify_changelog_models()) return result;
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
      for (const int theme : {1, 2}) for (const bool english : {false, true}) {
        if (const int result = verify_changelog_layout(scale, theme, english)) return result;
      }
    }
    return 0;
  }
  if (argc == 2 && std::string_view{argv[1]} == "--stage-timing-only") {
    slint::testing::init();
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
      for (const int theme : {1, 2}) for (const bool english : {false, true}) {
        auto app = AwjStudio::create();
        if (!slint::select_bundled_translation(english ? "en" : ""))
          return fail("阶段计时布局测试无法切换语言");
        app->set_selected_page(1);
        app->set_theme_index(theme);
        app->set_language_index(english ? 1 : 0);
        app->window().window_handle().set_const_scale_factor(scale);
        awj::ui::bind_queue_model(*app, task_rows());
        app->show();
        for (const float width : {747.0f, 1171.0f, 1800.0f}) {
          app->window().set_size(slint::LogicalSize({width, 720.0f}));
          if (const int result = verify_queue_stage_detail(app, width, english))
            return result;
        }
        if (const int result = verify_shell_stage_detail(scale, theme == 2, english))
          return result;
        app->hide();
        std::printf("stage-timing scale=%.2f theme=%d language=%s widths=3 result=passed\n",
                    double(scale), theme, english ? "en" : "zh");
      }
    }
    return 0;
  }
  if (argc >= 2 && std::string_view{argv[1]} == "--queue-options") {
    if (argc != 2) return fail("queue options regression does not accept extra arguments");
    slint::testing::init();
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) for (const int theme : {1, 2}) {
      auto app = AwjStudio::create();
      if (app->get_collision_index() != awj::studio::default_queue_collision_index ||
          queue_session_switches(app) != std::array<bool, 6>{})
        return fail("队列默认值错误：默认追加序号，六项会话开关默认关闭");
      app->set_theme_index(theme);
      app->window().window_handle().set_const_scale_factor(scale);
      slint::cbindgen_private::slint_testing_use_native_popup(&app->window().window_handle(), false);
      app->show();
      if (const int result = verify_queue_option_layout(app)) return result;
      if (const int result = verify_queue_session_switches(app)) return result;
      if (const int result = verify_queue_collision_choices(app)) return result;
      if (const int result = verify_queue_pointer_dispatch(app)) return result;
      app->hide();
      std::printf("queue-options scale=%.2f theme=%d languages=zh,en timestamp-layouts=2 widths=5 result=passed\n",
                  double(scale), theme);
    }
    return 0;
  }
  if (argc == 2 && std::string_view{argv[1]} == "--memory-budget-unlock") return verify_memory_budget_unlock();
  if (argc == 2 && std::string_view{argv[1]} == "--parameter-hints") return verify_parameter_hint_policy();
  if (argc == 2 && std::string_view{argv[1]} == "--fixed-size-inputs") return verify_fixed_size_inputs();
  if (const int result = verify_native_file_payload(); result != 0) return result;
  if (const int result = verify_shared_string_clearing(); result != 0) {
    return result;
  }
  if (argc >= 2 && std::string_view{argv[1]} == "--queue-menu-animation") {
    if (argc != 2) return fail("菜单动画回归不接受额外参数");
    slint::testing::init();
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
      for (const int theme : {1, 2}) {
        for (const bool english : {false, true}) {
          slint::select_bundled_translation(english ? "en" : "");
          auto app = AwjStudio::create();
          app->set_current_version(AWJ_UI_VERSION);
          app->set_theme_index(theme);
          app->set_language_index(english ? 1 : 0);
          app->window().window_handle().set_const_scale_factor(scale);
          app->show();
          if (const int result = verify_page_entrance(app)) return result;
          if (const int result = verify_queue_menu_animation(app, english)) return result;
          app->hide();
          std::printf("queue-menu-animation scale=%.2f theme=%d result=passed\n", double(scale), theme);
        }
      }
    }
    return 0;
  }
  if (argc >= 2 && std::string_view{argv[1]} == "--queue-column-regression") {
    if (argc != 2) return fail("队列列宽回归不接受额外参数");
    slint::testing::init();
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
      auto app = AwjStudio::create();
      app->set_current_version(AWJ_UI_VERSION);
      app->window().window_handle().set_const_scale_factor(scale);
      app->show();
      if (const int result = verify_queue_column_resize(app); result != 0) return result;
      app->hide();
      std::printf("queue-columns scale=%.2f result=passed\n", double(scale));
    }
    return 0;
  }
  if (argc >= 2 && std::string_view{argv[1]} == "--queue-separator-snapshots") {
    if (argc != 4) return fail("分隔线像素回归需要输出目录和缩放参数");
    return verify_queue_separator_snapshots(std::filesystem::path{argv[2]}, std::stof(argv[3]));
  }
  if (argc >= 2 && std::string_view{argv[1]} == "--menu-rendering-snapshots") {
    if (argc != 4) return fail("菜单像素回归需要输出目录和缩放参数");
    return verify_menu_rendering_snapshots(std::filesystem::path{argv[2]}, std::stof(argv[3]));
  }
  if (argc == 4 && std::string_view{argv[1]} == "--font-rendering-snapshots") {
    return verify_font_rendering_snapshots(std::filesystem::path{argv[2]}, std::stof(argv[3]));
  }
  if ((argc == 2 || argc == 3) &&
      (std::string_view{argv[1]} == "--resize-window" ||
       std::string_view{argv[1]} == "--dpi-window" ||
       std::string_view{argv[1]} == "--dpi-physical-window")) {
    const bool dpi_fixture = std::string_view{argv[1]} != "--resize-window";
    bool saw_wgpu = false;
    [[maybe_unused]] bool notifier_supported = false;
    auto app = AwjStudio::create();
    if (dpi_fixture) {
      notifier_supported = !app->window().set_rendering_notifier(
          [&](slint::RenderingState, slint::GraphicsAPI api) {
            saw_wgpu = saw_wgpu || api == slint::GraphicsAPI::Inaccessible;
          });
      if (std::string_view{argv[1]} == "--dpi-physical-window")
        app->window().set_size(slint::PhysicalSize{{1500, 960}});
      else
        app->window().set_size(slint::LogicalSize{{1000.0f, 640.0f}});
    }
    app->set_theme_index(argc == 3 ? std::stoi(argv[2]) : 1);
    std::string text;
    for (int line = 0; line < 48; ++line) text += "窗口缩放测试 / Native resize rendering check.\n";
    std::vector<UpdateHistoryRow> history(12, *update_history_rows()->row_data(0));
    for (auto& row : history) row.changelog_zh_cn = row.changelog_en = slint::SharedString{text};
    app->set_update_history(std::make_shared<slint::VectorModel<UpdateHistoryRow>>(std::move(history)));
    app->set_selected_page(4);
    app->set_show_update_changelog(true);
    bool invalid_frame = false;
    bool reported_window = false;
#ifdef _WIN32
    int stale_dpi_frames = 0;
#endif
    slint::Timer frames;
    frames.start(slint::TimerMode::Repeated, std::chrono::milliseconds{200}, [&] {
#ifdef _WIN32
      if (!reported_window && app->window().win32_hwnd()) {
        std::printf("resize-window,%p\n", static_cast<void*>(app->window().win32_hwnd()));
        reported_window = true;
      }
      if (app->window().win32_hwnd() && IsIconic(app->window().win32_hwnd())) return;
#endif
      const auto size = app->window().size();
      if (size.width == 0 || size.height == 0) return;
#ifdef _WIN32
      if (dpi_fixture) {
        const auto hwnd = app->window().win32_hwnd();
        RECT client{};
        const auto dpi = GetDpiForWindow(hwnd);
        const double scale = app->window().scale_factor();
        const bool native_valid = GetClientRect(hwnd, &client) != FALSE && dpi != 0;
        const bool consistent = native_valid && std::isfinite(scale) && scale > 0 &&
            std::fabs(scale - static_cast<double>(dpi) / 96.0) < 0.001 &&
            client.right - client.left == static_cast<LONG>(size.width) &&
            client.bottom - client.top == static_cast<LONG>(size.height);
        std::printf("dpi-frame,%llu,%.6f,%u,%u,%u,%ld,%ld,%d,%d,%s\n",
                    static_cast<unsigned long long>(GetTickCount64()), scale, dpi,
                    size.width, size.height, client.right - client.left,
                    client.bottom - client.top, saw_wgpu, notifier_supported,
                    consistent ? "consistent" : "pending");
        std::fflush(stdout);
        if (!consistent) {
          if (++stale_dpi_frames >= 10) {
            invalid_frame = true;
            slint::quit_event_loop();
          }
          return;
        }
        stale_dpi_frames = 0;
      }
#endif
      const auto snapshot = app->window().take_snapshot();
      const auto current_size = app->window().size();
      if (size.width != current_size.width || size.height != current_size.height) return;
      if (!snapshot || snapshot->width() != size.width || snapshot->height() != size.height) {
        invalid_frame = true;
        slint::quit_event_loop();
        return;
      }
      const bool dark = app->get_theme_index() == 2;
      const auto matches = [&](int x, int y, bool panel) {
        const auto pixel = snapshot->begin()[y * size.width + x];
        return panel ? pixel.r == (dark ? 40 : 255) && pixel.g == pixel.r && pixel.b == pixel.r
                     : pixel.r == (dark ? 36 : 238) && pixel.g == (dark ? 36 : 244) && pixel.b == (dark ? 36 : 251);
      };
      const int padding_x = static_cast<int>(169 * app->window().scale_factor());
      if (!matches(4, size.height - 10, false) ||
          !matches(size.width - 2, size.height / 2, true) ||
          !matches(padding_x, size.height - 2, true)) {
        invalid_frame = true;
        slint::quit_event_loop();
      }
      std::printf("resize-frame,%u,%u,%s\n", size.width, size.height, invalid_frame ? "fail" : "pass");
      std::fflush(stdout);
    });
    app->window().on_close_requested([] {
      slint::quit_event_loop();
      return slint::CloseRequestResponse::HideWindow;
    });
    slint::Timer timeout;
    timeout.start(slint::TimerMode::SingleShot,
                  std::chrono::seconds{dpi_fixture ? 90 : 30}, [&] {
      app->hide();
      slint::quit_event_loop();
    });
    app->show();
    slint::run_event_loop();
    return invalid_frame ? fail("native resize produced an outdated size or edge") : 0;
  }
  if (argc == 2 && (std::string_view{argv[1]} == "--renderer-smoke" ||
                    std::string_view{argv[1]} == "--font-stress")) {
    const bool fonts = std::string_view{argv[1]} == "--font-stress";
    const int total_ticks = fonts ? 205 : 10;
#ifdef _WIN32
    const std::array<const char*, 3> families{"Arial", "Microsoft YaHei", "Consolas"};
#else
    const std::array<const char*, 3> families{"DejaVu Sans", "DejaVu Serif", "HarmonyOS Sans SC"};
#endif
    auto app = AwjStudio::create();
    if (const int result = verify_runtime_images(); result != 0) return result;
    awj::ui::bind_queue_model(*app, task_rows());
    app->show();
    int tick = 0;
    slint::Timer timer;
    timer.start(slint::TimerMode::Repeated, std::chrono::milliseconds{150}, [&] {
      if (tick == total_ticks) {
        app->hide();
        slint::quit_event_loop();
        return;
      }
      if (fonts) {
        if (tick < 200) app->set_ui_font_family(families[tick % families.size()]);
        if (tick == 200) {
          app->set_ui_font_family(slint::SharedString{});
          awj::ui::bind_queue_model(*app, std::make_shared<slint::VectorModel<TaskRow>>());
        }
        if (tick % 20 == 0 || tick == 204) {
          std::printf("font-stress cycle=%d\n", tick);
          std::fflush(stdout);
        }
      }
      const int language = (tick / 5) % 2;
      slint::select_bundled_translation(language ? "en" : "");
      app->set_language_index(language);
      app->set_selected_page(tick++ % 5);
    });
    slint::run_event_loop();
    timer.stop();
    return tick == total_ticks ? 0 : fail("renderer smoke exited before all pages were visited");
  }
  if (argc == 2 && std::string_view{argv[1]} == "--queue-stress") {
    slint::testing::init();
    auto app = AwjStudio::create();
    app->show();
    for (const std::size_t count : {1000u, 10000u, 100000u}) {
      std::vector<TaskRow> data;
      data.reserve(count);
      for (std::size_t i = 0; i < count; ++i) {
        auto row = *task_rows()->row_data(i % 2);
        row.order = slint::SharedString{std::to_string(i + 1)};
        data.push_back(std::move(row));
      }
      auto rows = std::make_shared<slint::VectorModel<TaskRow>>(std::move(data));
      std::weak_ptr<slint::Model<TaskRow>> lifetime = rows;
      awj::ui::bind_queue_model(*app, rows);
      app->set_queue_failed_count(static_cast<int>(count / 2));
      app->set_queue_success_count(static_cast<int>(count / 2));
      app->set_queue_failed_only(true);
      if (app->get_failed_task_rows()->row_count() != count / 2 ||
          app->invoke_failed_row_source_index(static_cast<int>(count / 2 - 1)) != static_cast<int>(count - 2)) {
        return fail("large queue filter/source mapping is incorrect");
      }
      const auto started = std::chrono::steady_clock::now();
      for (std::size_t i = 0; i < count; i += 2) {
        auto row = *rows->row_data(i);
        row.state = 2;
        awj::ui::replace_queue_row(*app, rows, i, std::move(row));
      }
      const auto elapsed = std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - started).count();
      if (app->get_failed_task_rows()->row_count() || app->get_queue_failed_count() ||
          app->get_queue_success_count() != static_cast<int>(count)) {
        return fail("large queue final events or counters were lost");
      }
      for (int cycle = 0; cycle < 30; ++cycle) {
        for (int page : {0, 1, 2, 3, 4}) {
          app->set_selected_page(page);
          slint::private_api::testing::mock_elapsed_time(250);
        }
      }
      awj::ui::bind_queue_model(*app, std::make_shared<slint::VectorModel<TaskRow>>());
      rows.reset();
      if (!lifetime.expired()) return fail("clearing the queue retained its old model");
      std::printf("queue-stress rows=%zu events=%zu elapsed_ms=%.3f pages=150 released=true\n",
                  count, count / 2, elapsed);
    }
    app->hide();
    return 0;
  }
  if ((argc >= 3 && argc <= 5) && std::string_view{argv[1]} == "--memory-policy-snapshots") {
    return verify_memory_policy_native_snapshots(std::filesystem::path{argv[2]},
        argc >= 4 ? std::stof(argv[3]) : 1.0f, argc == 5 ? std::stof(argv[4]) : 1220.0f);
  }
  if ((argc >= 3 && argc <= 5) && (std::string_view{argv[1]} == "--snapshots" ||
                                 std::string_view{argv[1]} == "--scroll-snapshots" ||
                                 std::string_view{argv[1]} == "--menu-snapshots" ||
                                 std::string_view{argv[1]} == "--menu-operation-snapshots")) {
    const bool menu_operations = std::string_view{argv[1]} == "--menu-operation-snapshots";
    const bool scrolling = std::string_view{argv[1]} == "--scroll-snapshots";
    const bool menu_only = menu_operations || std::string_view{argv[1]} == "--menu-snapshots";
    const std::filesystem::path directory{argv[2]};
    if (!std::filesystem::create_directory(directory)) return fail("snapshot directory must be fresh");
    auto app = AwjStudio::create();
    const float scale = argc >= 4 ? std::stof(argv[3]) : 1.0f;
    if (scale != 1 && scale != 1.25f && scale != 1.5f && scale != 2)
      return fail("snapshot scale must be 1, 1.25, 1.5, or 2");
    app->window().window_handle().set_const_scale_factor(scale);
    app->set_current_version(AWJ_UI_VERSION);
    app->set_update_history(update_history_rows());
    if (scrolling) {
      std::vector<UpdateHistoryRow> history(64, *update_history_rows()->row_data(0));
      app->set_update_history(std::make_shared<slint::VectorModel<UpdateHistoryRow>>(std::move(history)));
    }
    app->set_only_show_changelog_after_update(true);
    app->set_show_update_changelog(true);
    app->set_update_status("已是最新版 / Already up to date — long status text for ellipsis");
    awj::ui::bind_queue_model(*app, task_rows());
    app->set_queue_failed_count(1);
    app->set_queue_success_count(1);
    app->show();
    for (const int language : {0, 1}) {
      slint::select_bundled_translation(language ? "en" : "");
      app->set_language_index(language);
      for (const int theme : {1, 2}) {
        app->set_theme_index(theme);
        for (const int page : (menu_only ? std::vector{0}
                                    : scrolling ? std::vector{0, 2, 4} : std::vector{0, 1, 2, 4})) {
          app->set_selected_page(page);
          app->set_parameter_preset_index(menu_only ? 1 : 0);
          app->set_selected_queue_index(page == 1 ? 0 : -1);
          const slint::PhysicalSize size{{static_cast<std::uint32_t>(std::lround((argc == 5 ? std::stof(argv[4]) : menu_only ? 900 : 1171) * scale)),
                                         static_cast<std::uint32_t>(std::lround((page == 1 ? 827 : scrolling ? 560 : 2000) * scale))}};
          app->window().set_size(size);
          for (int format = 0; format < (menu_operations ? 3 : scrolling || page == 1 || page == 2 || page == 4 || menu_only ? 1 : 5); ++format) {
            app->set_format_index(menu_operations ? 0 : format);
            app->set_menu_format_index(menu_operations ? 0 : format);
            if (page == 0 && !menu_only) {
              // The standalone Slint fixture has no Studio controller to populate the format defaults.
              constexpr std::array quality{"70", "95", "85", "90", "100"};
              constexpr std::array speed{"5", "4", "6", "", ""};
              app->set_quality_text(quality[format]);
              app->set_speed_text(speed[format]);
            }
            app->set_menu_operation_active(menu_operations && format != 0);
            app->set_menu_elevation_required(menu_operations && format == 2);
            for (int stage = 0; stage < (scrolling ? 3 : 1); ++stage) {
              if (stage > 0) app->window().dispatch_pointer_scroll_event(
                  slint::LogicalPosition({static_cast<float>(size.width / scale - 30), 300}),
                  0, stage == 1 ? -220 : -100000);
              (void)app->window().take_snapshot();
              if (scrolling) {
                std::this_thread::sleep_for(std::chrono::milliseconds{250});
                slint::platform::update_timers_and_animations();
              } else {
                slint::private_api::testing::mock_elapsed_time(250);
              }
              const auto snapshot = app->window().take_snapshot();
              if (!snapshot) return fail("Slint renderer could not produce a snapshot");
              if (snapshot->width() != size.width || snapshot->height() != size.height ||
                  std::fabs(app->window().scale_factor() - scale) > 0.001f)
                return fail("snapshot did not use the requested pixel size and scale");
              const auto name = awj::compat::format("lang{}-theme{}-page{}-format{}", language, theme, page, format) +
                  (scrolling ? awj::compat::format("-scroll{}.ppm", stage) : ".ppm");
              if (!write_snapshot_ppm(directory / name, *snapshot))
                return fail("could not write the renderer snapshot");
            }
          }
        }
      }
    }
    app->hide();
    return 0;
  }
  slint::testing::init();
  if (const int result = verify_runtime_images(); result != 0) return result;
  // 指针和弹出窗口回归使用 testing-only hooks，不能放进真实 renderer 分支。
  if (const int result = verify_font_hover_stability(); result != 0) return result;
  {
    auto focus = awj_focus_test::FocusReentrancy::create();
    focus->show();
    for (int i = 0; i < 100; ++i) {
      focus->window().dispatch_window_active_changed_event(true);
      focus->invoke_prepare();
      focus->window().dispatch_window_active_changed_event(false);
      if (focus->get_transitions() != i + 1) return fail("focus reentrancy regression did not exercise its callback");
    }
    focus->hide();
  }
  // Slint 的 const scale setter 只接受首次设置，各比例必须使用新窗口。
  for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
    auto app = AwjStudio::create();
    if (app->get_speed_text() != "5" || app->get_menu_speed_text() != "5")
      return fail("initial AVIF speed is not 5");
    app->show();
    const int result = run_scale(app, scale);
    app->hide();
    if (result != 0) return result;
  }
  return 0;
}
