#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <nk/platform/events.h>
#include <nk/platform/platform_backend.h>
#include <nk/platform/system_preferences.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/text/text_shaper.h>
#include <nk/ui_core/widget.h>
#include <ranges>
#include <utility>

namespace nk {

struct Window::Impl {
    struct InstalledShortcut {
        ShortcutBinding binding;
        std::weak_ptr<Widget> scope;
        bool scoped = false;
    };

    struct OverlayEntry {
        std::shared_ptr<Widget> widget;
        bool modal = false;
        std::weak_ptr<Widget> previous_focus;
    };

    WindowConfig config;
    std::shared_ptr<Widget> child;
    uint64_t child_revision = 0;
    std::shared_ptr<ActionGroup> actions;
    std::vector<InstalledShortcut> shortcuts;

    // Set at the start of teardown so widget destructors skip dirty-list
    // bookkeeping once window state is going away.
    bool window_destroying = false;

    ~Impl() {
        window_destroying = true;
        // Destroy the widget tree while the rest of Impl is still intact so
        // ~Widget -> purge_dirty_widget runs against live state.
        child.reset();
    }

    std::optional<NativeToolbarConfig> native_toolbar;
    std::vector<OverlayEntry> overlays;
    std::unique_ptr<NativeSurface> surface;
    std::unique_ptr<Renderer> renderer;
    std::unique_ptr<TextShaper> text_shaper;
    Widget* hovered_widget = nullptr;
    Widget* focused_widget = nullptr;
    uint64_t focus_revision = 0;
    Widget* pressed_widget = nullptr;
    Widget* drag_hovered_widget = nullptr;
    std::shared_ptr<const DragPayload> active_drag_payload;
    DragOperation active_drag_operation = DragOperation::None;
    CursorShape current_cursor_shape = CursorShape::Default;
    std::weak_ptr<Widget> pending_focus_restore;
    std::array<bool, 256> key_state{};
    DebugOverlayFlags debug_overlay_flags = DebugOverlayFlags::None;
    DebugInspectorPresentation debug_inspector_presentation = DebugInspectorPresentation::Overlay;
    Point debug_detached_inspector_origin{0.0F, 0.0F};
    bool debug_detached_inspector_origin_initialized = false;
    bool debug_detached_inspector_drag_active = false;
    Point debug_detached_inspector_drag_offset{0.0F, 0.0F};
    FrameDiagnostics last_frame_diagnostics;
    std::vector<FrameDiagnostics> frame_history;
    std::vector<Widget*> dirty_widgets;
    std::vector<Rect> preserved_overlay_damage_regions;
    Widget* debug_selected_widget = nullptr;
    std::string debug_widget_filter;
    std::size_t inspector_entry_builds = 0;
    uint64_t debug_selected_frame_id = 0;
    std::vector<std::size_t> debug_selected_render_path;
    bool debug_picker_enabled = false;
    std::size_t redraw_request_count = 0;
    std::size_t layout_request_count = 0;
    uint64_t next_frame_id = 1;
    std::chrono::steady_clock::time_point diagnostics_origin = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point pending_frame_requested_at = diagnostics_origin;
    std::vector<FrameRequestReason> pending_frame_reasons;

    bool visible = false;
    bool window_focused = false;
    // True while the most recent input was keyboard; focus granted then is
    // keyboard-visible (StateFlags::FocusVisible), pointer/programmatic focus
    // is not — the platform focus-ring convention.
    bool last_input_keyboard = false;
    bool needs_layout = true;
    bool frame_pending = false;
    // Liveness token shared with posted frame tasks. Cleared in ~Window so a frame
    // task that outlives the Window (e.g. queued just before destruction) returns
    // instead of dereferencing the freed Impl.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    std::unique_ptr<WindowInspector> inspector;

    Signal<> close_requested;
    std::function<bool()> close_policy;
    Signal<int, int> resize_signal;
    Signal<float> scale_factor_signal;
    Signal<> window_state_changed_signal;
    ScopedConnection system_preferences_subscription;
    ScopedConnection theme_selection_subscription;
    SystemPreferences system_preferences;

    // Shared policy for keyboard, pointer, accessibility and native chrome.
    [[nodiscard]] Widget* top_modal() const;
    [[nodiscard]] Widget* focus_scope() const;
    [[nodiscard]] Widget* key_target() const;
    [[nodiscard]] Rect content_area(Size viewport) const;
    void record_frame(FrameDiagnostics frame);
    void mark_dirty(Widget* widget);
};

namespace detail {

inline bool is_descendant_of(const Widget* widget, const Widget* ancestor) {
    auto* current = widget;
    while (current != nullptr) {
        if (current == ancestor) {
            return true;
        }
        current = current->parent();
    }
    return false;
}

void collect_focusable_widgets(Widget* widget, std::vector<Widget*>& out);

} // namespace detail
} // namespace nk
