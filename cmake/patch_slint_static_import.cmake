# Slint 1.19.1 / 5d235f5fbf237c74d18c1c6af4dd1821fe46acd0 only.
# Optional AWJ_WINIT_SOURCE_DIR selects an already-patched, project-owned winit
# 0.30.13. Omit it for the existing Slint-only contract; never run cargo update.
if(NOT DEFINED SOURCE_DIR OR SOURCE_DIR STREQUAL "")
    message(FATAL_ERROR "SOURCE_DIR is required.")
endif()
file(REAL_PATH "${SOURCE_DIR}" SOURCE_DIR)
set(_awj_files api/cpp/Cargo.toml api/cpp/include/private/slint_config.h internal/core/window.rs
    internal/backends/winit/winitwindowadapter.rs internal/backends/winit/event_loop.rs
    api/cpp/include/private/slint_models.h internal/renderers/femtovg/itemrenderer.rs
    internal/backends/winit/frame_throttle.rs internal/common/enums.rs
    internal/compiler/widgets/fluent/scrollview.slint internal/renderers/skia/wgpu_30_surface.rs)
set(_awj_hashes
    d3f4f27d73510611377c14a48a55a55b4180c9f5a95d83ec5bfbcfcdcac79589
    db1b1ef7ba9ddc870883772adb0f5ae9cffa2a8e14318a8de51f243ae18c1019
    9504c41d2602bf65a28ff2e4981140f550255e3817dc0706b4f0ca91bec3e09d
    8b8d28f8136d6be5e2e9a76ef205c0202587cb5239f3cbde2212936ab52a605b
    1572e2d7d8905a325710caa7b750120565d89460f1e0b68485e006876a98689a
    9f51fa1a0cd6d81ff4eaf4169df60aa42fdc8480595c7166ee5271a1ce596b2f
    54d0f013c5d3ee78f0a4450f433234bf249ffdce90ad66f4dbfad3e5aa92556e
    11f4fab3b40a815756703c79d8aa71631fd39dcee936c0dec53d46f6b8199138
    71653cca7cff320be1a45fed5d7084fdaf2a2f70a4b0c176dcb81ece90103bab
    889bee7c9515b543a4f53b4f8d029858af679130caab3193b66e197bbdcbe44c
    d8ac05716df5daab7c07445a578be52f43dd717e3a3760599f3d8d73047ffdd3)
foreach(_awj_file IN LISTS _awj_files)
    file(READ "${SOURCE_DIR}/${_awj_file}" _awj_text)
    string(REPLACE "\r\n" "\n" _awj_text "${_awj_text}")
    set("_awj_input_${_awj_file}" "${_awj_text}")
    set("_awj_base_${_awj_file}" "${_awj_text}")
    set("_awj_work_${_awj_file}" "${_awj_text}")
endforeach()

# Stage changes in memory. Reverse recognized replacements to verify the entire
# pristine file, not just a marker. No writes occur until every file passes.
function(awj_slint_replace relative before after)
    set(content "${_awj_work_${relative}}")
    string(FIND "${content}" "${after}" applied)
    if(NOT applied EQUAL -1)
        set(anchor "${after}")
        string(REPLACE "${after}" "${before}" base "${_awj_base_${relative}}")
        set("_awj_base_${relative}" "${base}" PARENT_SCOPE)
    else()
        set(anchor "${before}")
    endif()
    string(FIND "${content}" "${anchor}" position)
    string(REPLACE "${anchor}" "" stripped "${content}")
    string(LENGTH "${content}" length)
    string(LENGTH "${stripped}" stripped_length)
    string(LENGTH "${anchor}" anchor_length)
    math(EXPR removed "${length} - ${stripped_length}")
    if(position EQUAL -1 OR NOT removed EQUAL anchor_length)
        message(FATAL_ERROR "Slint 1.19.1 patch anchor missing or duplicated in ${relative}")
    endif()
    string(REPLACE "${anchor}" "${after}" content "${content}")
    set("_awj_work_${relative}" "${content}" PARENT_SCOPE)
endfunction()

set(frame_throttle internal/backends/winit/frame_throttle.rs)
awj_slint_replace(${frame_throttle}
    "use std::rc::{Rc, Weak};"
    "use std::cell::{Cell, RefCell};\nuse std::collections::BTreeMap;\nuse std::rc::{Rc, Weak};\nuse std::time::{Duration, Instant};\nuse winit::monitor::MonitorHandle;")

awj_slint_replace(${frame_throttle}
    "pub trait FrameThrottle {\n    fn request_throttled_redraw(&self, winit_window: &winit::window::Window);\n}"
    "pub trait FrameThrottle {\n    fn request_throttled_redraw(&self, winit_window: &winit::window::Window);\n    fn window_monitor_may_have_changed(&self, _window: &winit::window::Window) {}\n}")
awj_slint_replace(${frame_throttle}
    "    timer: Rc<Timer>,\n}"
    "    timer: Rc<Timer>,\n    clock: Rc<Cell<FrameClock>>,\n}")
awj_slint_replace(${frame_throttle}
    "        Box::new(Self { window_adapter, timer: Rc::new(Timer::default()) })"
    "        Box::new(Self {\n            window_adapter,\n            timer: Rc::new(Timer::default()),\n            clock: Rc::new(Cell::new(FrameClock::new(60_000))),\n        })")
awj_slint_replace(${frame_throttle} [=[impl FrameThrottle for TimerBasedFrameThrottle {
    fn request_throttled_redraw(&self, winit_window: &winit::window::Window) {
        if self.timer.running() {
            return;
        }
        winit_window.request_redraw();
        let refresh_interval_millihertz = winit_window
            .current_monitor()
            .and_then(|monitor| monitor.refresh_rate_millihertz())
            .filter(|&millihertz| millihertz != 0)
            .unwrap_or(60000) as u64;
        let window_adapter = self.window_adapter.clone();
        let timer = Rc::downgrade(&self.timer);
        let interval =
            std::time::Duration::from_millis((1000 * 1000) / refresh_interval_millihertz);
        self.timer.start(TimerMode::Repeated, interval, move || {
            let Some(adapter) = window_adapter.upgrade() else { return };
            if adapter.pending_redraw()
                && adapter.visibility() != WindowVisibility::Hidden
                && !adapter.is_minimized_on_screen()
                && let Some(winit_window) = adapter.winit_window()
            {
                winit_window.request_redraw();
            } else {
                // Showing a hidden window draws it.
                // Windows sends no WM_PAINT to a minimized window, and repaints it on restore.
                adapter.cancel_pending_redraw();
                if let Some(timer) = timer.upgrade() {
                    timer.stop();
                }
            }
        });
    }
}]=] [=[#[derive(Clone, Copy)]
struct FrameClock {
    epoch: Instant,
    period_ns: u64,
    display_generation: u64,
}

thread_local! {
    static DISPLAY_GENERATION: Cell<u64> = const { Cell::new(0) };
    static MONITOR_CLOCKS: RefCell<BTreeMap<MonitorHandle, FrameClock>> = const { RefCell::new(BTreeMap::new()) };
}

#[cfg(target_os = "windows")]
pub(crate) fn display_configuration_changed() {
    DISPLAY_GENERATION.with(|generation| generation.set(generation.get().wrapping_add(1)));
    MONITOR_CLOCKS.with(|clocks| clocks.borrow_mut().clear());
}

impl FrameClock {
    fn new(millihertz: u32) -> Self {
        Self {
            epoch: Instant::now(),
            period_ns: 1_000_000_000_000 / u64::from(millihertz),
            display_generation: DISPLAY_GENERATION.with(Cell::get),
        }
    }

    fn for_window(window: &winit::window::Window) -> Self {
        let Some(monitor) = window.current_monitor() else { return Self::new(60_000) };
        if let Some(clock) = MONITOR_CLOCKS.with(|clocks| clocks.borrow().get(&monitor).copied()) {
            return clock;
        }
        // A temporary failure to query the mode must not pin this display to 60 Hz.
        let Some(rate) = monitor.refresh_rate_millihertz().filter(|&rate| rate > 1_000) else {
            return Self::new(60_000);
        };
        let clock = Self::new(rate);
        MONITOR_CLOCKS.with(|clocks| clocks.borrow_mut().insert(monitor, clock));
        clock
    }

    fn until_next_frame(self) -> Duration {
        // Late wakeups skip elapsed slots instead of shifting the subsequent frames.
        let elapsed_in_slot = self.epoch.elapsed().as_nanos() % u128::from(self.period_ns);
        Duration::from_nanos(self.period_ns - elapsed_in_slot as u64)
    }
}

impl TimerBasedFrameThrottle {
    fn arm(timer: &Rc<Timer>, window_adapter: Weak<WinitWindowAdapter>, clock: Rc<Cell<FrameClock>>) {
        let weak_timer = Rc::downgrade(timer);
        timer.start(TimerMode::SingleShot, clock.get().until_next_frame(), move || {
            let Some(adapter) = window_adapter.upgrade() else { return };
            if adapter.pending_redraw()
                && adapter.visibility() != WindowVisibility::Hidden
                && !adapter.is_minimized_on_screen()
                && let Some(window) = adapter.winit_window()
                && let Some(timer) = weak_timer.upgrade()
            {
                if clock.get().display_generation != DISPLAY_GENERATION.with(Cell::get) {
                    clock.set(FrameClock::for_window(&window));
                }
                Self::arm(&timer, window_adapter.clone(), clock.clone());
                window.request_redraw();
            } else {
                adapter.cancel_pending_redraw();
            }
        });
    }
}

impl FrameThrottle for TimerBasedFrameThrottle {
    fn request_throttled_redraw(&self, winit_window: &winit::window::Window) {
        if !self.timer.running() {
            self.clock.set(FrameClock::for_window(winit_window));
            Self::arm(&self.timer, self.window_adapter.clone(), self.clock.clone());
            winit_window.request_redraw();
        }
    }

    fn window_monitor_may_have_changed(&self, window: &winit::window::Window) {
        self.clock.set(FrameClock::for_window(window));
    }
}]=])

set(skia_wgpu internal/renderers/skia/wgpu_30_surface.rs)
awj_slint_replace(${skia_wgpu}
    [=[        surface_config.present_mode = wgpu::PresentMode::AutoVsync;

        let error_scope = device.push_error_scope(wgpu::ErrorFilter::Validation);]=]
    [=[        surface_config.present_mode = wgpu::PresentMode::AutoVsync;
        // DXGI's VRR path requires sync interval zero. Keep FIFO as the default.
        #[cfg(target_os = "windows")]
        if adapter.get_info().backend == wgpu::Backend::Dx12 {
            if matches!(std::env::var("AWJ_DX12_VRR").as_deref(), Ok("1"))
                && swapchain_capabilities.present_modes.contains(&wgpu::PresentMode::Immediate)
            {
                surface_config.present_mode = wgpu::PresentMode::Immediate;
            } else {
                // DX12 allocates one more swapchain buffer than this frame limit.
                surface_config.desired_maximum_frame_latency = 1;
            }
        }

        let error_scope = device.push_error_scope(wgpu::ErrorFilter::Validation);]=])
awj_slint_replace(${skia_wgpu}
    [=[    fn name(&self) -> &'static str {
        if self.surface.is_some() { "wgpu" } else { "wgpu-texture" }
    }]=]
    [=[    fn name(&self) -> &'static str {
        if self.surface.is_none() {
            return "wgpu-texture";
        }

        match self.wgpu.adapter.get_info().backend {
            wgpu::Backend::Dx12 if self.surface_config.borrow().as_ref()
                .is_some_and(|config| config.present_mode == wgpu::PresentMode::Immediate) =>
            {
                "wgpu/DX12 VRR"
            }
            wgpu::Backend::Dx12 => "wgpu/DX12",
            wgpu::Backend::Vulkan => "wgpu/Vulkan",
            wgpu::Backend::Metal => "wgpu/Metal",
            _ => "wgpu",
        }
    }
]=])
# SoftComboBox handles the visual exit, including a click outside its native popup.
awj_slint_replace(internal/common/enums.rs [=[                /// Does not close the `PopupWindow` automatically when user clicks.
                NoAutoClose,]=] [=[                /// Does not close the `PopupWindow` automatically when user clicks.
                NoAutoClose,

                /// Clears is-open on dismissal so the component can animate before calling close().
                AnimatedCloseOnClickOutside,]=])
awj_slint_replace(internal/core/window.rs
    "\n    is_open_setter: Box<dyn Fn(bool)>,\n"
    "\n    is_open_setter: Rc<dyn Fn(bool)>,\n")
awj_slint_replace(internal/core/window.rs
    "            is_open_setter,\n            properties_tracker,"
    "            is_open_setter: Rc::from(is_open_setter),\n            properties_tracker,")
awj_slint_replace(internal/core/window.rs
    "                PopupClosePolicy::CloseOnClickOutside => !mouse_inside_popup() && pressed_event,"
    "                PopupClosePolicy::CloseOnClickOutside\n                | PopupClosePolicy::AnimatedCloseOnClickOutside => !mouse_inside_popup() && pressed_event,")
awj_slint_replace(internal/core/window.rs
    "            WindowInner::from_pub(parent_adapter.window()).close_popup(popup_id);"
    "            WindowInner::from_pub(parent_adapter.window()).dismiss_popup(popup_id);")
awj_slint_replace(internal/core/window.rs [=[            let close_on_escape = if let Some(popup) = window.active_popups.borrow().last() {
                popup.close_policy == PopupClosePolicy::CloseOnClick
                    || popup.close_policy == PopupClosePolicy::CloseOnClickOutside
            } else {
                false
            };

            if close_on_escape {
                window.close_top_popup();
            }]=] [=[            let popup_to_dismiss = window.active_popups.borrow().last()
                .filter(|popup| popup.close_policy != PopupClosePolicy::NoAutoClose)
                .map(|popup| popup.popup_id);
            if let Some(popup_id) = popup_to_dismiss {
                window.dismiss_popup(popup_id);
            }]=])
awj_slint_replace(internal/core/window.rs [=[    /// Removes the popup matching the given ID.]=] [=[    fn dismiss_popup(&self, popup_id: NonZeroU32) {
        let close_signal = self.active_popups.borrow().iter().find(|popup| {
            popup.popup_id == popup_id
                && popup.close_policy == PopupClosePolicy::AnimatedCloseOnClickOutside
        }).map(|popup| popup.is_open_setter.clone());
        if let Some(signal) = close_signal {
            signal(false);
        } else {
            self.close_popup(popup_id);
        }
    }

    /// Removes the popup matching the given ID.]=])

set(fluent_scrollview internal/compiler/widgets/fluent/scrollview.slint)
awj_slint_replace(${fluent_scrollview}
    "    property <length> track-size:"
    [=[    out property <bool> interacting: touch-area.has-hover || touch-area.pressed
        || up-scroll-button.has-hover || down-scroll-button.has-hover
        || up-scroll-button.pressed || down-scroll-button.pressed;
    property <length> track-size:]=])
awj_slint_replace(${fluent_scrollview}
    "    in property <ScrollBarPolicy> vertical-scrollbar-policy <=> vertical-bar.policy;"
    "    out property <bool> vertical-scrollbar-active: vertical-bar.visible && vertical-bar.interacting;\n    in property <ScrollBarPolicy> vertical-scrollbar-policy <=> vertical-bar.policy;")
awj_slint_replace(${fluent_scrollview}
    "            root.value = min(0px, root.value + root.step-size);"
    "            root.value = min(0px, root.value + root.step-size);\n            root.scrolled();")
awj_slint_replace(${fluent_scrollview}
    "            root.value = max(-root.maximum, root.value - root.step-size);"
    "            root.value = max(-root.maximum, root.value - root.step-size);\n            root.scrolled();")
awj_slint_replace(internal/compiler/widgets/fluent/scrollview.slint [=[        scroll-event(event) => {
            if (root.horizontal && event.delta-x != 0) {
                root.value = max(-root.maximum, min(0px, root.value + event.delta-x));
                return accept;
            } else if (!root.horizontal && event.delta-y != 0) {
                root.value = max(-root.maximum, min(0px, root.value + event.delta-y));
                return accept;
            }
            reject
        }]=] [=[        // Let Flickable apply wheel motion even when the pointer is over the scrollbar.
        scroll-event => { return reject; }]=])

# Native rendering tests use notifier callbacks without importing WGPU handles in C++.
awj_slint_replace(api/cpp/Cargo.toml
    "testing = [\"dep:i-slint-backend-testing\"]"
    "testing = [\"dep:i-slint-backend-testing\", \"i-slint-backend-selector/unstable-wgpu-30\"]")
awj_slint_replace(api/cpp/include/private/slint_config.h
    "#    if defined(_MSC_VER)"
    "#    if defined(SLINT_STATIC)\n#        define SLINT_DLL_IMPORT\n#    elif defined(_MSC_VER)")

# Release the RefCell borrow before callbacks that can synchronously change focus.
awj_slint_replace(internal/core/window.rs
    "        if let Some(focus_item) = self.focus_item.borrow().upgrade() {\n            focus_item.borrow().as_ref().focus_event(&event, &self.window_adapter(), &focus_item);"
    "        // AWJ_SLINT_FOCUS_REENTRANCY_FIX\n        let focus_item = self.focus_item.borrow().upgrade();\n        if let Some(focus_item) = focus_item {\n            focus_item.borrow().as_ref().focus_event(&event, &self.window_adapter(), &focus_item);")

# Winit still reports one DroppedFile per path. Batch per window and event turn;
# preserve PathBuf bytes, including non-UTF-8 Unix paths and embedded newlines.
set(adapter internal/backends/winit/winitwindowadapter.rs)
awj_slint_replace(${adapter}
    "        GetClientRect, GetWindowThreadProcessId, WM_ERASEBKGND, WM_NCDESTROY,"
    "        GetClientRect, GetWindowThreadProcessId, WM_DISPLAYCHANGE, WM_ERASEBKGND, WM_NCDESTROY,")
awj_slint_replace(${adapter}
    "            // SAFETY: forwards the message unchanged.\n            _ => unsafe { DefSubclassProc(hwnd, msg, wparam, lparam) },"
    "            WM_DISPLAYCHANGE => {\n                crate::frame_throttle::display_configuration_changed();\n                // SAFETY: forwards the original notification to winit.\n                unsafe { DefSubclassProc(hwnd, msg, wparam, lparam) }\n            }\n            // SAFETY: forwards the message unchanged.\n            _ => unsafe { DefSubclassProc(hwnd, msg, wparam, lparam) },")

awj_slint_replace(${adapter}
    "        match event {\n            WinitWindowEvent::RedrawRequested => self.draw()?,"
    "        if matches!(event, WinitWindowEvent::Moved(_) | WinitWindowEvent::Resized(_) | WinitWindowEvent::ScaleFactorChanged { .. } | WinitWindowEvent::Focused(true))\n            && let WinitWindowOrNone::HasWindow { frame_throttle, .. } = &*self.winit_window_or_none.borrow()\n        {\n            frame_throttle.window_monitor_may_have_changed(winit_window);\n        }\n\n        match event {\n            WinitWindowEvent::RedrawRequested => self.draw()?,")
awj_slint_replace(${adapter}
    "    cursor_pos: Cell<LogicalPoint>,"
    "    cursor_pos: Cell<LogicalPoint>,\n    pending_native_file_drops: RefCell<Vec<std::path::PathBuf>>,")
awj_slint_replace(${adapter}
    "            cursor_pos: Default::default(),"
    "            cursor_pos: Default::default(),\n            pending_native_file_drops: Default::default(),")
# External Windows resizers can change the native client area before queued
# resize events reach Slint. Render the current size and present each resize
# without waiting for the animation frame timer.
awj_slint_replace(${adapter}
    "            if self.pending_resize_event_after_show.take() {"
    [=[            // AWJ_WINDOWS_RESIZE_SYNC
            if self.pending_resize_event_after_show.take()
                || (cfg!(target_os = "windows")
                    && physical_size_to_slint(&winit_window.surface_size()) != self.size.get())
            {]=])
awj_slint_replace(${adapter}
    "                resized?;\n            }\n            WinitWindowEvent::CloseRequested => {"
    [=[                resized?;
                #[cfg(target_os = "windows")]
                if size.width > 0 && size.height > 0 {
                    self.draw()?; // AWJ_WINDOWS_RESIZE_SYNC
                }
            }
            WinitWindowEvent::CloseRequested => {]=])
awj_slint_replace(${adapter}
    "            WinitWindowEvent::CursorMoved { position, .. } => {"
    "            WinitWindowEvent::DroppedFile(path) => {\n                self.pending_native_file_drops.borrow_mut().push(path.to_path_buf());\n            }\n            WinitWindowEvent::CursorMoved { position, .. } => {")
awj_slint_replace(${adapter}
    "    fn dispatch_internal_event(&self, event: impl Into<corelib::platform::InternalEvent>) {"
    [=[    // AWJ_NATIVE_FILE_DND_V3: no RefCell borrow may cross a UI callback.
    pub(crate) fn flush_pending_native_file_drops(&self) {
        let paths = std::mem::take(&mut *self.pending_native_file_drops.borrow_mut());
        if paths.is_empty() { return; }
        let mut data = corelib::DataTransfer::default();
        data.set_file_paths(paths);
        let position = self.cursor_pos.get();
        let mut event = corelib::items::DropEvent::default();
        event.data = data;
        event.position = corelib::api::LogicalPosition::new(position.x, position.y);
        event.proposed_action = corelib::items::DragAction::Copy;
        let allowed = corelib::items::AllowedDragActions { copy: true, move_: false, link: false };
        let runtime_window = WindowInner::from_pub(self.window());
        runtime_window.process_drag_event(corelib::input::BackendDragEvent::Move { event: event.clone(), allowed });
        runtime_window.process_drag_event(corelib::input::BackendDragEvent::Drop { event, allowed });
    }

    fn dispatch_internal_event(&self, event: impl Into<corelib::platform::InternalEvent>) {]=])
awj_slint_replace(internal/backends/winit/event_loop.rs
    [=[    fn about_to_wait(&mut self, event_loop: &ActiveEventLoop) {
        self.shared_backend_data.flush_pending_mouse_move();]=]
    [=[    fn about_to_wait(&mut self, event_loop: &ActiveEventLoop) {
        self.shared_backend_data.flush_pending_mouse_move();
        // AWJ_NATIVE_FILE_DND_V3: release the window map before dispatching callbacks.
        let windows = self.shared_backend_data.active_windows.borrow().values()
            .filter_map(|window| window.upgrade()).collect::<Vec<_>>();
        for window in windows { window.flush_pending_native_file_drops(); }]=])

# FilterModel still fails to shift rejected insertions in 1.19.1. Mapping changes
# must notify consumers that expose source row indices, even when no row matches.
set(models api/cpp/include/private/slint_models.h)
awj_slint_replace(${models}
    [=[        if (added_accepted_rows.empty()) {
            return;
        }

        auto insertion_point = std::lower_bound(accepted_rows.begin(), accepted_rows.end(), index);]=]
    [=[        // AWJ_FILTER_INDEX_FIX: rejected insertions still shift source indices.
        auto insertion_point = std::lower_bound(accepted_rows.begin(), accepted_rows.end(), index);
        if (added_accepted_rows.empty()) {
            for (auto it = insertion_point; it != accepted_rows.end(); ++it) *it += count;
            target_model.notify_reset(); // AWJ_FILTER_MAPPING_NOTIFY
            return;
        }]=])
awj_slint_replace(${models}
    "(mapped_row_start != accepted_rows.end() && *mapped_row_start == index)"
    "(mapped_removed_len > 0)")
awj_slint_replace(${models}
    [=[        if (mapped_removed_index) {
            target_model.notify_row_removed(*mapped_removed_index, mapped_removed_len);
        }]=]
    [=[        // Source indices also change when only rejected rows are removed.
        target_model.notify_reset();]=])

# Keep the pre-alignment clip so a rounded layer cannot paint past its original bounds.
awj_slint_replace(internal/renderers/femtovg/itemrenderer.rs
    [=[                    let aligned = Self::pixel_align_origin(canvas, layer_origin);
                    // The layer_path can be bigger]=]
    [=[                    // AWJ_ROUNDED_CLIP_PIXEL_ALIGNMENT
                    let clip_bounds = clip_rect * self.scale_factor;
                    canvas.intersect_scissor(
                        clip_bounds.origin.x,
                        clip_bounds.origin.y,
                        clip_bounds.size.width,
                        clip_bounds.size.height,
                    );
                    let aligned = Self::pixel_align_origin(canvas, layer_origin);
                    // The layer_path can be bigger]=])

# Runtime PNG/JPEG remain enabled by workspace image features; SVG stays explicit.
# The host slint-compiler retains image-default-formats for build-time resources.
awj_slint_replace(api/cpp/Cargo.toml
    [=[  "i-slint-core/image-default-formats",]=]
    [=[  # AWJ_RUNTIME_IMAGES: keep PNG/JPEG/SVG, omit other runtime decoders.]=])

set(_awj_all_pristine TRUE)
set(_awj_all_patched TRUE)
foreach(_awj_file _awj_hash IN ZIP_LISTS _awj_files _awj_hashes)
    string(SHA256 _awj_actual "${_awj_base_${_awj_file}}")
    if(NOT _awj_actual STREQUAL _awj_hash)
        message(FATAL_ERROR "Slint 1.19.1 original-source SHA256 mismatch in ${_awj_file}: ${_awj_actual}")
    endif()
    if(NOT "${_awj_input_${_awj_file}}" STREQUAL "${_awj_base_${_awj_file}}")
        set(_awj_all_pristine FALSE)
    endif()
    if(NOT "${_awj_input_${_awj_file}}" STREQUAL "${_awj_work_${_awj_file}}")
        set(_awj_all_patched FALSE)
    endif()
endforeach()
if(NOT _awj_all_pristine AND NOT _awj_all_patched)
    message(FATAL_ERROR "Slint patch: partially patched source tree refused")
endif()

if(DEFINED AWJ_WINIT_SOURCE_DIR AND NOT AWJ_WINIT_SOURCE_DIR STREQUAL "")
    if(NOT IS_ABSOLUTE "${AWJ_WINIT_SOURCE_DIR}" OR NOT IS_DIRECTORY "${AWJ_WINIT_SOURCE_DIR}")
        message(FATAL_ERROR "AWJ_WINIT_SOURCE_DIR must be an absolute project-owned source directory")
    endif()
    file(REAL_PATH "${AWJ_WINIT_SOURCE_DIR}" _awj_winit_source)
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${_awj_winit_source}"
        -DAWJ_WINIT_VERIFY_ONLY=ON -P "${CMAKE_CURRENT_LIST_DIR}/patch_winit_dpi.cmake"
        RESULT_VARIABLE _awj_result OUTPUT_VARIABLE _awj_out ERROR_VARIABLE _awj_err)
    if(NOT _awj_result EQUAL 0)
        message(FATAL_ERROR "Slint winit override rejected: ${_awj_out}${_awj_err}")
    endif()
    file(RELATIVE_PATH _awj_relative "${SOURCE_DIR}" "${_awj_winit_source}")
    if(IS_ABSOLUTE "${_awj_relative}" OR _awj_relative MATCHES "[:;\r\n\t]")
        message(FATAL_ERROR "winit override requires a portable relative path on the same volume")
    endif()
    # TOML basic strings escape quotes; CMake emits forward-slash relative paths.
    string(REPLACE "\"" "\\\"" _awj_toml_path "${_awj_relative}")
    set(_awj_override "\n# AWJ_WINIT_DPI_OVERRIDE: winit 0.30.13 / PR #4341.\n[patch.crates-io]\nwinit = { path = \"${_awj_toml_path}\" }\n")
    foreach(_awj_file IN ITEMS Cargo.toml Cargo.lock)
        file(READ "${SOURCE_DIR}/${_awj_file}" _awj_text)
        string(REPLACE "\r\n" "\n" _awj_text "${_awj_text}")
        set("_awj_input_${_awj_file}" "${_awj_text}")
    endforeach()
    string(FIND "${_awj_input_Cargo.toml}" "# AWJ_WINIT_DPI_OVERRIDE:" _awj_marker)
    if(_awj_marker EQUAL -1)
        set(_awj_manifest_base "${_awj_input_Cargo.toml}")
        set(_awj_manifest_patched FALSE)
    else()
        string(FIND "${_awj_input_Cargo.toml}" "${_awj_override}" _awj_position)
        if(_awj_position EQUAL -1)
            message(FATAL_ERROR "Slint winit override path/state mismatch; restore the pinned manifests before changing the vendor layout")
        endif()
        string(REPLACE "${_awj_override}" "" _awj_manifest_base "${_awj_input_Cargo.toml}")
        set(_awj_manifest_patched TRUE)
    endif()
    string(SHA256 _awj_actual "${_awj_manifest_base}")
    if(NOT _awj_actual STREQUAL "eb6ac4e690c457e1a2f4ef5ba4f567ec06dab8d98022bbdb2136c67317623560")
        message(FATAL_ERROR "Slint Cargo.toml original-source SHA256 mismatch: ${_awj_actual}")
    endif()
    set(_awj_lock_before [=[[[package]]
name = "winit"
version = "0.30.13"
source = "registry+https://github.com/rust-lang/crates.io-index"
checksum = "a6755fa58a9f8350bd1e472d4c3fcc25f824ec358933bba33306d0b63df5978d"
dependencies = []=])
    set(_awj_lock_after [=[[[package]]
name = "winit"
version = "0.30.13"
dependencies = []=])
    string(FIND "${_awj_input_Cargo.lock}" "${_awj_lock_after}" _awj_position)
    if(_awj_position EQUAL -1)
        set(_awj_lock_base "${_awj_input_Cargo.lock}")
        set(_awj_lock_patched FALSE)
    else()
        string(REPLACE "${_awj_lock_after}" "${_awj_lock_before}" _awj_lock_base "${_awj_input_Cargo.lock}")
        set(_awj_lock_patched TRUE)
    endif()
    string(SHA256 _awj_actual "${_awj_lock_base}")
    if(NOT _awj_actual STREQUAL "356a8c056142f927837a4d6ced1f9ca7d695e7358d85c39a7d9cdad457335a56")
        message(FATAL_ERROR "Slint Cargo.lock original-source SHA256 mismatch: ${_awj_actual}")
    endif()
    if(NOT _awj_manifest_patched STREQUAL _awj_lock_patched)
        message(FATAL_ERROR "Slint winit override: partially patched manifest/lock refused")
    endif()
    set(_awj_work_Cargo.toml "${_awj_manifest_base}${_awj_override}")
    string(REPLACE "${_awj_lock_before}" "${_awj_lock_after}" _awj_work_Cargo.lock "${_awj_lock_base}")
    list(APPEND _awj_files Cargo.toml Cargo.lock)
elseif(EXISTS "${SOURCE_DIR}/Cargo.toml")
    file(READ "${SOURCE_DIR}/Cargo.toml" _awj_manifest)
    if(_awj_manifest MATCHES "AWJ_WINIT_DPI_OVERRIDE")
        message(FATAL_ERROR "Existing winit override requires AWJ_WINIT_SOURCE_DIR for path verification")
    endif()
endif()

foreach(_awj_file IN LISTS _awj_files)
    if(NOT "${_awj_input_${_awj_file}}" STREQUAL "${_awj_work_${_awj_file}}")
        file(WRITE "${SOURCE_DIR}/${_awj_file}" "${_awj_work_${_awj_file}}")
    endif()
endforeach()
message(STATUS "Slint 1.19.1 patches: original hashes and complete patch state verified")
