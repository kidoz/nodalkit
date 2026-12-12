#include "../accessibility/accessibility_tree.h"
#include "../ui_core/widget_type_name.h"
#ifdef __APPLE__
#include "macos/macos_backend.h"
#elif defined(__linux__)
#include "linux/wayland_backend.h"
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <nk/controllers/event_controller.h>
#include <nk/debug/diagnostics.h>
#include <nk/foundation/logging.h>
#include <nk/platform/application.h>
#include <nk/platform/drag_drop.h>
#include <nk/platform/events.h>
#include <nk/platform/platform_backend.h>
#include <nk/platform/system_preferences.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/render/render_node.h>
#include <nk/render/renderer.h>
#include <nk/render/snapshot_context.h>
#include <nk/style/theme.h>
#include <nk/text/text_shaper.h>
#include <nk/ui_core/widget.h>
#include <nk/widgets/scroll_area.h>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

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
};

namespace {

std::optional<RendererBackend> parse_renderer_backend_override(std::string_view value) {
    if (value == "software") {
        return RendererBackend::Software;
    }
    if (value == "d3d11" || value == "direct3d11" || value == "dx11") {
        return RendererBackend::D3D11;
    }
    if (value == "d3d12" || value == "direct3d12" || value == "dx12") {
        return RendererBackend::D3D12;
    }
    if (value == "metal") {
        return RendererBackend::Metal;
    }
    if (value == "opengl" || value == "open_gl" || value == "gl") {
        return RendererBackend::OpenGL;
    }
    if (value == "vulkan" || value == "vk") {
        return RendererBackend::Vulkan;
    }
    return std::nullopt;
}

std::optional<RendererBackend> renderer_backend_override_from_environment() {
    const char* env = std::getenv("NK_RENDERER_BACKEND");
    if (env == nullptr || *env == '\0') {
        return std::nullopt;
    }

    const auto requested = parse_renderer_backend_override(env);
    if (!requested.has_value()) {
        NK_LOG_WARN(
            "Window",
            "Ignoring unknown NK_RENDERER_BACKEND override; expected software, d3d11, d3d12, "
            "metal, opengl, or vulkan");
        return std::nullopt;
    }

    return requested;
}

struct InspectorEntry {
    Widget* widget = nullptr;
    std::size_t depth = 0;
    std::string label;
};

struct RenderInspectorEntry {
    const RenderSnapshotNode* node = nullptr;
    std::size_t depth = 0;
    std::vector<std::size_t> path;
    std::string label;
};

[[nodiscard]] bool rect_is_empty(Rect rect) {
    return rect.width <= 0.0F || rect.height <= 0.0F;
}

[[nodiscard]] Rect intersect_rect(Rect lhs, Rect rhs) {
    const float x0 = std::max(lhs.x, rhs.x);
    const float y0 = std::max(lhs.y, rhs.y);
    const float x1 = std::min(lhs.right(), rhs.right());
    const float y1 = std::min(lhs.bottom(), rhs.bottom());
    return {
        x0,
        y0,
        std::max(0.0F, x1 - x0),
        std::max(0.0F, y1 - y0),
    };
}

[[nodiscard]] bool rects_overlap_or_touch(Rect lhs, Rect rhs) {
    return lhs.x <= rhs.right() && lhs.right() >= rhs.x && lhs.y <= rhs.bottom() &&
           lhs.bottom() >= rhs.y;
}

[[nodiscard]] Rect union_rect(Rect lhs, Rect rhs) {
    const float x0 = std::min(lhs.x, rhs.x);
    const float y0 = std::min(lhs.y, rhs.y);
    const float x1 = std::max(lhs.right(), rhs.right());
    const float y1 = std::max(lhs.bottom(), rhs.bottom());
    return {
        x0,
        y0,
        std::max(0.0F, x1 - x0),
        std::max(0.0F, y1 - y0),
    };
}

[[nodiscard]] std::vector<Rect> collect_damage_regions(std::span<Widget* const> widgets,
                                                       Size viewport) {
    const Rect viewport_rect{0.0F, 0.0F, viewport.width, viewport.height};
    std::vector<Rect> merged;
    merged.reserve(widgets.size());

    auto append_damage = [&](Rect damage) {
        if (rect_is_empty(damage)) {
            return;
        }

        bool merged_existing = false;
        for (auto& existing : merged) {
            if (rects_overlap_or_touch(existing, damage)) {
                existing = union_rect(existing, damage);
                merged_existing = true;
                break;
            }
        }

        if (!merged_existing) {
            merged.push_back(damage);
        }
    };

    for (auto* widget : widgets) {
        if (widget == nullptr || !widget->is_visible()) {
            continue;
        }

        for (const auto& damage : widget->debug_damage_regions()) {
            append_damage(intersect_rect(damage, viewport_rect));
        }
        for (const auto& preserved : widget->debug_preserved_damage_regions()) {
            append_damage(intersect_rect(preserved, viewport_rect));
        }
        if (widget->debug_has_previous_allocation()) {
            append_damage(intersect_rect(widget->debug_previous_allocation(), viewport_rect));
        }
    }

    for (std::size_t outer = 0; outer < merged.size(); ++outer) {
        for (std::size_t inner = outer + 1; inner < merged.size();) {
            if (rects_overlap_or_touch(merged[outer], merged[inner])) {
                merged[outer] = union_rect(merged[outer], merged[inner]);
                merged.erase(merged.begin() + static_cast<std::ptrdiff_t>(inner));
            } else {
                ++inner;
            }
        }
    }

    return merged;
}

void append_damage_region(std::vector<Rect>& merged, Rect damage) {
    if (rect_is_empty(damage)) {
        return;
    }

    bool merged_existing = false;
    for (auto& existing : merged) {
        if (rects_overlap_or_touch(existing, damage)) {
            existing = union_rect(existing, damage);
            merged_existing = true;
            break;
        }
    }

    if (!merged_existing) {
        merged.push_back(damage);
    }
}

void collect_layout_damage_regions_recursive(const Widget* widget,
                                             Rect viewport_rect,
                                             std::vector<Rect>& merged) {
    if (widget == nullptr || !widget->is_visible()) {
        return;
    }

    if (widget->debug_has_previous_allocation() &&
        widget->allocation() != widget->debug_previous_allocation()) {
        append_damage_region(merged, intersect_rect(widget->allocation(), viewport_rect));
        append_damage_region(merged,
                             intersect_rect(widget->debug_previous_allocation(), viewport_rect));
    }

    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            collect_layout_damage_regions_recursive(child.get(), viewport_rect, merged);
        }
    }
}

[[nodiscard]] std::vector<Rect> collect_frame_damage_regions(std::span<Widget* const> dirty_widgets,
                                                             const std::shared_ptr<Widget>& root,
                                                             Size viewport,
                                                             bool had_layout) {
    auto merged = collect_damage_regions(dirty_widgets, viewport);
    if (!had_layout) {
        return merged;
    }

    const Rect viewport_rect{0.0F, 0.0F, viewport.width, viewport.height};
    collect_layout_damage_regions_recursive(root.get(), viewport_rect, merged);

    for (std::size_t outer = 0; outer < merged.size(); ++outer) {
        for (std::size_t inner = outer + 1; inner < merged.size();) {
            if (rects_overlap_or_touch(merged[outer], merged[inner])) {
                merged[outer] = union_rect(merged[outer], merged[inner]);
                merged.erase(merged.begin() + static_cast<std::ptrdiff_t>(inner));
            } else {
                ++inner;
            }
        }
    }

    return merged;
}

void append_preserved_damage_regions(std::vector<Rect>& merged,
                                     std::span<const Rect> preserved,
                                     Rect viewport_rect) {
    for (const auto& rect : preserved) {
        append_damage_region(merged, intersect_rect(rect, viewport_rect));
    }
}

struct InspectorPanelLayout {
    Rect content_area{};
    Rect panel{};
    Rect titlebar_area{};
    Rect timeline_area{};
    Rect tree_area{};
    Rect render_tree_area{};
    Rect detail_area{};
    float tree_row_height = 16.0F;
    float tree_top = 0.0F;
    std::size_t visible_start = 0;
    std::size_t visible_count = 0;
    float render_tree_top = 0.0F;
    std::size_t render_visible_start = 0;
    std::size_t render_visible_count = 0;
};

constexpr std::size_t kDebugFrameHistoryLimit = 48;

RendererBackend select_renderer_backend(const NativeSurface* surface) {
    const auto support =
        surface != nullptr ? surface->renderer_backend_support() : RendererBackendSupport{};
    if (const auto override_backend = renderer_backend_override_from_environment();
        override_backend.has_value()) {
        const auto backend = *override_backend;
        if (!renderer_backend_supported(support, backend)) {
            NK_LOG_WARN("Window",
                        "Requested renderer backend is not supported by the active surface; "
                        "falling back to automatic selection");
        } else {
            if (!renderer_backend_available(backend)) {
                NK_LOG_WARN("Window",
                            "Requested renderer backend bypasses normal availability checks; "
                            "treating it as an experimental override");
            }
            return backend;
        }
    }

    constexpr RendererBackend preferred_backends[] = {
#if defined(_WIN32)
        RendererBackend::D3D11,
        RendererBackend::D3D12,
#endif
        RendererBackend::Metal,
        RendererBackend::Vulkan,
        RendererBackend::OpenGL,
        RendererBackend::Software,
    };
    for (const auto backend : preferred_backends) {
        if (renderer_backend_supported(support, backend) && renderer_backend_available(backend)) {
            return backend;
        }
    }
    return RendererBackend::Software;
}

Widget* hit_test_widget(Widget* widget, Point point) {
    if (widget == nullptr || !widget->is_visible() || !widget->is_sensitive() ||
        !widget->hit_test(point)) {
        return nullptr;
    }

    const auto children = widget->children();
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        if (*it == nullptr) {
            continue;
        }
        if (auto* hit = hit_test_widget(it->get(), point)) {
            return hit;
        }
    }

    return widget;
}

bool is_descendant_of(const Widget* widget, const Widget* ancestor) {
    auto* current = widget;
    while (current != nullptr) {
        if (current == ancestor) {
            return true;
        }
        current = current->parent();
    }
    return false;
}

bool is_attached_to_window_root(const Widget* widget, const std::shared_ptr<Widget>& root) {
    return widget != nullptr && root != nullptr && is_descendant_of(widget, root.get());
}

Widget* find_widget_by_debug_tree_path(Widget* root, std::span<const std::size_t> path) {
    if (root == nullptr) {
        return nullptr;
    }
    auto* current = root;
    for (const auto child_index : path) {
        const auto children = current->children();
        if (child_index >= children.size() || children[child_index] == nullptr) {
            return nullptr;
        }
        current = children[child_index].get();
    }
    return current;
}

std::vector<std::shared_ptr<Widget>> widget_path_to_root(Widget* widget) {
    std::vector<std::shared_ptr<Widget>> path;
    for (auto* current = widget; current != nullptr; current = current->parent()) {
        path.push_back(current->shared_from_this());
    }
    return path;
}

DragOperation dispatch_drag_drop_bubble(Widget* target, DragDropEvent& event) {
    std::vector<std::shared_ptr<Widget>> path;
    for (auto* current = target; current != nullptr; current = current->parent()) {
        path.push_back(current->shared_from_this());
    }
    for (const auto& current : path) {
        if (current->handle_drag_drop_event(event)) {
            return event.accepted_operation;
        }
    }
    return DragOperation::None;
}

void collect_focusable_widgets(Widget* widget, std::vector<Widget*>& out) {
    if (widget == nullptr || !widget->is_visible() || !widget->is_sensitive()) {
        return;
    }

    if (widget->is_focusable()) {
        out.push_back(widget);
    }

    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            collect_focusable_widgets(child.get(), out);
        }
    }
}

void append_unique_widget(std::vector<Widget*>& widgets, Widget* widget) {
    if (widget == nullptr) {
        return;
    }
    if (std::find(widgets.begin(), widgets.end(), widget) == widgets.end()) {
        widgets.push_back(widget);
    }
}

void append_unique_reason(std::vector<FrameRequestReason>& reasons, FrameRequestReason reason) {
    if (std::find(reasons.begin(), reasons.end(), reason) == reasons.end()) {
        reasons.push_back(reason);
    }
}

void accumulate_widget_hotspot_counters(WidgetHotspotCounters& total,
                                        const WidgetHotspotCounters& value) {
    total.measure_count += value.measure_count;
    total.allocate_count += value.allocate_count;
    total.snapshot_count += value.snapshot_count;
    total.text_measure_count += value.text_measure_count;
    total.image_snapshot_count += value.image_snapshot_count;
    total.model_sync_count += value.model_sync_count;
    total.model_row_materialize_count += value.model_row_materialize_count;
    total.model_row_reuse_count += value.model_row_reuse_count;
    total.model_row_dispose_count += value.model_row_dispose_count;
}

WidgetHotspotCounters collect_widget_hotspot_totals(const Widget* widget) {
    WidgetHotspotCounters total;
    if (widget == nullptr) {
        return total;
    }

    accumulate_widget_hotspot_counters(total, widget->debug_hotspot_counters());
    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            accumulate_widget_hotspot_counters(total, collect_widget_hotspot_totals(child.get()));
        }
    }
    return total;
}

std::size_t count_widgets_recursive(const Widget* widget) {
    if (widget == nullptr) {
        return 0;
    }

    std::size_t count = 1;
    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            count += count_widgets_recursive(child.get());
        }
    }
    return count;
}

std::size_t count_render_nodes_recursive(const RenderNode* node) {
    if (node == nullptr) {
        return 0;
    }

    std::size_t count = 1;
    for (const auto& child : node->children()) {
        if (child != nullptr) {
            count += count_render_nodes_recursive(child.get());
        }
    }
    return count;
}

std::string debug_type_name(const Widget& widget) {
    return detail::widget_type_name(widget);
}

std::string_view size_policy_name(SizePolicy policy) {
    switch (policy) {
    case SizePolicy::Fixed:
        return "Fixed";
    case SizePolicy::Preferred:
        return "Preferred";
    case SizePolicy::Expanding:
        return "Expanding";
    }
    return "Unknown";
}

std::string format_debug_scalar(float value) {
    if (std::isinf(value)) {
        return "inf";
    }
    std::ostringstream out;
    if (std::fabs(value - std::round(value)) < 0.01F) {
        out << static_cast<int>(std::round(value));
    } else {
        out << std::fixed << std::setprecision(1) << value;
    }
    return out.str();
}

std::string truncate_for_overlay(std::string value, std::size_t max_chars) {
    if (value.size() <= max_chars) {
        return value;
    }
    if (max_chars <= 3) {
        return value.substr(0, max_chars);
    }
    return value.substr(0, max_chars - 3) + "...";
}

WidgetDebugNode build_widget_debug_node(const Widget& widget,
                                        std::vector<std::size_t> tree_path,
                                        const Widget* focused_widget,
                                        const Widget* hovered_widget,
                                        const Widget* pressed_widget) {
    WidgetDebugNode node;
    node.type_name = debug_type_name(widget);
    node.debug_name = std::string(widget.debug_name());
    node.tree_path = tree_path;
    node.allocation = widget.allocation();
    node.state_flags = widget.state_flags();
    node.visible = widget.is_visible();
    node.sensitive = widget.is_sensitive();
    node.focusable = widget.is_focusable();
    node.focused = &widget == focused_widget;
    node.hovered = &widget == hovered_widget;
    node.pressed = &widget == pressed_widget;
    node.retain_size_when_hidden = widget.retain_size_when_hidden();
    node.pending_redraw = widget.debug_pending_redraw();
    node.pending_layout = widget.debug_pending_layout();
    node.has_last_measure = widget.debug_has_last_measure();
    if (node.has_last_measure) {
        const auto constraints = widget.debug_last_measure_constraints();
        node.last_constraint_min_width = constraints.min_width;
        node.last_constraint_min_height = constraints.min_height;
        node.last_constraint_max_width = constraints.max_width;
        node.last_constraint_max_height = constraints.max_height;
        const auto request = widget.debug_last_size_request();
        node.last_request_minimum_width = request.minimum_width;
        node.last_request_minimum_height = request.minimum_height;
        node.last_request_natural_width = request.natural_width;
        node.last_request_natural_height = request.natural_height;
    }
    node.horizontal_size_policy = std::string(size_policy_name(widget.horizontal_size_policy()));
    node.vertical_size_policy = std::string(size_policy_name(widget.vertical_size_policy()));
    node.horizontal_stretch = widget.horizontal_stretch();
    node.vertical_stretch = widget.vertical_stretch();
    node.hotspot_counters = widget.debug_hotspot_counters();
    if (const auto* accessible = widget.accessible(); accessible != nullptr) {
        node.accessible_role = std::string(detail::accessible_role_name(accessible->role()));
        node.accessible_name = std::string(accessible->name());
        node.accessible_description = std::string(accessible->description());
        node.accessible_value = std::string(accessible->value());
        node.accessible_hidden = accessible->is_hidden();
        node.accessible_state = accessible->state();
        for (const auto action : accessible->actions()) {
            node.accessible_actions.emplace_back(accessible_action_name(action));
        }
        for (const auto& relation : accessible->relations()) {
            std::string formatted(accessible_relation_kind_name(relation.kind));
            formatted += ":";
            formatted += relation.target_debug_name;
            node.accessible_relations.push_back(std::move(formatted));
        }
    }
    const auto classes = widget.style_classes();
    node.style_classes.assign(classes.begin(), classes.end());
    node.children.reserve(widget.children().size());
    for (std::size_t child_index = 0; child_index < widget.children().size(); ++child_index) {
        const auto& child = widget.children()[child_index];
        if (child != nullptr) {
            auto child_path = tree_path;
            child_path.push_back(child_index);
            node.children.push_back(build_widget_debug_node(
                *child, std::move(child_path), focused_widget, hovered_widget, pressed_widget));
        }
    }
    return node;
}

std::string widget_label_for_inspector(const Widget& widget) {
    auto type = debug_type_name(widget);
    if (!widget.debug_name().empty()) {
        type += " \"";
        type += std::string(widget.debug_name());
        type += "\"";
    }
    return type;
}

std::string lowercase_copy(std::string_view value) {
    std::string lowered;
    lowered.reserve(value.size());
    for (const char ch : value) {
        lowered += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return lowered;
}

bool widget_matches_filter(const Widget& widget, std::string_view filter_lower) {
    if (filter_lower.empty()) {
        return true;
    }

    std::string haystack = lowercase_copy(debug_type_name(widget));
    if (!widget.debug_name().empty()) {
        haystack += " ";
        haystack += lowercase_copy(widget.debug_name());
    }
    for (const auto& style_class : widget.style_classes()) {
        haystack += " .";
        haystack += lowercase_copy(style_class);
    }
    return haystack.find(filter_lower) != std::string::npos;
}

void collect_inspector_entries(Widget* widget,
                               std::size_t depth,
                               std::string_view filter_lower,
                               std::vector<InspectorEntry>& out) {
    if (widget == nullptr) {
        return;
    }

    std::vector<InspectorEntry> child_entries;
    bool has_matching_descendant = false;
    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            const auto before = child_entries.size();
            collect_inspector_entries(child.get(), depth + 1, filter_lower, child_entries);
            has_matching_descendant = has_matching_descendant || child_entries.size() > before;
        }
    }

    const bool matches = widget_matches_filter(*widget, filter_lower);
    if (!matches && !has_matching_descendant) {
        return;
    }

    out.push_back({
        .widget = widget,
        .depth = depth,
        .label = widget_label_for_inspector(*widget),
    });
    out.insert(out.end(), child_entries.begin(), child_entries.end());
}

std::vector<InspectorEntry> build_inspector_entries(
    Widget* root, std::span<const std::shared_ptr<Widget>> overlays, std::string_view filter) {
    std::vector<InspectorEntry> entries;
    const auto filter_lower = lowercase_copy(filter);
    if (root != nullptr) {
        collect_inspector_entries(root, 0, filter_lower, entries);
    }
    for (const auto& overlay : overlays) {
        if (overlay != nullptr) {
            collect_inspector_entries(overlay.get(), 0, filter_lower, entries);
        }
    }
    return entries;
}

std::optional<char> debug_filter_character(KeyCode key, Modifiers modifiers) {
    if ((modifiers & Modifiers::Ctrl) != Modifiers::None ||
        (modifiers & Modifiers::Alt) != Modifiers::None ||
        (modifiers & Modifiers::Super) != Modifiers::None) {
        return std::nullopt;
    }

    if (key >= KeyCode::A && key <= KeyCode::Z) {
        const auto offset = static_cast<int>(key) - static_cast<int>(KeyCode::A);
        return static_cast<char>('a' + offset);
    }
    if (key >= KeyCode::Num1 && key <= KeyCode::Num9) {
        const auto offset = static_cast<int>(key) - static_cast<int>(KeyCode::Num1);
        return static_cast<char>('1' + offset);
    }
    if (key == KeyCode::Num0) {
        return '0';
    }
    switch (key) {
    case KeyCode::Space:
        return ' ';
    case KeyCode::Minus:
        return '-';
    case KeyCode::Period:
        return '.';
    case KeyCode::Slash:
        return '/';
    case KeyCode::Semicolon:
        return ';';
    case KeyCode::Apostrophe:
        return '\'';
    default:
        return std::nullopt;
    }
}

void collect_render_inspector_entries(const RenderSnapshotNode& node,
                                      std::size_t depth,
                                      std::vector<std::size_t>& path,
                                      std::vector<RenderInspectorEntry>& out) {
    std::string label = node.kind;
    if (!node.detail.empty()) {
        label += " ";
        label += node.detail;
    }
    out.push_back({
        .node = &node,
        .depth = depth,
        .path = path,
        .label = std::move(label),
    });

    for (std::size_t index = 0; index < node.children.size(); ++index) {
        path.push_back(index);
        collect_render_inspector_entries(node.children[index], depth + 1, path, out);
        path.pop_back();
    }
}

std::vector<RenderInspectorEntry> build_render_inspector_entries(const RenderSnapshotNode& root) {
    std::vector<RenderInspectorEntry> entries;
    std::vector<std::size_t> path;
    collect_render_inspector_entries(root, 0, path, entries);
    return entries;
}

Rect compute_debug_content_area(Size viewport,
                                DebugOverlayFlags flags,
                                DebugInspectorPresentation presentation) {
    Rect content{0.0F, 0.0F, viewport.width, viewport.height};
    if (!has_debug_overlay_flag(flags, DebugOverlayFlags::InspectorPanel) ||
        presentation != DebugInspectorPresentation::DockedRight) {
        return content;
    }

    const float panel_width = std::min(460.0F, std::max(340.0F, viewport.width * 0.34F));
    const float gap = 12.0F;
    const float reserved_width = panel_width + gap;
    if (viewport.width <= reserved_width + 180.0F) {
        return content;
    }

    content.width = std::max(0.0F, viewport.width - reserved_width);
    return content;
}

/// Shrink the widget-layout area by the surface's native-chrome insets (e.g.
/// the macOS unified titlebar/toolbar over a full-size content view).
Rect apply_surface_content_insets(Rect content, const NativeSurface* surface) {
    if (surface == nullptr) {
        return content;
    }
    const auto insets = surface->content_insets();
    content.x += insets.left;
    content.y += insets.top;
    content.width = std::max(0.0F, content.width - insets.left - insets.right);
    content.height = std::max(0.0F, content.height - insets.top - insets.bottom);
    return content;
}

std::size_t selected_entry_index(const std::vector<InspectorEntry>& entries,
                                 Widget* selected_widget) {
    if (selected_widget == nullptr) {
        return 0;
    }
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (entries[index].widget == selected_widget) {
            return index;
        }
    }
    return 0;
}

std::size_t selected_render_entry_index(const std::vector<RenderInspectorEntry>& entries,
                                        std::span<const std::size_t> selected_path) {
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& path = entries[index].path;
        if (path.size() != selected_path.size()) {
            continue;
        }
        if (std::equal(path.begin(), path.end(), selected_path.begin(), selected_path.end())) {
            return index;
        }
    }
    return 0;
}

bool is_navigable_inspector_entry(const InspectorEntry& entry) {
    return entry.depth > 0 || !entry.widget->debug_name().empty();
}

std::size_t first_navigable_entry_index(const std::vector<InspectorEntry>& entries) {
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (is_navigable_inspector_entry(entries[index])) {
            return index;
        }
    }
    return 0;
}

std::size_t last_navigable_entry_index(const std::vector<InspectorEntry>& entries) {
    for (std::size_t index = entries.size(); index > 0; --index) {
        if (is_navigable_inspector_entry(entries[index - 1])) {
            return index - 1;
        }
    }
    return entries.empty() ? 0 : entries.size() - 1;
}

Widget* normalized_selected_widget(const std::vector<InspectorEntry>& entries, Widget* selected) {
    if (entries.empty()) {
        return nullptr;
    }
    if (selected != nullptr) {
        for (const auto& entry : entries) {
            if (entry.widget == selected) {
                return selected;
            }
        }
    }
    return entries[first_navigable_entry_index(entries)].widget;
}

bool is_navigable_render_entry(const RenderInspectorEntry& entry) {
    return !entry.path.empty();
}

std::size_t first_navigable_render_entry_index(const std::vector<RenderInspectorEntry>& entries) {
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (is_navigable_render_entry(entries[index])) {
            return index;
        }
    }
    return 0;
}

std::size_t last_navigable_render_entry_index(const std::vector<RenderInspectorEntry>& entries) {
    for (std::size_t index = entries.size(); index > 0; --index) {
        if (is_navigable_render_entry(entries[index - 1])) {
            return index - 1;
        }
    }
    return entries.empty() ? 0 : entries.size() - 1;
}

std::size_t selected_history_index(std::span<const FrameDiagnostics> history, uint64_t frame_id) {
    if (history.empty()) {
        return 0;
    }
    if (frame_id == 0) {
        return history.size() - 1;
    }
    for (std::size_t index = 0; index < history.size(); ++index) {
        if (history[index].frame_id == frame_id) {
            return index;
        }
    }
    return history.size() - 1;
}

const FrameDiagnostics* selected_history_frame(std::span<const FrameDiagnostics> history,
                                               uint64_t frame_id) {
    if (history.empty()) {
        return nullptr;
    }
    return &history[selected_history_index(history, frame_id)];
}

const RenderSnapshotNode* selected_render_node_from_frame(const FrameDiagnostics* frame,
                                                          std::span<const std::size_t> path) {
    if (frame == nullptr) {
        return nullptr;
    }
    const RenderSnapshotNode* current = &frame->render_snapshot;
    for (const auto child_index : path) {
        if (child_index >= current->children.size()) {
            return &frame->render_snapshot;
        }
        current = &current->children[child_index];
    }
    return current;
}

bool find_render_path_for_widget(const RenderSnapshotNode& node,
                                 std::span<const std::size_t> widget_path,
                                 std::vector<std::size_t>& current_path,
                                 std::vector<std::size_t>& result_path) {
    if (node.source_widget_path.size() == widget_path.size() &&
        std::equal(node.source_widget_path.begin(),
                   node.source_widget_path.end(),
                   widget_path.begin(),
                   widget_path.end())) {
        result_path = current_path;
        return true;
    }
    for (std::size_t index = 0; index < node.children.size(); ++index) {
        current_path.push_back(index);
        if (find_render_path_for_widget(
                node.children[index], widget_path, current_path, result_path)) {
            return true;
        }
        current_path.pop_back();
    }
    return false;
}

InspectorPanelLayout compute_inspector_panel_layout(Size viewport,
                                                    Rect content_area,
                                                    DebugInspectorPresentation presentation,
                                                    Point detached_origin,
                                                    std::size_t entry_count,
                                                    std::size_t selected_index,
                                                    std::size_t render_entry_count,
                                                    std::size_t render_selected_index) {
    InspectorPanelLayout layout;
    layout.content_area = content_area;
    if (presentation == DebugInspectorPresentation::DockedRight &&
        content_area.width < viewport.width) {
        layout.panel = {
            content_area.right() + 12.0F,
            12.0F,
            std::max(0.0F, viewport.width - content_area.right() - 24.0F),
            std::max(220.0F, viewport.height - 24.0F),
        };
    } else if (presentation == DebugInspectorPresentation::Detached) {
        const float panel_width = std::min(600.0F, std::max(460.0F, viewport.width * 0.54F));
        const float panel_height = std::min(380.0F, std::max(260.0F, viewport.height * 0.70F));
        layout.panel = {
            std::clamp(
                detached_origin.x, 12.0F, std::max(12.0F, viewport.width - panel_width - 12.0F)),
            std::clamp(
                detached_origin.y, 12.0F, std::max(12.0F, viewport.height - panel_height - 12.0F)),
            panel_width,
            panel_height,
        };
    } else {
        const float panel_width = std::min(560.0F, std::max(420.0F, viewport.width * 0.52F));
        const float panel_height = std::min(340.0F, std::max(220.0F, viewport.height - 116.0F));
        layout.panel = {
            viewport.width - panel_width - 12.0F,
            112.0F,
            panel_width,
            panel_height,
        };
    }
    layout.titlebar_area = {
        layout.panel.x + 8.0F,
        layout.panel.y + 6.0F,
        std::max(0.0F, layout.panel.width - 16.0F),
        22.0F,
    };

    layout.timeline_area = {
        layout.panel.x + 12.0F,
        layout.panel.y + 30.0F,
        layout.panel.width - 24.0F,
        26.0F,
    };

    const float body_top = layout.timeline_area.bottom() + 14.0F;
    const float body_height =
        std::max(0.0F, layout.panel.height - (body_top - layout.panel.y) - 12.0F);
    const float tree_width = std::max(110.0F, layout.panel.width * 0.27F);
    const float render_tree_width = std::max(110.0F, layout.panel.width * 0.29F);
    layout.tree_area = {
        layout.panel.x + 12.0F,
        body_top,
        tree_width,
        body_height,
    };
    layout.render_tree_area = {
        layout.tree_area.right() + 12.0F,
        body_top,
        render_tree_width,
        body_height,
    };
    layout.detail_area = {
        layout.render_tree_area.right() + 12.0F,
        body_top,
        std::max(0.0F, layout.panel.right() - (layout.render_tree_area.right() + 24.0F)),
        body_height,
    };
    layout.tree_top = layout.tree_area.y + 8.0F;
    layout.render_tree_top = layout.render_tree_area.y + 8.0F;
    layout.tree_row_height = 16.0F;

    const auto raw_rows = static_cast<std::size_t>(
        std::max(0.0F, std::floor((layout.tree_area.height - 14.0F) / layout.tree_row_height)));
    const std::size_t max_rows = std::max<std::size_t>(1, raw_rows);
    layout.visible_count = std::min(entry_count, max_rows);
    layout.render_visible_count = std::min(render_entry_count, max_rows);

    if (entry_count <= layout.visible_count) {
        layout.visible_start = 0;
    } else {
        const std::size_t center = layout.visible_count / 2;
        std::size_t start = selected_index > center ? selected_index - center : 0;
        if (start + layout.visible_count > entry_count) {
            start = entry_count - layout.visible_count;
        }
        layout.visible_start = start;
    }

    if (render_entry_count <= layout.render_visible_count) {
        layout.render_visible_start = 0;
    } else {
        const std::size_t center = layout.render_visible_count / 2;
        std::size_t start = render_selected_index > center ? render_selected_index - center : 0;
        if (start + layout.render_visible_count > render_entry_count) {
            start = render_entry_count - layout.render_visible_count;
        }
        layout.render_visible_start = start;
    }
    return layout;
}

std::size_t compute_visible_history_start(std::size_t history_count,
                                          std::size_t selected_index,
                                          std::size_t max_visible) {
    if (history_count <= max_visible) {
        return 0;
    }
    const std::size_t center = max_visible / 2;
    std::size_t start = selected_index > center ? selected_index - center : 0;
    if (start + max_visible > history_count) {
        start = history_count - max_visible;
    }
    return start;
}

uint64_t frame_id_at_timeline_point(std::span<const FrameDiagnostics> history,
                                    uint64_t selected_frame_id,
                                    const InspectorPanelLayout& layout,
                                    Point point) {
    if (history.empty() || !layout.timeline_area.contains(point)) {
        return 0;
    }

    const std::size_t max_visible = std::min<std::size_t>(history.size(), 24);
    const std::size_t selected_index = selected_history_index(history, selected_frame_id);
    const std::size_t visible_start =
        compute_visible_history_start(history.size(), selected_index, max_visible);
    const float gap = 3.0F;
    const float available_width = layout.timeline_area.width - gap * (max_visible - 1);
    if (available_width <= 0.0F) {
        return history.back().frame_id;
    }
    const float bar_width = available_width / static_cast<float>(max_visible);
    const float relative_x = point.x - layout.timeline_area.x;
    if (relative_x < 0.0F) {
        return 0;
    }
    const float stride = bar_width + gap;
    const auto slot = static_cast<std::size_t>(std::floor(relative_x / stride));
    if (slot >= max_visible) {
        return 0;
    }
    const std::size_t history_index = visible_start + slot;
    if (history_index >= history.size()) {
        return 0;
    }
    return history[history_index].frame_id;
}

void append_frame_hud_lines(std::vector<std::string>& lines, const FrameDiagnostics& frame) {
    std::ostringstream total;
    total << std::fixed << std::setprecision(2);
    total << "Frame " << frame.frame_id << "  total " << frame.total_ms << " ms";
    lines.push_back(total.str());

    std::ostringstream phases;
    phases << std::fixed << std::setprecision(2);
    phases << "layout " << frame.layout_ms << "  snapshot " << frame.snapshot_ms << "  render "
           << frame.render_ms << "  present " << frame.present_ms;
    lines.push_back(phases.str());

    std::ostringstream counts;
    counts << "widgets " << frame.widget_count << "  nodes " << frame.render_node_count
           << "  dirty " << frame.dirty_widget_count;
    lines.push_back(counts.str());

    std::ostringstream invalidation;
    invalidation << "redraw req " << frame.redraw_request_count << "  layout req "
                 << frame.layout_request_count << "  layout pass "
                 << (frame.had_layout ? "yes" : "no");
    lines.push_back(invalidation.str());

    if (frame.render_hotspot_counters.gpu_present_path != GpuPresentPath::None) {
        std::ostringstream gpu_line;
        gpu_line << "gpu " << gpu_present_path_name(frame.render_hotspot_counters.gpu_present_path)
                 << "  "
                 << gpu_present_tradeoff_name(frame.render_hotspot_counters.gpu_present_tradeoff)
                 << "  draws " << frame.render_hotspot_counters.gpu_draw_call_count << "  px "
                 << frame.render_hotspot_counters.gpu_estimated_draw_pixel_count << "/"
                 << frame.render_hotspot_counters.gpu_viewport_pixel_count << "  replay "
                 << frame.render_hotspot_counters.gpu_replayed_command_count << "  skip "
                 << frame.render_hotspot_counters.gpu_skipped_command_count;
        lines.push_back(gpu_line.str());
    }
}

void append_frame_detail_lines(std::vector<std::string>& lines, const FrameDiagnostics& frame) {
    std::ostringstream title;
    title << std::fixed << std::setprecision(2);
    title << "Frame " << frame.frame_id << "  total " << frame.total_ms << " ms";
    lines.push_back(title.str());

    std::ostringstream queue;
    queue << std::fixed << std::setprecision(2);
    queue << "queued " << frame.queue_delay_ms << " ms  start " << frame.started_at_ms;
    lines.push_back(queue.str());

    if (frame.request_reasons.empty()) {
        lines.push_back("request reasons: (none)");
    } else {
        lines.push_back("request reasons:");
        for (const auto reason : frame.request_reasons) {
            lines.push_back("  - " + std::string(frame_request_reason_name(reason)));
        }
    }

    if (frame.widget_hotspot_totals.text_measure_count > 0 ||
        frame.render_hotspot_counters.text_node_count > 0) {
        std::ostringstream text_line;
        text_line << "text: measure " << frame.widget_hotspot_totals.text_measure_count
                  << "  nodes " << frame.render_hotspot_counters.text_node_count << "  shape "
                  << frame.render_hotspot_counters.text_shape_count << "  cache hit "
                  << frame.render_hotspot_counters.text_shape_cache_hit_count << "  tex hit "
                  << frame.render_hotspot_counters.text_texture_cache_hit_count << "  tex up "
                  << frame.render_hotspot_counters.text_texture_upload_count;
        lines.push_back(text_line.str());
    }

    if (frame.widget_hotspot_totals.image_snapshot_count > 0 ||
        frame.render_hotspot_counters.image_node_count > 0) {
        std::ostringstream image_line;
        image_line << "image: snapshot " << frame.widget_hotspot_totals.image_snapshot_count
                   << "  nodes " << frame.render_hotspot_counters.image_node_count << "  src px "
                   << frame.render_hotspot_counters.image_source_pixel_count << "  tex hit "
                   << frame.render_hotspot_counters.image_texture_cache_hit_count << "  tex up "
                   << frame.render_hotspot_counters.image_texture_upload_count;
        lines.push_back(image_line.str());
    }

    if (frame.widget_hotspot_totals.model_sync_count > 0) {
        std::ostringstream model_line;
        model_line << "model: sync " << frame.widget_hotspot_totals.model_sync_count << "  make "
                   << frame.widget_hotspot_totals.model_row_materialize_count << "  reuse "
                   << frame.widget_hotspot_totals.model_row_reuse_count << "  drop "
                   << frame.widget_hotspot_totals.model_row_dispose_count;
        lines.push_back(model_line.str());
    }

    if (frame.render_hotspot_counters.gpu_present_path != GpuPresentPath::None) {
        std::ostringstream gpu_line;
        gpu_line << "gpu present: "
                 << gpu_present_path_name(frame.render_hotspot_counters.gpu_present_path) << "  "
                 << gpu_present_tradeoff_name(frame.render_hotspot_counters.gpu_present_tradeoff)
                 << "  draws " << frame.render_hotspot_counters.gpu_draw_call_count << "  regions "
                 << frame.render_hotspot_counters.gpu_present_region_count << "  copies "
                 << frame.render_hotspot_counters.gpu_swapchain_copy_count << "  draw px "
                 << frame.render_hotspot_counters.gpu_estimated_draw_pixel_count << "  viewport px "
                 << frame.render_hotspot_counters.gpu_viewport_pixel_count << "  replay "
                 << frame.render_hotspot_counters.gpu_replayed_command_count << "  skip "
                 << frame.render_hotspot_counters.gpu_skipped_command_count;
        lines.push_back(gpu_line.str());
    }
}

double trace_event_end_ms(const TraceEvent& event) {
    return event.timestamp_ms + event.duration_ms;
}

bool trace_event_overlaps_frame(const TraceEvent& event, const FrameDiagnostics& frame) {
    const double frame_start_ms = frame.requested_at_ms;
    const double frame_end_ms = frame.started_at_ms + frame.total_ms;
    return trace_event_end_ms(event) >= frame_start_ms && event.timestamp_ms <= frame_end_ms;
}

std::vector<TraceEvent> collect_frame_runtime_events(const FrameDiagnostics& frame,
                                                     std::span<const TraceEvent> events) {
    std::vector<TraceEvent> matched;
    matched.reserve(events.size());
    for (const auto& event : events) {
        if (trace_event_overlaps_frame(event, frame)) {
            matched.push_back(event);
        }
    }
    return matched;
}

void append_frame_runtime_event_lines(std::vector<std::string>& lines,
                                      const FrameDiagnostics& frame,
                                      std::span<const TraceEvent> events) {
    const auto matched = collect_frame_runtime_events(frame, events);
    if (matched.empty()) {
        lines.push_back("runtime events: (none)");
        return;
    }

    lines.push_back("runtime events:");
    for (const auto& event : matched) {
        std::ostringstream summary;
        summary << "  - " << event.name;
        if (!event.category.empty()) {
            summary << " [" << event.category << "]";
        }
        summary << " " << std::fixed << std::setprecision(2) << event.duration_ms << " ms";
        lines.push_back(truncate_for_overlay(summary.str(), 48));
        if (!event.detail.empty()) {
            lines.push_back("    " + truncate_for_overlay(event.detail, 44));
        }
    }
}

void append_widget_panel_lines(std::vector<std::string>& lines,
                               const Widget* widget,
                               const Widget* focused_widget,
                               const Widget* hovered_widget,
                               const Widget* pressed_widget) {
    if (widget == nullptr) {
        lines.push_back("No widget selected");
        lines.push_back("Use Ctrl+Shift+P to enable picker.");
        return;
    }

    const auto rect = widget->allocation();
    lines.push_back(truncate_for_overlay(debug_type_name(*widget), 38));
    if (!widget->debug_name().empty()) {
        lines.push_back("name: " + truncate_for_overlay(std::string(widget->debug_name()), 31));
    }

    {
        std::ostringstream allocation;
        allocation << "rect: " << static_cast<int>(rect.x) << ", " << static_cast<int>(rect.y)
                   << "  " << static_cast<int>(rect.width) << "x" << static_cast<int>(rect.height);
        lines.push_back(allocation.str());
    }

    {
        std::ostringstream flags;
        flags << "visible " << (widget->is_visible() ? "yes" : "no") << "  sensitive "
              << (widget->is_sensitive() ? "yes" : "no") << "  focusable "
              << (widget->is_focusable() ? "yes" : "no");
        lines.push_back(flags.str());
    }

    {
        std::ostringstream focus;
        focus << "focus owner " << (&*widget == focused_widget ? "yes" : "no") << "  hovered "
              << (&*widget == hovered_widget ? "yes" : "no") << "  pressed "
              << (&*widget == pressed_widget ? "yes" : "no");
        lines.push_back(focus.str());
    }

    {
        std::ostringstream sizing;
        sizing << "size: h " << size_policy_name(widget->horizontal_size_policy()) << " x"
               << static_cast<int>(widget->horizontal_stretch()) << "  v "
               << size_policy_name(widget->vertical_size_policy()) << " x"
               << static_cast<int>(widget->vertical_stretch());
        lines.push_back(sizing.str());
    }

    {
        std::ostringstream invalidation;
        invalidation << "invalidation: redraw "
                     << (widget->debug_pending_redraw() ? "pending" : "clean") << "  layout "
                     << (widget->debug_pending_layout() ? "pending" : "clean");
        if (widget->retain_size_when_hidden()) {
            invalidation << "  retain hidden yes";
        }
        lines.push_back(invalidation.str());
    }

    if (const auto* accessible = widget->accessible(); accessible != nullptr) {
        std::ostringstream accessibility;
        accessibility << "a11y role " << detail::accessible_role_name(accessible->role());
        if (!accessible->name().empty()) {
            accessibility << "  name " << truncate_for_overlay(std::string(accessible->name()), 18);
        }
        if (accessible->is_hidden()) {
            accessibility << "  hidden yes";
        }
        lines.push_back(accessibility.str());
        if (!accessible->value().empty()) {
            lines.push_back("a11y value: " +
                            truncate_for_overlay(std::string(accessible->value()), 26));
        }
        if (!accessible->description().empty()) {
            lines.push_back("a11y desc: " +
                            truncate_for_overlay(std::string(accessible->description()), 27));
        }
        if (!accessible->actions().empty()) {
            std::ostringstream actions;
            actions << "a11y actions:";
            for (const auto action : accessible->actions()) {
                actions << " " << accessible_action_name(action);
            }
            lines.push_back(actions.str());
        }
        if (!accessible->relations().empty()) {
            for (const auto& relation : accessible->relations()) {
                lines.push_back(
                    "a11y rel: " +
                    truncate_for_overlay(std::string(accessible_relation_kind_name(relation.kind)) +
                                             " " + relation.target_debug_name,
                                         28));
            }
        }
    }

    if (widget->debug_has_last_measure()) {
        const auto constraints = widget->debug_last_measure_constraints();
        std::ostringstream constraint_line;
        constraint_line << "constraints: min " << format_debug_scalar(constraints.min_width) << "x"
                        << format_debug_scalar(constraints.min_height) << "  max "
                        << format_debug_scalar(constraints.max_width) << "x"
                        << format_debug_scalar(constraints.max_height);
        lines.push_back(constraint_line.str());

        const auto request = widget->debug_last_size_request();
        std::ostringstream request_line;
        request_line << "request: min " << format_debug_scalar(request.minimum_width) << "x"
                     << format_debug_scalar(request.minimum_height) << "  nat "
                     << format_debug_scalar(request.natural_width) << "x"
                     << format_debug_scalar(request.natural_height);
        lines.push_back(request_line.str());
    }

    {
        const auto counters = widget->debug_hotspot_counters();
        std::ostringstream hotspot;
        hotspot << "measure " << counters.measure_count << "  allocate " << counters.allocate_count
                << "  snapshot " << counters.snapshot_count;
        lines.push_back(hotspot.str());

        if (counters.text_measure_count > 0 || counters.image_snapshot_count > 0) {
            std::ostringstream content_hotspot;
            content_hotspot << "text measure " << counters.text_measure_count << "  image snap "
                            << counters.image_snapshot_count;
            lines.push_back(content_hotspot.str());
        }

        if (counters.model_sync_count > 0) {
            std::ostringstream model_hotspot;
            model_hotspot << "model sync " << counters.model_sync_count << "  make "
                          << counters.model_row_materialize_count << "  reuse "
                          << counters.model_row_reuse_count << "  drop "
                          << counters.model_row_dispose_count;
            lines.push_back(model_hotspot.str());
        }
    }

    {
        std::ostringstream state;
        state << "state: " << static_cast<uint32_t>(widget->state_flags());
        lines.push_back(state.str());
    }

    std::string classes = "classes: ";
    const auto style_classes = widget->style_classes();
    if (style_classes.empty()) {
        classes += "(none)";
    } else {
        for (std::size_t index = 0; index < style_classes.size(); ++index) {
            if (index > 0) {
                classes += ' ';
            }
            classes += ".";
            classes += style_classes[index];
        }
    }
    lines.push_back(truncate_for_overlay(classes, 40));
}

std::string join_detail_lines(std::span<const std::string> lines) {
    std::ostringstream out;
    for (std::size_t index = 0; index < lines.size(); ++index) {
        if (index > 0) {
            out << "\n";
        }
        out << lines[index];
    }
    return out.str();
}

Result<void> save_text_file(std::string_view path, std::string_view text) {
    std::ofstream out(std::string(path), std::ios::binary);
    if (!out.is_open()) {
        return Unexpected(std::string("failed to open file for writing: ") + std::string(path));
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out.good()) {
        return Unexpected(std::string("failed to write file: ") + std::string(path));
    }
    return {};
}

Result<void> ensure_directory_exists(std::string_view path) {
    std::error_code error;
    const auto dir = std::filesystem::path(path);
    if (dir.empty()) {
        return Unexpected(std::string("debug bundle directory path is empty"));
    }
    std::filesystem::create_directories(dir, error);
    if (error) {
        return Unexpected("failed to create directory: " + dir.string());
    }
    return {};
}

Result<void>
save_ppm_file(std::string_view path, const uint8_t* rgba_pixels, int width, int height) {
    if (rgba_pixels == nullptr || width <= 0 || height <= 0) {
        return Unexpected(std::string("no readable frame buffer available for screenshot"));
    }

    std::ofstream out(std::string(path), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return Unexpected(std::string("failed to open file for writing: ") + std::string(path));
    }

    out << "P6\n" << width << " " << height << "\n255\n";
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto index = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                                static_cast<std::size_t>(x)) *
                               4U;
            const char rgb[3] = {
                static_cast<char>(rgba_pixels[index]),
                static_cast<char>(rgba_pixels[index + 1]),
                static_cast<char>(rgba_pixels[index + 2]),
            };
            out.write(rgb, 3);
        }
    }

    if (!out.good()) {
        return Unexpected(std::string("failed to write file: ") + std::string(path));
    }
    return {};
}

Result<void> copy_text_to_application_clipboard(std::string text) {
    if (auto* app = Application::instance(); app != nullptr) {
        app->set_clipboard_text(std::move(text));
        return {};
    }
    return Unexpected(std::string("no running Application for clipboard copy"));
}

std::string format_widget_panel_text(const Widget* widget,
                                     const Widget* focused_widget,
                                     const Widget* hovered_widget,
                                     const Widget* pressed_widget) {
    std::vector<std::string> lines;
    append_widget_panel_lines(lines, widget, focused_widget, hovered_widget, pressed_widget);
    return join_detail_lines(lines);
}

void append_selected_render_node_lines(std::vector<std::string>& lines,
                                       const RenderSnapshotNode* selected_render_node) {
    if (selected_render_node == nullptr) {
        lines.push_back("No render node selected");
        return;
    }

    lines.push_back("render node:");
    lines.push_back(selected_render_node->kind);
    if (!selected_render_node->detail.empty()) {
        lines.push_back(selected_render_node->detail);
    }

    {
        std::ostringstream bounds;
        bounds << "rect: " << static_cast<int>(selected_render_node->bounds.x) << ", "
               << static_cast<int>(selected_render_node->bounds.y) << "  "
               << static_cast<int>(selected_render_node->bounds.width) << "x"
               << static_cast<int>(selected_render_node->bounds.height);
        lines.push_back(bounds.str());
    }
    if (!selected_render_node->source_widget_label.empty()) {
        lines.push_back("widget: " + selected_render_node->source_widget_label);
    }
    {
        std::ostringstream children;
        children << "children: " << selected_render_node->children.size();
        lines.push_back(children.str());
    }
}

std::string format_selected_render_node_text(const RenderSnapshotNode* selected_render_node) {
    std::vector<std::string> lines;
    append_selected_render_node_lines(lines, selected_render_node);
    return join_detail_lines(lines);
}

std::string format_selected_frame_summary_text(const FrameDiagnostics& frame,
                                               std::span<const TraceEvent> events) {
    std::vector<std::string> lines;
    append_frame_detail_lines(lines, frame);
    append_frame_runtime_event_lines(lines, frame, events);
    {
        std::ostringstream render_summary;
        render_summary << "render nodes: " << frame.render_snapshot_node_count;
        lines.push_back(render_summary.str());
    }
    return join_detail_lines(lines);
}

void draw_widget_bounds_overlay(SnapshotContext& ctx,
                                const Widget& widget,
                                Widget* hovered_widget,
                                Widget* focused_widget,
                                const std::vector<Widget*>& dirty_widgets,
                                bool draw_layout_bounds,
                                bool draw_dirty_widgets) {
    const auto rect = widget.allocation();
    if (rect.width <= 0.0F || rect.height <= 0.0F) {
        return;
    }

    const bool is_hovered = (&widget == hovered_widget);
    const bool is_focused = (&widget == focused_widget);
    const bool is_dirty =
        std::find(dirty_widgets.begin(), dirty_widgets.end(), &widget) != dirty_widgets.end();

    if (draw_dirty_widgets && is_dirty) {
        ctx.add_rounded_rect(rect, Color{0.98F, 0.61F, 0.16F, 0.10F}, 5.0F);
        ctx.add_border(rect, Color{0.96F, 0.58F, 0.08F, 0.65F}, 2.0F, 5.0F);
    }

    if (draw_layout_bounds) {
        Color border = Color{0.19F, 0.54F, 0.95F, 0.62F};
        float thickness = 1.0F;
        if (is_hovered) {
            border = Color{0.16F, 0.73F, 0.69F, 0.85F};
            thickness = 2.0F;
        }
        if (is_focused) {
            border = Color{0.15F, 0.48F, 0.47F, 0.95F};
            thickness = 2.0F;
        }
        ctx.add_border(rect, border, thickness, 4.0F);
    }

    for (const auto& child : widget.children()) {
        if (child != nullptr && child->is_visible()) {
            draw_widget_bounds_overlay(ctx,
                                       *child,
                                       hovered_widget,
                                       focused_widget,
                                       dirty_widgets,
                                       draw_layout_bounds,
                                       draw_dirty_widgets);
        }
    }
}

} // namespace

Window::Window(WindowConfig config) : impl_(std::make_unique<Impl>()) {
    impl_->config = std::move(config);
    impl_->renderer = create_renderer(RendererBackend::Software);
    impl_->text_shaper = TextShaper::create();
    if (impl_->renderer != nullptr && impl_->text_shaper) {
        impl_->renderer->set_text_shaper(impl_->text_shaper.get());
    }
    if (auto* app = Application::instance(); app != nullptr) {
        // Seed the shaper with the platform-configured default font families so
        // the generic "System"/"monospace" families resolve to the GNOME UI font
        // (e.g. Adwaita Sans) rather than fontconfig's generic sans-serif.
        impl_->system_preferences = app->system_preferences();
        apply_system_font_preferences_to_shaper(impl_->system_preferences);

        // System preferences (color-scheme, contrast, motion, accent color, text scale) can change
        // at any time. The Application already re-resolves Theme::active() before emitting this
        // signal; the Window's job is to force a layout pass (text scale may shift metrics) and a
        // full redraw so every widget reads from the new theme.
        impl_->system_preferences_subscription = ScopedConnection(
            app->on_system_preferences_changed().connect([this](const SystemPreferences& prefs) {
                impl_->system_preferences = prefs;
                apply_system_font_preferences_to_shaper(prefs);
                impl_->needs_layout = true;
                request_frame(FrameRequestReason::SystemPreferencesChanged);
            }));
        impl_->theme_selection_subscription = ScopedConnection(
            app->on_theme_selection_changed().connect([this](const ThemeSelection&) {
                // Density and font changes affect geometry as well as pixels.
                // A layout frame also invalidates cached snapshots and damage.
                invalidate_layout();
            }));
    }
    NK_LOG_DEBUG("Window", "Window created");
}

Window::~Window() {
    if (impl_) {
        *impl_->alive = false;
#ifdef __APPLE__
        if (auto* app = Application::instance(); app != nullptr && app->has_platform_backend()) {
            if (auto* backend = dynamic_cast<MacosBackend*>(&app->platform_backend());
                backend != nullptr && impl_->surface != nullptr) {
                backend->cancel_frames(*impl_->surface);
            }
        }
#endif
        // Tear the widget tree and overlays down here, while impl_ is still
        // alive: widget destructors purge dirty-list bookkeeping through this
        // Window. Once the impl_ member's own destruction starts, unique_ptr
        // nulls it before ~Impl runs, and purge must tolerate that instead.
        impl_->window_destroying = true;
        impl_->focused_widget = nullptr;
        impl_->hovered_widget = nullptr;
        impl_->pressed_widget = nullptr;
        if (impl_->child) {
            impl_->child->set_host_window(nullptr);
        }
        for (auto& overlay : impl_->overlays) {
            if (overlay.widget) {
                overlay.widget->set_host_window(nullptr);
            }
        }
        impl_->child.reset();
        impl_->overlays.clear();
    }
    NK_LOG_DEBUG("Window", "Window destroyed");
}

void Window::set_title(std::string_view title) {
    impl_->config.title = std::string(title);
    if (impl_->surface) {
        impl_->surface->set_title(title);
    }
}

std::string_view Window::title() const {
    return impl_->config.title;
}

void Window::resize(int width, int height) {
    impl_->config.width = width;
    impl_->config.height = height;
    if (impl_->surface) {
        impl_->surface->resize(width, height);
    }
    impl_->needs_layout = true;
    impl_->resize_signal.emit(width, height);
    request_frame(FrameRequestReason::Resize);
}

bool Window::is_resizable() const {
    return impl_->config.resizable;
}

Size Window::size() const {
    if (impl_->surface) {
        return impl_->surface->size();
    }
    return {static_cast<float>(impl_->config.width), static_cast<float>(impl_->config.height)};
}

float Window::scale_factor() const {
    return impl_->surface != nullptr ? impl_->surface->scale_factor() : 1.0F;
}

Size Window::framebuffer_size() const {
    if (impl_->surface != nullptr) {
        return impl_->surface->framebuffer_size();
    }
    const auto logical = size();
    const auto scale = scale_factor();
    return {
        std::round(logical.width * scale),
        std::round(logical.height * scale),
    };
}

void Window::set_child(std::shared_ptr<Widget> child) {
    if (impl_->child == child) {
        return;
    }
    if (child) {
        child->require_detached();
    }
    // Remove the root from the input scope before notifying focus listeners.
    // A listener can install another root or close the window.
    if (auto old = std::move(impl_->child)) {
        auto alive = impl_->alive;
        old->set_host_window(nullptr);
        if (!*alive || impl_->child) {
            return;
        }
    }
    impl_->child = std::move(child);
    if (impl_->child) {
        impl_->child->set_host_window(this);
    }
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::ChildChanged);
}

Widget* Window::child() const {
    return impl_->child.get();
}

void Window::set_action_group(std::shared_ptr<ActionGroup> actions) {
    impl_->actions = std::move(actions);
}

ActionGroup* Window::action_group() const {
    return impl_->actions.get();
}

void Window::add_shortcut(ShortcutBinding binding, std::shared_ptr<Widget> scope) {
    const bool scoped = scope != nullptr;
    impl_->shortcuts.push_back({std::move(binding), scope, scoped});
}

void Window::clear_shortcuts() {
    impl_->shortcuts.clear();
}

bool Window::dispatch_shortcut(const KeyEvent& event) {
    if (event.type != KeyEvent::Type::Press || event.key == KeyCode::Unknown) {
        return false;
    }

    Widget* modal = nullptr;
    for (auto it = impl_->overlays.rbegin(); it != impl_->overlays.rend(); ++it) {
        if (it->modal && it->widget && it->widget->is_visible()) {
            modal = it->widget.get();
            break;
        }
    }

    const Impl::InstalledShortcut* selected = nullptr;
    auto selected_distance = std::numeric_limits<std::size_t>::max();
    for (auto it = impl_->shortcuts.rbegin(); it != impl_->shortcuts.rend(); ++it) {
        const auto& binding = it->binding;
        if (binding.shortcut.key_code != static_cast<int>(event.key) ||
            binding.shortcut.modifiers != event.modifiers) {
            continue;
        }
        auto distance = std::numeric_limits<std::size_t>::max();
        if (it->scoped) {
            const auto scope = it->scope.lock();
            if (!accepts_input(scope.get())) {
                continue;
            }
            distance = 0;
            auto* focused = impl_->focused_widget;
            while (focused && focused != scope.get()) {
                ++distance;
                focused = focused->parent();
            }
            if (!focused) {
                continue;
            }
        } else if (modal) {
            continue;
        }
        if (!selected || distance < selected_distance) {
            selected = &*it;
            selected_distance = distance;
        }
    }

    if (!selected) {
        return false;
    }
    // Resolve shared ownership before callbacks may replace the registry,
    // clear shortcuts, detach the focus subtree, or destroy the window.
    const bool repeat_allowed = selected->binding.allow_repeat;
    auto action = impl_->actions ? impl_->actions->find(selected->binding.action_name) : nullptr;
    if (action && (!event.is_repeat || repeat_allowed)) {
        action->activate();
    }
    return true;
}

void Window::present() {
    // Create native surface if we have a platform backend.
    const bool surface_was_null = impl_->surface == nullptr;
    if (!impl_->surface) {
        auto* app = Application::instance();
        if (app && app->has_platform_backend()) {
            // Seed the Wayland app_id from the application config so the compositor
            // can group windows and match a .desktop entry. A caller-provided value
            // (e.g. for a window belonging to a different app) takes precedence.
            if (impl_->config.app_id.empty()) {
                impl_->config.app_id = std::string(app->app_id());
            }
            impl_->surface = app->platform_backend().create_surface(impl_->config, *this);
        }
    }
    if (surface_was_null && impl_->surface && impl_->native_toolbar.has_value()) {
        impl_->surface->set_native_toolbar(&*impl_->native_toolbar);
        sync_native_toolbar_state();
    }

    const auto preferred_backend = select_renderer_backend(impl_->surface.get());
    if (impl_->renderer == nullptr || impl_->renderer->backend() != preferred_backend) {
        auto renderer = create_renderer(preferred_backend);
        if (renderer == nullptr) {
            renderer = create_renderer(RendererBackend::Software);
        }
        if (renderer != nullptr) {
            if (impl_->text_shaper) {
                renderer->set_text_shaper(impl_->text_shaper.get());
            }
            if (impl_->surface == nullptr || renderer->attach_surface(*impl_->surface)) {
                impl_->renderer = std::move(renderer);
            }
        }
    } else if (impl_->renderer != nullptr && impl_->surface != nullptr) {
        (void)impl_->renderer->attach_surface(*impl_->surface);
    }

    impl_->visible = true;

    if (impl_->surface) {
        impl_->surface->show();
        impl_->surface->set_cursor_shape(impl_->current_cursor_shape);
    }

    impl_->needs_layout = true;
    request_frame(FrameRequestReason::Present);
    if (impl_->child) {
        impl_->child->dispatch_host_window_notice();
    }

    NK_LOG_INFO("Window", "Window presented");
}

void Window::hide() {
    impl_->visible = false;
    if (impl_->surface) {
        impl_->surface->hide();
    }
    if (impl_->child) {
        impl_->child->dispatch_host_window_notice();
    }
}

void Window::close() {
    // A close handler may drop the last Window reference; ~Window clears the
    // alive token before freeing impl_, so re-check it before touching members
    // again instead of using a dangling impl_.
    const auto alive = impl_->alive;
    impl_->close_requested.emit();
    if (!*alive) {
        return;
    }
    hide();
}

void Window::request_close() {
    if (impl_->close_policy && !impl_->close_policy()) {
        NK_LOG_INFO("Window", "Close request vetoed by close policy");
        return;
    }
    close();
}

void Window::set_close_policy(std::function<bool()> policy) {
    impl_->close_policy = std::move(policy);
}

bool Window::is_visible() const {
    return impl_->visible;
}

bool Window::is_focused() const {
    return impl_->window_focused;
}

void Window::set_fullscreen(bool fullscreen) {
    if (impl_->surface) {
        impl_->surface->set_fullscreen(fullscreen);
    }
}

bool Window::is_fullscreen() const {
    if (impl_->surface) {
        return impl_->surface->is_fullscreen();
    }
    return false;
}

void Window::minimize() {
    if (impl_->surface) {
        impl_->surface->minimize();
    }
}

void Window::toggle_maximize() {
    if (impl_->surface) {
        impl_->surface->toggle_maximize();
    }
}

bool Window::is_maximized() const {
    if (impl_->surface) {
        return impl_->surface->is_maximized();
    }
    return false;
}

bool Window::uses_client_side_decorations() const {
    if (impl_->surface) {
        return impl_->surface->uses_client_side_decorations();
    }
    return impl_->config.decorated && impl_->config.titlebar_style != TitlebarStyle::Regular;
}

void Window::set_titlebar_style(TitlebarStyle style) {
    if (impl_->config.titlebar_style == style) {
        return;
    }
    impl_->config.titlebar_style = style;
    if (impl_->surface) {
        impl_->surface->set_titlebar_style(style);
    }
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::SystemPreferencesChanged);
}

TitlebarStyle Window::titlebar_style() const {
    return impl_->config.titlebar_style;
}

void Window::set_native_toolbar(NativeToolbarConfig config) {
    const auto can_activate = [this, alive = impl_->alive] {
        return *alive &&
               std::none_of(impl_->overlays.begin(), impl_->overlays.end(), [](const auto& entry) {
                   return entry.modal && entry.widget != nullptr && entry.widget->is_visible();
               });
    };
    for (auto& item : config.items) {
        if (item.on_activate) {
            item.on_activate = [can_activate, activate = std::move(item.on_activate)] {
                if (can_activate()) {
                    activate();
                }
            };
        }
        if (item.on_search_submit) {
            item.on_search_submit =
                [can_activate, submit = std::move(item.on_search_submit)](std::string_view query) {
                    if (can_activate()) {
                        submit(query);
                    }
                };
        }
    }
    impl_->native_toolbar = std::move(config);
    if (impl_->surface) {
        impl_->surface->set_native_toolbar(&*impl_->native_toolbar);
        sync_native_toolbar_state();
    }
}

void Window::sync_native_toolbar_state() {
    if (impl_->surface) {
        const bool blocked =
            std::any_of(impl_->overlays.begin(), impl_->overlays.end(), [](const auto& entry) {
                return entry.modal && entry.widget != nullptr && entry.widget->is_visible();
            });
        impl_->surface->set_native_toolbar_blocked(blocked);
    }
}

void Window::clear_native_toolbar() {
    if (!impl_->native_toolbar.has_value()) {
        return;
    }
    impl_->native_toolbar.reset();
    if (impl_->surface) {
        impl_->surface->set_native_toolbar(nullptr);
    }
}

bool Window::has_native_toolbar() const {
    return impl_->native_toolbar.has_value();
}

void Window::perform_window_layout(Rect content_area) {
    if (impl_->child == nullptr) {
        return;
    }

    const auto constraints = Constraints::tight(content_area.size());
    (void)impl_->child->measure_for_diagnostics(constraints);
    impl_->child->allocate(content_area);
    for (auto& overlay : impl_->overlays) {
        if (overlay.widget != nullptr && overlay.widget->is_visible()) {
            overlay.widget->allocate(content_area);
        }
    }
    impl_->needs_layout = false;
}

std::unique_ptr<RenderNode> Window::build_window_debug_render_tree(Size viewport_size,
                                                                   Rect content_area) {
    if (impl_->child == nullptr) {
        return nullptr;
    }

    SnapshotContext snap_ctx(impl_->text_shaper.get());
    snap_ctx.set_debug_annotations_enabled(impl_->debug_overlay_flags != DebugOverlayFlags::None);
    if (content_area.y > 0.0F) {
        // Native chrome (unified titlebar/toolbar) overlaps the surface above
        // the content area. Fill that strip with the theme window background
        // so translucent chrome composites over theme-correct pixels instead
        // of stale framebuffer content.
        Color strip_color = Color::from_rgb(248, 249, 252);
        if (const auto theme = Theme::active()) {
            if (const auto* value = theme->token("window-bg");
                value != nullptr && std::holds_alternative<Color>(*value)) {
                strip_color = std::get<Color>(*value);
            }
        }
        snap_ctx.add_color_rect({0.0F, 0.0F, viewport_size.width, content_area.y}, strip_color);
    }
    impl_->child->snapshot_subtree(snap_ctx);
    for (auto& overlay : impl_->overlays) {
        if (overlay.widget != nullptr && overlay.widget->is_visible()) {
            overlay.widget->snapshot_subtree(snap_ctx);
        }
    }

    if (impl_->debug_overlay_flags == DebugOverlayFlags::None) {
        return snap_ctx.take_root();
    }

    snap_ctx.push_overlay_container({0.0F, 0.0F, viewport_size.width, viewport_size.height});

    const bool draw_layout_bounds =
        has_debug_overlay_flag(impl_->debug_overlay_flags, DebugOverlayFlags::LayoutBounds);
    const bool draw_dirty_widgets =
        has_debug_overlay_flag(impl_->debug_overlay_flags, DebugOverlayFlags::DirtyWidgets);
    const bool draw_inspector_panel =
        has_debug_overlay_flag(impl_->debug_overlay_flags, DebugOverlayFlags::InspectorPanel);

    if (draw_layout_bounds || draw_dirty_widgets) {
        draw_widget_bounds_overlay(snap_ctx,
                                   *impl_->child,
                                   impl_->hovered_widget,
                                   impl_->focused_widget,
                                   impl_->dirty_widgets,
                                   draw_layout_bounds,
                                   draw_dirty_widgets);
        for (const auto& overlay : impl_->overlays) {
            if (overlay.widget != nullptr && overlay.widget->is_visible()) {
                draw_widget_bounds_overlay(snap_ctx,
                                           *overlay.widget,
                                           impl_->hovered_widget,
                                           impl_->focused_widget,
                                           impl_->dirty_widgets,
                                           draw_layout_bounds,
                                           draw_dirty_widgets);
            }
        }
    }

    if (draw_inspector_panel) {
        const auto* selected_frame =
            selected_history_frame(impl_->frame_history, impl_->debug_selected_frame_id);
        const auto* selected_render_node =
            selected_render_node_from_frame(selected_frame, impl_->debug_selected_render_path);
        if (selected_render_node != nullptr) {
            Rect render_rect = selected_render_node->bounds;
            if ((render_rect.width <= 0.0F || render_rect.height <= 0.0F) &&
                !selected_render_node->source_widget_label.empty()) {
                if (auto* source_widget = inspector().debug_selected_render_widget();
                    source_widget != nullptr) {
                    render_rect = source_widget->allocation();
                }
            }
            if (render_rect.width > 0.0F && render_rect.height > 0.0F) {
                snap_ctx.add_rounded_rect(render_rect, Color{0.95F, 0.71F, 0.18F, 0.10F}, 8.0F);
                snap_ctx.add_border(render_rect, Color{0.95F, 0.71F, 0.18F, 0.92F}, 2.0F, 8.0F);
            }
        }

        if (impl_->debug_selected_widget != nullptr) {
            const auto rect = impl_->debug_selected_widget->allocation();
            snap_ctx.add_rounded_rect(rect, Color{0.17F, 0.74F, 0.70F, 0.10F}, 6.0F);
            snap_ctx.add_border(rect, Color{0.14F, 0.73F, 0.67F, 0.95F}, 3.0F, 6.0F);
        }
    }

    if (has_debug_overlay_flag(impl_->debug_overlay_flags, DebugOverlayFlags::FrameHud)) {
        std::vector<std::string> lines;
        const FrameDiagnostics& hud_frame = impl_->frame_history.empty()
                                                ? impl_->last_frame_diagnostics
                                                : impl_->frame_history.back();
        append_frame_hud_lines(lines, hud_frame);
        const Rect hud_rect{12.0F, 12.0F, 316.0F, 110.0F};
        snap_ctx.add_rounded_rect(hud_rect, Color{0.10F, 0.12F, 0.15F, 0.80F}, 10.0F);
        snap_ctx.add_border(hud_rect, Color{0.82F, 0.85F, 0.90F, 0.40F}, 1.0F, 10.0F);
        FontDescriptor font{
            .family = {},
            .size = 12.0F,
            .weight = FontWeight::Medium,
        };
        float y = hud_rect.y + 12.0F;
        for (const auto& line : lines) {
            snap_ctx.add_text({hud_rect.x + 12.0F, y}, line, Color{1.0F, 1.0F, 1.0F, 1.0F}, font);
            y += 18.0F;
        }
    }

    if (draw_inspector_panel) {
        std::vector<std::shared_ptr<Widget>> overlay_widgets;
        overlay_widgets.reserve(impl_->overlays.size());
        for (const auto& overlay : impl_->overlays) {
            overlay_widgets.push_back(overlay.widget);
        }
        const auto entries = build_inspector_entries(
            impl_->child.get(), overlay_widgets, impl_->debug_widget_filter);
        const auto selected_index = selected_entry_index(entries, impl_->debug_selected_widget);
        const auto* selected_frame =
            selected_history_frame(impl_->frame_history, impl_->debug_selected_frame_id);
        const auto render_entries =
            selected_frame != nullptr
                ? build_render_inspector_entries(selected_frame->render_snapshot)
                : std::vector<RenderInspectorEntry>{};
        const auto render_selected_index =
            selected_render_entry_index(render_entries, impl_->debug_selected_render_path);
        const auto panel_layout =
            compute_inspector_panel_layout(viewport_size,
                                           content_area,
                                           impl_->debug_inspector_presentation,
                                           impl_->debug_detached_inspector_origin,
                                           entries.size(),
                                           selected_index,
                                           render_entries.size(),
                                           render_selected_index);
        const Rect panel_rect = panel_layout.panel;
        const float panel_radius =
            impl_->debug_inspector_presentation == DebugInspectorPresentation::DockedRight
                ? 10.0F
                : (impl_->debug_inspector_presentation == DebugInspectorPresentation::Detached
                       ? 11.0F
                       : 12.0F);
        const Color panel_fill =
            impl_->debug_inspector_presentation == DebugInspectorPresentation::DockedRight
                ? Color{0.09F, 0.11F, 0.14F, 0.96F}
                : (impl_->debug_inspector_presentation == DebugInspectorPresentation::Detached
                       ? Color{0.09F, 0.11F, 0.14F, 0.92F}
                       : Color{0.10F, 0.12F, 0.15F, 0.84F});
        snap_ctx.add_rounded_rect(panel_rect, panel_fill, panel_radius);
        snap_ctx.add_border(panel_rect, Color{0.83F, 0.86F, 0.90F, 0.30F}, 1.0F, panel_radius);
        if (impl_->debug_inspector_presentation == DebugInspectorPresentation::Detached) {
            snap_ctx.add_rounded_rect(
                panel_layout.titlebar_area, Color{0.17F, 0.20F, 0.24F, 0.88F}, 7.0F);
            snap_ctx.add_border(
                panel_layout.titlebar_area, Color{0.88F, 0.91F, 0.96F, 0.18F}, 1.0F, 7.0F);
        }
        snap_ctx.add_rounded_rect(
            panel_layout.timeline_area, Color{0.14F, 0.16F, 0.20F, 0.72F}, 8.0F);
        snap_ctx.add_rounded_rect(panel_layout.tree_area, Color{0.14F, 0.16F, 0.20F, 0.72F}, 8.0F);
        snap_ctx.add_rounded_rect(
            panel_layout.detail_area, Color{0.14F, 0.16F, 0.20F, 0.72F}, 8.0F);

        FontDescriptor title_font{
            .family = {},
            .size = 13.0F,
            .weight = FontWeight::Bold,
        };
        FontDescriptor body_font{
            .family = {},
            .size = 12.0F,
            .weight = FontWeight::Regular,
        };
        snap_ctx.add_text({panel_rect.x + 14.0F, panel_rect.y + 12.0F},
                          "Inspector",
                          Color{1.0F, 1.0F, 1.0F, 1.0F},
                          title_font);
        snap_ctx.add_text(
            {panel_layout.timeline_area.x + 10.0F, panel_layout.timeline_area.y + 8.0F},
            "Frames",
            Color{0.90F, 0.93F, 0.97F, 1.0F},
            title_font);
        snap_ctx.add_text(
            {panel_layout.tree_area.x + 10.0F, panel_layout.tree_area.y + 8.0F},
            impl_->debug_widget_filter.empty()
                ? "Widget Tree"
                : ("Widget Tree [" + truncate_for_overlay(impl_->debug_widget_filter, 16) + "]"),
            Color{0.90F, 0.93F, 0.97F, 1.0F},
            title_font);
        snap_ctx.add_text(
            {panel_layout.render_tree_area.x + 10.0F, panel_layout.render_tree_area.y + 8.0F},
            "Render Tree",
            Color{0.90F, 0.93F, 0.97F, 1.0F},
            title_font);
        snap_ctx.add_text({panel_layout.detail_area.x + 10.0F, panel_layout.detail_area.y + 8.0F},
                          "Details",
                          Color{0.90F, 0.93F, 0.97F, 1.0F},
                          title_font);

        std::vector<std::string> lines;
        if (selected_frame != nullptr) {
            append_frame_detail_lines(lines, *selected_frame);
            if (auto* app = Application::instance()) {
                append_frame_runtime_event_lines(
                    lines, *selected_frame, app->event_loop().debug_trace_events());
            } else {
                lines.push_back("runtime events: unavailable");
            }
            {
                std::ostringstream render_summary;
                render_summary << "render nodes: " << selected_frame->render_snapshot_node_count;
                lines.push_back(render_summary.str());
            }
            if (const auto* selected_render_node = selected_render_node_from_frame(
                    selected_frame, impl_->debug_selected_render_path);
                selected_render_node != nullptr) {
                lines.push_back("render node:");
                lines.push_back(truncate_for_overlay(selected_render_node->kind, 40));
                if (!selected_render_node->detail.empty()) {
                    lines.push_back(truncate_for_overlay(selected_render_node->detail, 40));
                }
                std::ostringstream bounds;
                bounds << "rect: " << static_cast<int>(selected_render_node->bounds.x) << ", "
                       << static_cast<int>(selected_render_node->bounds.y) << "  "
                       << static_cast<int>(selected_render_node->bounds.width) << "x"
                       << static_cast<int>(selected_render_node->bounds.height);
                lines.push_back(bounds.str());
                std::ostringstream children;
                children << "children: " << selected_render_node->children.size();
                lines.push_back(children.str());
            }
        }
        if (impl_->debug_picker_enabled) {
            lines.push_back("Picker: active");
            lines.push_back("Click a widget to select it.");
        } else {
            lines.push_back("Picker: off");
            if (!impl_->debug_widget_filter.empty()) {
                lines.push_back("Widget filter: " +
                                truncate_for_overlay(impl_->debug_widget_filter, 28));
            } else {
                lines.push_back("Widget filter: off");
            }
            lines.push_back("Ctrl+Shift+P picker  Up/Down widgets  Left/Right frames");
            lines.push_back("PageUp/PageDown render tree");
            lines.push_back("Type to filter widgets  Backspace/Escape clear");
            lines.push_back("Ctrl+Shift+D next inspector mode");
            lines.push_back("Ctrl+Shift+W/R/F copy widget/render/frame");
        }
        append_widget_panel_lines(lines,
                                  impl_->debug_selected_widget,
                                  impl_->focused_widget,
                                  impl_->hovered_widget,
                                  impl_->pressed_widget);

        if (!impl_->frame_history.empty()) {
            const std::size_t max_visible = std::min<std::size_t>(impl_->frame_history.size(), 24);
            const std::size_t frame_index =
                selected_history_index(impl_->frame_history, impl_->debug_selected_frame_id);
            const std::size_t visible_start = compute_visible_history_start(
                impl_->frame_history.size(), frame_index, max_visible);
            const float gap = 3.0F;
            const float available_width =
                panel_layout.timeline_area.width - gap * (max_visible - 1);
            const float bar_width = std::max(
                3.0F, available_width / static_cast<float>(std::max<std::size_t>(1, max_visible)));
            double max_total_ms = 16.0;
            for (const auto& history_frame : impl_->frame_history) {
                max_total_ms = std::max(max_total_ms, history_frame.total_ms);
            }

            float x = panel_layout.timeline_area.x + 10.0F;
            const float base_y = panel_layout.timeline_area.bottom() - 6.0F;
            for (std::size_t offset = 0; offset < max_visible; ++offset) {
                const std::size_t history_index = visible_start + offset;
                if (history_index >= impl_->frame_history.size()) {
                    break;
                }
                const auto& history_frame = impl_->frame_history[history_index];
                const float normalized = static_cast<float>(
                    std::clamp(history_frame.total_ms / max_total_ms, 0.15, 1.0));
                const float bar_height = 6.0F + normalized * 12.0F;
                const Rect bar_rect{
                    x,
                    base_y - bar_height,
                    bar_width,
                    bar_height,
                };
                const bool selected = history_frame.frame_id == impl_->debug_selected_frame_id;
                snap_ctx.add_rounded_rect(bar_rect,
                                          selected ? Color{0.17F, 0.74F, 0.70F, 0.92F}
                                                   : Color{0.70F, 0.76F, 0.84F, 0.48F},
                                          3.0F);
                x += bar_width + gap;
            }
        }

        float tree_y = panel_layout.tree_top;
        for (std::size_t index = 0; index < panel_layout.visible_count; ++index) {
            const std::size_t entry_index = panel_layout.visible_start + index;
            if (entry_index >= entries.size()) {
                break;
            }

            const auto& entry = entries[entry_index];
            const Rect row_rect{
                panel_layout.tree_area.x + 6.0F,
                tree_y - 1.0F,
                panel_layout.tree_area.width - 12.0F,
                panel_layout.tree_row_height,
            };
            if (entry.widget == impl_->debug_selected_widget) {
                snap_ctx.add_rounded_rect(row_rect, Color{0.17F, 0.74F, 0.70F, 0.24F}, 5.0F);
                snap_ctx.add_border(row_rect, Color{0.17F, 0.74F, 0.70F, 0.80F}, 1.0F, 5.0F);
            }

            std::string row_label(entry.depth * 2, ' ');
            row_label += truncate_for_overlay(entry.label, 26);
            snap_ctx.add_text({row_rect.x + 8.0F, tree_y},
                              row_label,
                              Color{0.96F, 0.97F, 0.99F, 1.0F},
                              body_font);
            tree_y += panel_layout.tree_row_height;
        }

        float render_tree_y = panel_layout.render_tree_top;
        for (std::size_t index = 0; index < panel_layout.render_visible_count; ++index) {
            const std::size_t entry_index = panel_layout.render_visible_start + index;
            if (entry_index >= render_entries.size()) {
                break;
            }

            const auto& entry = render_entries[entry_index];
            const Rect row_rect{
                panel_layout.render_tree_area.x + 6.0F,
                render_tree_y - 1.0F,
                panel_layout.render_tree_area.width - 12.0F,
                panel_layout.tree_row_height,
            };
            if (selected_render_entry_index(render_entries, impl_->debug_selected_render_path) ==
                entry_index) {
                snap_ctx.add_rounded_rect(row_rect, Color{0.95F, 0.71F, 0.18F, 0.22F}, 5.0F);
                snap_ctx.add_border(row_rect, Color{0.95F, 0.71F, 0.18F, 0.82F}, 1.0F, 5.0F);
            }

            std::string row_label(entry.depth * 2, ' ');
            row_label += truncate_for_overlay(entry.label, 24);
            snap_ctx.add_text({row_rect.x + 8.0F, render_tree_y},
                              row_label,
                              Color{0.96F, 0.97F, 0.99F, 1.0F},
                              body_font);
            render_tree_y += panel_layout.tree_row_height;
        }

        float y = panel_layout.detail_area.y + 28.0F;
        for (const auto& line : lines) {
            if (y + 14.0F > panel_layout.detail_area.bottom() - 10.0F) {
                break;
            }
            snap_ctx.add_text({panel_layout.detail_area.x + 10.0F, y},
                              line,
                              Color{0.96F, 0.97F, 0.99F, 1.0F},
                              body_font);
            y += 16.0F;
        }
    }

    snap_ctx.pop_container();
    return snap_ctx.take_root();
}

void Window::request_frame() {
    request_frame(FrameRequestReason::Manual);
}

void Window::request_frame(FrameRequestReason reason) {
    if (!impl_->visible) {
        return;
    }

    append_unique_reason(impl_->pending_frame_reasons, reason);
    if (impl_->frame_pending) {
        return;
    }
    impl_->frame_pending = true;
    impl_->pending_frame_requested_at = std::chrono::steady_clock::now();

    auto* app = Application::instance();
    if (!app) {
        impl_->frame_pending = false;
        impl_->pending_frame_reasons.clear();
        return;
    }

    const auto post_frame = [app](std::function<void()> callback, NativeSurface* surface) {
        (void)surface;
#ifdef __APPLE__
        if (surface != nullptr && app->has_platform_backend()) {
            if (auto* backend = dynamic_cast<MacosBackend*>(&app->platform_backend());
                backend != nullptr && backend->schedule_frame(*surface, callback)) {
                return;
            }
        }
#endif
#ifdef __linux__
        if (surface != nullptr && app->has_platform_backend()) {
            if (auto* backend = dynamic_cast<WaylandBackend*>(&app->platform_backend());
                backend != nullptr && backend->schedule_frame(*surface, callback)) {
                return;
            }
        }
#endif
        (void)app->event_loop().post(std::move(callback), "window.request-frame");
    };
    post_frame(
        [this, alive = impl_->alive] {
            // The Window may have been destroyed between posting and running this
            // task; bail before touching the freed Impl.
            if (!alive || !*alive) {
                return;
            }
            impl_->frame_pending = false;

            if (!impl_->visible || !impl_->child) {
                impl_->pending_frame_reasons.clear();
                return;
            }

            using Clock = std::chrono::steady_clock;
            auto elapsed_ms = [](Clock::time_point start, Clock::time_point end) {
                return std::chrono::duration<double, std::milli>(end - start).count();
            };

            const auto sz = size();
            const float scale_factor =
                impl_->surface != nullptr ? impl_->surface->scale_factor() : 1.0F;
            constexpr double kMaxFramebufferBytes = 512.0 * 1024.0 * 1024.0;
            const double normalized_scale =
                std::isfinite(scale_factor) && scale_factor > 0.0F ? scale_factor : 1.0;
            const double framebuffer_width = sz.width * normalized_scale;
            const double framebuffer_height = sz.height * normalized_scale;
            if (!std::isfinite(framebuffer_width) || !std::isfinite(framebuffer_height) ||
                framebuffer_width > std::numeric_limits<int>::max() ||
                framebuffer_height > std::numeric_limits<int>::max() ||
                (framebuffer_width > 0.0 && framebuffer_height > 0.0 &&
                 framebuffer_width * framebuffer_height * 4.0 > kMaxFramebufferBytes)) {
                impl_->pending_frame_reasons.clear();
                return;
            }
            const auto content_area = apply_surface_content_insets(
                compute_debug_content_area(
                    sz, impl_->debug_overlay_flags, impl_->debug_inspector_presentation),
                impl_->surface.get());
#ifdef __linux__
            if (impl_->surface != nullptr && impl_->renderer != nullptr &&
                impl_->renderer->backend() == RendererBackend::Vulkan) {
                if (auto* application = Application::instance();
                    application != nullptr && application->has_platform_backend()) {
                    if (auto* backend =
                            dynamic_cast<WaylandBackend*>(&application->platform_backend())) {
                        backend->prepare_frame(*impl_->surface);
                    }
                }
            }
#endif
            FrameDiagnostics frame;
            frame.frame_id = impl_->next_frame_id++;
            frame.logical_viewport = sz;
            frame.scale_factor = scale_factor;
            frame.had_layout = impl_->needs_layout;
            const auto frame_start = Clock::now();
            frame.requested_at_ms =
                elapsed_ms(impl_->diagnostics_origin, impl_->pending_frame_requested_at);
            frame.started_at_ms = elapsed_ms(impl_->diagnostics_origin, frame_start);
            frame.queue_delay_ms = elapsed_ms(impl_->pending_frame_requested_at, frame_start);
            frame.redraw_request_count = impl_->redraw_request_count;
            frame.layout_request_count = impl_->layout_request_count;
            frame.dirty_widget_count = impl_->dirty_widgets.size();
            frame.request_reasons = impl_->pending_frame_reasons;
            if (impl_->child != nullptr) {
                impl_->child->reset_debug_hotspot_counters_recursive();
                for (auto& overlay : impl_->overlays) {
                    if (overlay.widget != nullptr) {
                        overlay.widget->reset_debug_hotspot_counters_recursive();
                    }
                }
            }

            if (impl_->debug_overlay_flags != DebugOverlayFlags::None) {
                frame.widget_count = count_widgets_recursive(impl_->child.get());
                for (const auto& overlay : impl_->overlays) {
                    if (overlay.widget != nullptr) {
                        frame.widget_count += count_widgets_recursive(overlay.widget.get());
                    }
                }
            }

            // 1. Layout pass.
            if (impl_->needs_layout) {
                const auto layout_start = Clock::now();
                perform_window_layout(content_area);
                frame.layout_ms = elapsed_ms(layout_start, Clock::now());
            }

            // 2. Snapshot pass.
            const auto snapshot_start = Clock::now();
            auto root_node = build_window_debug_render_tree(sz, content_area);
            frame.snapshot_ms = elapsed_ms(snapshot_start, Clock::now());
            frame.widget_hotspot_totals = collect_widget_hotspot_totals(impl_->child.get());
            for (const auto& overlay : impl_->overlays) {
                if (overlay.widget != nullptr) {
                    accumulate_widget_hotspot_counters(
                        frame.widget_hotspot_totals,
                        collect_widget_hotspot_totals(overlay.widget.get()));
                }
            }
            if (root_node) {
                frame.render_snapshot = build_render_snapshot(*root_node);
                if (impl_->debug_overlay_flags != DebugOverlayFlags::None) {
                    frame.render_node_count = count_render_nodes_recursive(root_node.get());
                    frame.render_snapshot_node_count =
                        count_render_snapshot_nodes(frame.render_snapshot);
                }
            }

            auto damage_regions = collect_frame_damage_regions(
                impl_->dirty_widgets, impl_->child, sz, frame.had_layout);
            const Rect viewport_rect{0.0F, 0.0F, sz.width, sz.height};
            append_preserved_damage_regions(
                damage_regions, impl_->preserved_overlay_damage_regions, viewport_rect);
            if (frame.had_layout) {
                for (const auto& overlay : impl_->overlays) {
                    if (overlay.widget != nullptr) {
                        collect_layout_damage_regions_recursive(
                            overlay.widget.get(), viewport_rect, damage_regions);
                    }
                }
                // Layout-bearing frames are not safe candidates for localized redraw.
                // Child allocations and clips may have shifted, so promote them to a
                // full render/present instead of replaying stale pre-layout damage.
                damage_regions.clear();
            }

            // 3. Render pass.
            const auto render_start = Clock::now();
            if (impl_->renderer == nullptr) {
                impl_->renderer = create_renderer(RendererBackend::Software);
                if (impl_->renderer != nullptr && impl_->text_shaper) {
                    impl_->renderer->set_text_shaper(impl_->text_shaper.get());
                }
            }
            if (impl_->renderer == nullptr) {
                impl_->pending_frame_reasons.clear();
                return;
            }
            impl_->renderer->begin_frame(sz, scale_factor);
            impl_->renderer->set_damage_regions(damage_regions);
            if (root_node) {
                impl_->renderer->render(*root_node);
            }
            impl_->renderer->end_frame();
            frame.render_hotspot_counters = impl_->renderer->last_hotspot_counters();
            frame.render_ms = elapsed_ms(render_start, Clock::now());

            // 4. Present pass.
            const auto present_start = Clock::now();
            if (impl_->surface && impl_->renderer != nullptr) {
                impl_->renderer->present(*impl_->surface);
                frame.render_hotspot_counters = impl_->renderer->last_hotspot_counters();
            }
            frame.present_ms = elapsed_ms(present_start, Clock::now());
            frame.total_ms = elapsed_ms(frame_start, Clock::now());
            frame.performance_marker = classify_frame_time(frame.total_ms);
            frame.budget_overrun_ms = std::max(0.0, frame.total_ms - frame_budget_ms());

            impl_->last_frame_diagnostics = frame;
            const uint64_t previous_selected_frame_id = impl_->debug_selected_frame_id;
            const uint64_t previous_latest_frame_id =
                impl_->frame_history.empty() ? 0 : impl_->frame_history.back().frame_id;
            impl_->frame_history.push_back(frame);
            if (impl_->frame_history.size() > kDebugFrameHistoryLimit) {
                impl_->frame_history.erase(impl_->frame_history.begin());
            }
            const auto selected_it =
                std::find_if(impl_->frame_history.begin(),
                             impl_->frame_history.end(),
                             [&](const FrameDiagnostics& item) {
                                 return item.frame_id == previous_selected_frame_id;
                             });
            if (previous_selected_frame_id == 0 ||
                previous_selected_frame_id == previous_latest_frame_id ||
                selected_it == impl_->frame_history.end()) {
                impl_->debug_selected_frame_id = frame.frame_id;
            }
            inspector().sync_debug_selected_render_path();
            impl_->pending_frame_reasons.clear();
            for (auto* widget : impl_->dirty_widgets) {
                if (widget != nullptr) {
                    widget->clear_queued_redraw_regions();
                    widget->clear_preserved_damage_regions();
                }
            }
            impl_->preserved_overlay_damage_regions.clear();
            impl_->dirty_widgets.clear();
            impl_->redraw_request_count = 0;
            impl_->layout_request_count = 0;
        },
        impl_->surface.get());
}

void Window::invalidate_layout() {
    impl_->needs_layout = true;
    ++impl_->layout_request_count;
    request_frame(FrameRequestReason::LayoutInvalidation);
}

void WindowInspector::sync_debug_selected_render_path() {
    if (window_.impl_->debug_selected_widget == nullptr) {
        window_.impl_->debug_selected_render_path.clear();
        return;
    }
    const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                               window_.impl_->debug_selected_frame_id);
    if (frame == nullptr) {
        window_.impl_->debug_selected_render_path.clear();
        return;
    }
    const auto widget_path = window_.impl_->debug_selected_widget->debug_tree_path();
    std::vector<std::size_t> current_path;
    std::vector<std::size_t> result_path;
    if (find_render_path_for_widget(
            frame->render_snapshot, widget_path, current_path, result_path)) {
        window_.impl_->debug_selected_render_path = std::move(result_path);
    } else {
        window_.impl_->debug_selected_render_path.clear();
    }
}

Widget* WindowInspector::debug_selected_render_widget() const {
    const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                               window_.impl_->debug_selected_frame_id);
    const auto* render_node =
        selected_render_node_from_frame(frame, window_.impl_->debug_selected_render_path);
    if (render_node == nullptr || render_node->source_widget_label.empty()) {
        return nullptr;
    }
    if (auto* widget = find_widget_by_debug_tree_path(window_.impl_->child.get(),
                                                      render_node->source_widget_path);
        widget != nullptr) {
        return widget;
    }
    for (const auto& overlay : window_.impl_->overlays) {
        if (auto* widget = find_widget_by_debug_tree_path(overlay.widget.get(),
                                                          render_node->source_widget_path);
            widget != nullptr) {
            return widget;
        }
    }
    return nullptr;
}

void WindowInspector::sync_debug_selected_widget_from_render_selection() {
    if (window_.impl_->debug_selected_render_path.empty()) {
        return;
    }
    if (auto* widget = debug_selected_render_widget(); widget != nullptr) {
        window_.impl_->debug_selected_widget = widget;
    }
}

bool Window::accepts_input(const Widget* widget) const {
    if (!widget || widget->host_window() != this) {
        return false;
    }
    const Widget* root = widget;
    for (auto* current = widget; current; current = current->parent()) {
        if (!current->is_visible() || !current->is_sensitive()) {
            return false;
        }
        root = current;
    }
    bool attached = root == impl_->child.get();
    for (const auto& entry : std::views::reverse(impl_->overlays)) {
        if (entry.modal && entry.widget && entry.widget->is_visible()) {
            return root == entry.widget.get();
        }
        attached = attached || root == entry.widget.get();
    }
    return attached;
}

void Window::focus_widget(Widget* widget, bool reveal) {
    if (widget && !accepts_input(widget)) {
        return;
    }
    if (widget && !widget->is_focusable()) {
        widget = nullptr;
    }
    if (impl_->focused_widget == widget) {
        return;
    }

    auto alive = impl_->alive;
    const auto revision = ++impl_->focus_revision;
    const auto superseded = [&] { return !*alive || impl_->focus_revision != revision; };
    auto target = widget ? widget->shared_from_this() : nullptr;
    if (impl_->focused_widget) {
        auto previous = impl_->focused_widget->shared_from_this();
        impl_->focused_widget = nullptr;
        previous->set_state_flag(StateFlags::Focused, false);
        previous->set_state_flag(StateFlags::FocusVisible, false);
        previous->dispatch_focus_controllers(false);
        if (!*alive || impl_->focused_widget == previous.get()) {
            return;
        }
        previous->on_focus_changed(false);
        if (superseded()) {
            return;
        }
    }

    // Focus listeners can disable, detach or replace the proposed owner.
    if (target && accepts_input(target.get()) && target->is_focusable()) {
        impl_->focused_widget = target.get();
        target->set_state_flag(StateFlags::Focused, true);
        target->set_state_flag(StateFlags::FocusVisible, impl_->last_input_keyboard);
        target->dispatch_focus_controllers(true);
        if (superseded()) {
            return;
        }
        target->on_focus_changed(true);
        if (superseded()) {
            return;
        }
        impl_->pending_focus_restore = target;
        if (reveal) {
            for (auto* parent = target->parent(); parent; parent = parent->parent()) {
                if (auto* scroll = dynamic_cast<ScrollArea*>(parent)) {
                    scroll->reveal_child(*target);
                }
            }
        }
    }
    if (impl_->surface != nullptr) {
        impl_->surface->text_input_state_changed();
    }
}

void Window::handle_widget_state_change(Widget& widget) {
    if (&widget == impl_->focused_widget && !widget.is_focusable()) {
        focus_widget(nullptr);
        return;
    }
    if (!widget.is_visible() || !widget.is_sensitive()) {
        if (impl_->hovered_widget != nullptr && is_descendant_of(impl_->hovered_widget, &widget)) {
            impl_->hovered_widget->set_state_flag(StateFlags::Hovered, false);
            impl_->hovered_widget = nullptr;
            impl_->current_cursor_shape = CursorShape::Default;
            if (impl_->surface != nullptr) {
                impl_->surface->set_cursor_shape(CursorShape::Default);
            }
        }
        if (impl_->pressed_widget != nullptr && is_descendant_of(impl_->pressed_widget, &widget)) {
            impl_->pressed_widget->set_state_flag(StateFlags::Pressed, false);
            impl_->pressed_widget = nullptr;
        }
        if (impl_->debug_selected_widget != nullptr &&
            is_descendant_of(impl_->debug_selected_widget, &widget)) {
            impl_->debug_selected_widget = nullptr;
            impl_->debug_selected_render_path.clear();
        }
        if (impl_->focused_widget != nullptr && is_descendant_of(impl_->focused_widget, &widget)) {
            focus_widget(nullptr);
        }
    }
}

void Window::handle_widget_detached(Widget& widget) {
    purge_dirty_widget(widget);
    if (impl_->drag_hovered_widget != nullptr &&
        is_descendant_of(impl_->drag_hovered_widget, &widget)) {
        impl_->drag_hovered_widget = nullptr;
    }
    if (impl_->hovered_widget != nullptr && is_descendant_of(impl_->hovered_widget, &widget)) {
        impl_->hovered_widget->set_state_flag(StateFlags::Hovered, false);
        impl_->hovered_widget = nullptr;
        impl_->current_cursor_shape = CursorShape::Default;
        if (impl_->surface != nullptr) {
            impl_->surface->set_cursor_shape(CursorShape::Default);
        }
    }
    if (impl_->pressed_widget != nullptr && is_descendant_of(impl_->pressed_widget, &widget)) {
        impl_->pressed_widget->set_state_flag(StateFlags::Pressed, false);
        impl_->pressed_widget = nullptr;
    }
    if (auto pending = impl_->pending_focus_restore.lock();
        pending != nullptr && is_descendant_of(pending.get(), &widget)) {
        impl_->pending_focus_restore.reset();
    }
    if (impl_->debug_selected_widget != nullptr &&
        is_descendant_of(impl_->debug_selected_widget, &widget)) {
        impl_->debug_selected_widget = nullptr;
        impl_->debug_selected_render_path.clear();
    }
    if (impl_->focused_widget != nullptr && is_descendant_of(impl_->focused_widget, &widget)) {
        focus_widget(nullptr);
    }
}

CursorShape Window::current_cursor_shape() const {
    return impl_->current_cursor_shape;
}

// Dirty-frame bookkeeping holds raw Widget* for redraw coalescing; widgets that
// queue a redraw and die before the next frame would otherwise dangle here and
// be dereferenced by collect_damage_regions().
void Window::purge_dirty_widget(Widget& widget) {
    if (impl_ == nullptr || impl_->window_destroying) {
        return;
    }
    std::erase(impl_->dirty_widgets, &widget);
}

bool Window::is_key_pressed(KeyCode key) const {
    const auto index = static_cast<std::size_t>(key);
    if (index >= impl_->key_state.size()) {
        return false;
    }
    return impl_->key_state[index];
}

std::optional<Rect> Window::current_text_input_caret_rect() const {
    const auto state = current_text_input_state();
    if (!state.has_value()) {
        return std::nullopt;
    }
    return state->caret_rect;
}

std::optional<WindowTextInputState> Window::current_text_input_state() const {
    if (impl_->focused_widget == nullptr) {
        return std::nullopt;
    }

    auto widget_state = impl_->focused_widget->text_input_state();
    if (!widget_state.has_value()) {
        return std::nullopt;
    }

    return WindowTextInputState{
        .text = std::move(widget_state->text),
        .cursor = widget_state->cursor,
        .anchor = widget_state->anchor,
        .caret_rect = widget_state->caret_rect,
        .composing = widget_state->composing,
        .secure = widget_state->secure,
    };
}

WindowInspector& Window::inspector() {
    if (!impl_->inspector) {
        impl_->inspector = std::make_unique<WindowInspector>(*this);
    }
    return *impl_->inspector;
}

const WindowInspector& Window::inspector() const {
    return *impl_->inspector;
}

WindowInspector::WindowInspector(Window& window) : window_(window) {}

WindowInspector::~WindowInspector() = default;

void WindowInspector::set_debug_overlay_flags(DebugOverlayFlags flags) {
    if (window_.impl_->debug_overlay_flags == flags) {
        return;
    }
    window_.impl_->debug_overlay_flags = flags;
    if (!has_debug_overlay_flag(flags, DebugOverlayFlags::InspectorPanel)) {
        window_.impl_->debug_picker_enabled = false;
    }
    window_.request_frame(FrameRequestReason::DebugOverlayChanged);
}

DebugOverlayFlags WindowInspector::debug_overlay_flags() const {
    return window_.impl_->debug_overlay_flags;
}

void WindowInspector::set_debug_inspector_presentation(DebugInspectorPresentation presentation) {
    if (window_.impl_->debug_inspector_presentation == presentation) {
        return;
    }
    window_.impl_->debug_inspector_presentation = presentation;
    if (presentation == DebugInspectorPresentation::Detached &&
        !window_.impl_->debug_detached_inspector_origin_initialized) {
        const auto viewport = window_.size();
        const float panel_width = std::min(600.0F, std::max(460.0F, viewport.width * 0.54F));
        window_.impl_->debug_detached_inspector_origin = {
            std::max(12.0F, viewport.width - panel_width - 24.0F),
            24.0F,
        };
        window_.impl_->debug_detached_inspector_origin_initialized = true;
    }
    window_.impl_->debug_detached_inspector_drag_active = false;
    window_.impl_->needs_layout = true;
    window_.request_frame(FrameRequestReason::DebugOverlayChanged);
}

DebugInspectorPresentation WindowInspector::debug_inspector_presentation() const {
    return window_.impl_->debug_inspector_presentation;
}

const FrameDiagnostics& WindowInspector::last_frame_diagnostics() const {
    return window_.impl_->last_frame_diagnostics;
}

std::span<const FrameDiagnostics> WindowInspector::debug_frame_history() const {
    return window_.impl_->frame_history;
}

std::vector<Widget*> Window::accessibility_roots() const {
    if (!impl_ || impl_->window_destroying) {
        return {};
    }
    for (auto it = impl_->overlays.rbegin(); it != impl_->overlays.rend(); ++it) {
        if (it->modal && it->widget != nullptr && it->widget->is_visible()) {
            return {it->widget.get()};
        }
    }
    std::vector<Widget*> roots;
    if (impl_->child != nullptr) {
        roots.push_back(impl_->child.get());
    }
    for (const auto& overlay : impl_->overlays) {
        if (overlay.widget != nullptr) {
            roots.push_back(overlay.widget.get());
        }
    }
    return roots;
}

Widget* Window::focused_widget() const {
    return impl_->focused_widget;
}

WidgetDebugNode WindowInspector::debug_tree() const {
    WidgetDebugNode root;
    root.type_name = "Window";
    root.debug_name = window_.impl_->config.title;
    root.allocation = {0.0F, 0.0F, window_.size().width, window_.size().height};
    root.visible = window_.impl_->visible;
    root.sensitive = true;
    root.focusable = false;
    if (window_.impl_->child != nullptr) {
        root.children.push_back(build_widget_debug_node(*window_.impl_->child,
                                                        {0},
                                                        window_.impl_->focused_widget,
                                                        window_.impl_->hovered_widget,
                                                        window_.impl_->pressed_widget));
    }
    for (std::size_t overlay_index = 0; overlay_index < window_.impl_->overlays.size();
         ++overlay_index) {
        const auto& overlay = window_.impl_->overlays[overlay_index];
        if (overlay.widget != nullptr) {
            root.children.push_back(build_widget_debug_node(*overlay.widget,
                                                            {overlay_index + 1},
                                                            window_.impl_->focused_widget,
                                                            window_.impl_->hovered_widget,
                                                            window_.impl_->pressed_widget));
        }
    }
    return root;
}

std::string WindowInspector::dump_widget_tree() const {
    return format_widget_debug_tree(debug_tree());
}

std::string WindowInspector::dump_widget_tree_json() const {
    return format_widget_debug_json(debug_tree());
}

Result<void> WindowInspector::save_widget_tree_json_file(std::string_view path) const {
    return save_widget_debug_json_file(debug_tree(), path);
}

std::string WindowInspector::dump_frame_trace_json() const {
    if (auto* app = Application::instance()) {
        return format_frame_diagnostics_trace_json(window_.impl_->frame_history,
                                                   app->event_loop().debug_trace_events());
    }
    return format_frame_diagnostics_trace_json(window_.impl_->frame_history);
}

Result<void>
WindowInspector::save_frame_diagnostics_artifact_json_file(std::string_view path) const {
    return nk::save_frame_diagnostics_artifact_json_file(
        FrameDiagnosticsArtifact{.frames = window_.impl_->frame_history}, path);
}

Result<void> WindowInspector::save_frame_trace_json_file(std::string_view path) const {
    return save_text_file(path, dump_frame_trace_json());
}

Result<void> WindowInspector::save_debug_bundle(std::string_view directory_path) const {
    const auto ensure_dir = ensure_directory_exists(directory_path);
    if (!ensure_dir) {
        return ensure_dir;
    }

    const auto bundle_dir = std::filesystem::path(directory_path);
    const auto widget_tree_path = bundle_dir / "widget_tree.txt";
    const auto widget_tree_json_path = bundle_dir / "widget_tree.json";
    const auto frame_trace_path = bundle_dir / "frame_trace.json";
    const auto frame_artifact_path = bundle_dir / "frame_diagnostics.json";
    const auto render_snapshot_path = bundle_dir / "render_snapshot.json";
    const auto frame_summary_path = bundle_dir / "selected_frame_summary.txt";
    const auto selected_widget_path = bundle_dir / "selected_widget.json";
    const auto screenshot_path = bundle_dir / "screenshot.ppm";
    const auto manifest_path = bundle_dir / "manifest.json";

    if (const auto result = save_text_file(widget_tree_path.string(), dump_widget_tree());
        !result) {
        return result;
    }
    if (const auto result = save_widget_tree_json_file(widget_tree_json_path.string()); !result) {
        return result;
    }
    if (const auto result = save_frame_trace_json_file(frame_trace_path.string()); !result) {
        return result;
    }
    if (const auto result = save_frame_diagnostics_artifact_json_file(frame_artifact_path.string());
        !result) {
        return result;
    }
    if (const auto result = save_render_snapshot_json_file(debug_selected_frame_render_snapshot(),
                                                           render_snapshot_path.string());
        !result) {
        return result;
    }
    if (const auto result =
            save_text_file(frame_summary_path.string(), dump_selected_frame_summary());
        !result) {
        return result;
    }
    if (const auto result = save_selected_widget_details_json_file(selected_widget_path.string());
        !result) {
        return result;
    }
    auto screenshot = capture_debug_screenshot();
    if (!screenshot) {
        return Unexpected(std::string(screenshot.error()));
    }
    if (const auto result = save_ppm_file(screenshot_path.string(),
                                          screenshot->rgba.data(),
                                          screenshot->width,
                                          screenshot->height);
        !result) {
        return result;
    }

    std::ostringstream manifest;
    manifest << "{\n";
    manifest << "  \"format\": \"nk-debug-bundle-v1\",\n";
    manifest << "  \"title\": \"" << window_.impl_->config.title << "\",\n";
    manifest << "  \"renderer_backend\": \"" << renderer_backend_name(window_.renderer_backend())
             << "\",\n";
    manifest << "  \"screenshot_source\": \"" << renderer_backend_name(screenshot->source_backend)
             << "\",\n";
    manifest << "  \"files\": {\n";
    manifest << "    \"widget_tree\": \"" << widget_tree_path.filename().string() << "\",\n";
    manifest << "    \"widget_tree_json\": \"" << widget_tree_json_path.filename().string()
             << "\",\n";
    manifest << "    \"frame_trace\": \"" << frame_trace_path.filename().string() << "\",\n";
    manifest << "    \"frame_diagnostics\": \"" << frame_artifact_path.filename().string()
             << "\",\n";
    manifest << "    \"render_snapshot\": \"" << render_snapshot_path.filename().string()
             << "\",\n";
    manifest << "    \"frame_summary\": \"" << frame_summary_path.filename().string() << "\",\n";
    manifest << "    \"selected_widget\": \"" << selected_widget_path.filename().string()
             << "\",\n";
    manifest << "    \"screenshot\": \"" << screenshot_path.filename().string() << "\"\n";
    manifest << "  }\n";
    manifest << "}\n";
    return save_text_file(manifest_path.string(), manifest.str());
}

std::vector<TraceEvent> WindowInspector::debug_selected_frame_runtime_events() const {
    const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                               window_.impl_->debug_selected_frame_id);
    if (frame == nullptr) {
        return {};
    }
    if (auto* app = Application::instance()) {
        return collect_frame_runtime_events(*frame, app->event_loop().debug_trace_events());
    }
    return {};
}

std::string WindowInspector::dump_selected_frame_summary() const {
    const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                               window_.impl_->debug_selected_frame_id);
    if (frame == nullptr) {
        return "No frame selected";
    }
    if (auto* app = Application::instance()) {
        return format_selected_frame_summary_text(*frame, app->event_loop().debug_trace_events());
    }
    return format_selected_frame_summary_text(*frame, {});
}

Result<void> WindowInspector::copy_selected_frame_summary_to_clipboard() const {
    return copy_text_to_application_clipboard(dump_selected_frame_summary());
}

Result<void> WindowInspector::save_selected_frame_summary_file(std::string_view path) const {
    return save_text_file(path, dump_selected_frame_summary());
}

RenderSnapshotNode WindowInspector::debug_selected_frame_render_snapshot() const {
    if (const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                                   window_.impl_->debug_selected_frame_id);
        frame != nullptr) {
        return frame->render_snapshot;
    }
    return {};
}

RenderSnapshotNode WindowInspector::debug_selected_render_node() const {
    if (const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                                   window_.impl_->debug_selected_frame_id);
        frame != nullptr) {
        if (const auto* node =
                selected_render_node_from_frame(frame, window_.impl_->debug_selected_render_path);
            node != nullptr) {
            return *node;
        }
    }
    return {};
}

std::string WindowInspector::dump_selected_frame_render_snapshot() const {
    if (const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                                   window_.impl_->debug_selected_frame_id);
        frame != nullptr) {
        return format_render_snapshot_tree(frame->render_snapshot);
    }
    return {};
}

std::string WindowInspector::dump_selected_frame_render_snapshot_json() const {
    if (const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                                   window_.impl_->debug_selected_frame_id);
        frame != nullptr) {
        return format_render_snapshot_json(frame->render_snapshot);
    }
    return {};
}

std::string WindowInspector::dump_selected_render_node_details() const {
    const auto* frame = selected_history_frame(window_.impl_->frame_history,
                                               window_.impl_->debug_selected_frame_id);
    if (frame == nullptr) {
        return "No frame selected";
    }
    return format_selected_render_node_text(
        selected_render_node_from_frame(frame, window_.impl_->debug_selected_render_path));
}

Result<void> WindowInspector::copy_selected_render_node_details_to_clipboard() const {
    return copy_text_to_application_clipboard(dump_selected_render_node_details());
}

Result<void> WindowInspector::save_selected_render_node_details_file(std::string_view path) const {
    return save_text_file(path, dump_selected_render_node_details());
}

void WindowInspector::set_debug_picker_enabled(bool enabled) {
    if (window_.impl_->debug_picker_enabled == enabled) {
        return;
    }
    window_.impl_->debug_picker_enabled = enabled;
    if (enabled) {
        window_.impl_->debug_overlay_flags |= DebugOverlayFlags::InspectorPanel;
    }
    if (window_.impl_->surface != nullptr) {
        window_.impl_->surface->set_cursor_shape(enabled ? CursorShape::PointingHand
                                                         : window_.impl_->current_cursor_shape);
    }
    window_.request_frame(FrameRequestReason::PickerChanged);
}

bool WindowInspector::debug_picker_enabled() const {
    return window_.impl_->debug_picker_enabled;
}

Widget* WindowInspector::debug_selected_widget() const {
    return window_.impl_->debug_selected_widget;
}

void WindowInspector::set_debug_selected_widget(Widget* widget) {
    auto is_attached_to_window = [this](const Widget* candidate) {
        if (candidate == nullptr) {
            return false;
        }
        if (is_attached_to_window_root(candidate, window_.impl_->child)) {
            return true;
        }
        for (const auto& overlay : window_.impl_->overlays) {
            if (overlay.widget != nullptr && is_descendant_of(candidate, overlay.widget.get())) {
                return true;
            }
        }
        return false;
    };

    if (widget != nullptr && !is_attached_to_window(widget)) {
        widget = nullptr;
    }
    if (window_.impl_->debug_selected_widget == widget) {
        return;
    }
    window_.impl_->debug_selected_widget = widget;
    sync_debug_selected_render_path();
    window_.request_frame(FrameRequestReason::DebugSelectionChanged);
}

void WindowInspector::set_debug_widget_filter(std::string_view filter) {
    const std::string normalized = lowercase_copy(filter);
    if (window_.impl_->debug_widget_filter == normalized) {
        return;
    }
    window_.impl_->debug_widget_filter = normalized;

    std::vector<std::shared_ptr<Widget>> overlay_widgets;
    overlay_widgets.reserve(window_.impl_->overlays.size());
    for (const auto& overlay : window_.impl_->overlays) {
        overlay_widgets.push_back(overlay.widget);
    }
    const auto entries = build_inspector_entries(
        window_.impl_->child.get(), overlay_widgets, window_.impl_->debug_widget_filter);
    window_.impl_->debug_selected_widget =
        normalized_selected_widget(entries, window_.impl_->debug_selected_widget);
    sync_debug_selected_render_path();
    window_.request_frame(FrameRequestReason::DebugSelectionChanged);
}

std::string_view WindowInspector::debug_widget_filter() const {
    return window_.impl_->debug_widget_filter;
}

WidgetDebugNode WindowInspector::debug_selected_widget_info() const {
    return window_.impl_->debug_selected_widget != nullptr
               ? build_widget_debug_node(*window_.impl_->debug_selected_widget,
                                         window_.impl_->debug_selected_widget->debug_tree_path(),
                                         window_.impl_->focused_widget,
                                         window_.impl_->hovered_widget,
                                         window_.impl_->pressed_widget)
               : WidgetDebugNode{};
}

std::string WindowInspector::dump_selected_widget_details() const {
    return format_widget_panel_text(window_.impl_->debug_selected_widget,
                                    window_.impl_->focused_widget,
                                    window_.impl_->hovered_widget,
                                    window_.impl_->pressed_widget);
}

std::string WindowInspector::dump_selected_widget_details_json() const {
    return format_widget_debug_json(debug_selected_widget_info());
}

Result<void> WindowInspector::copy_selected_widget_details_to_clipboard() const {
    return copy_text_to_application_clipboard(dump_selected_widget_details());
}

Result<void> WindowInspector::save_selected_widget_details_file(std::string_view path) const {
    return save_text_file(path, dump_selected_widget_details());
}

Result<void> WindowInspector::save_selected_widget_details_json_file(std::string_view path) const {
    return save_widget_debug_json_file(debug_selected_widget_info(), path);
}

Result<DebugScreenshot> WindowInspector::capture_debug_screenshot() const {
    auto* renderer = window_.impl_->renderer.get();

    // Prefer the frame the live renderer actually presented. GPU backends
    // that can read their scene back return it here, so captures reflect the
    // real render path instead of a software approximation of it.
    if (renderer != nullptr) {
        if (auto frame = renderer->read_back_frame();
            frame.has_value() && frame->width > 0 && frame->height > 0 &&
            frame->rgba.size() == static_cast<std::size_t>(frame->width) *
                                      static_cast<std::size_t>(frame->height) * 4) {
            return DebugScreenshot{
                .width = frame->width,
                .height = frame->height,
                .rgba = std::move(frame->rgba),
                .source_backend = renderer->backend(),
            };
        }
        if (renderer->backend() == RendererBackend::Software) {
            return Unexpected(std::string("no readable frame buffer available for screenshot"));
        }
    }

    // Fallback: re-render the current scene through a private software
    // renderer so a capture is always available.
    if (window_.impl_->child == nullptr) {
        return Unexpected(std::string("debug screenshot capture requires a root widget"));
    }

    const auto viewport_size = window_.size();
    const float scale_factor =
        window_.impl_->surface != nullptr ? window_.impl_->surface->scale_factor() : 1.0F;
    const auto content_area = apply_surface_content_insets(
        compute_debug_content_area(viewport_size,
                                   window_.impl_->debug_overlay_flags,
                                   window_.impl_->debug_inspector_presentation),
        window_.impl_->surface.get());

    auto* self = const_cast<Window*>(&window_);
    if (window_.impl_->needs_layout) {
        self->perform_window_layout(content_area);
    }

    auto root_node = self->build_window_debug_render_tree(viewport_size, content_area);
    auto screenshot_renderer = create_renderer(RendererBackend::Software);
    auto* software = dynamic_cast<SoftwareRenderer*>(screenshot_renderer.get());
    if (software == nullptr) {
        return Unexpected(std::string("failed to create software renderer for screenshot"));
    }
    if (window_.impl_->text_shaper != nullptr) {
        software->set_text_shaper(window_.impl_->text_shaper.get());
    }
    software->begin_frame(viewport_size, scale_factor);
    if (root_node) {
        software->render(*root_node);
    }
    software->end_frame();

    auto frame = software->read_back_frame();
    if (!frame.has_value()) {
        return Unexpected(std::string("no readable frame buffer available for screenshot"));
    }
    return DebugScreenshot{
        .width = frame->width,
        .height = frame->height,
        .rgba = std::move(frame->rgba),
        .source_backend = RendererBackend::Software,
    };
}

Result<void> WindowInspector::save_debug_screenshot_ppm_file(std::string_view path) const {
    auto screenshot = capture_debug_screenshot();
    if (!screenshot) {
        return Unexpected(std::string(screenshot.error()));
    }
    return save_ppm_file(path, screenshot->rgba.data(), screenshot->width, screenshot->height);
}

void Window::note_widget_redraw_request(Widget& widget) {
    if (impl_->focused_widget == &widget && impl_->surface != nullptr) {
        impl_->surface->text_input_state_changed();
    }
    append_unique_widget(impl_->dirty_widgets, &widget);
    ++impl_->redraw_request_count;
    request_frame(FrameRequestReason::WidgetRedraw);
}

void Window::note_widget_layout_request(Widget& widget) {
    append_unique_widget(impl_->dirty_widgets, &widget);
    ++impl_->layout_request_count;
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::WidgetLayout);
}

Widget* Window::drag_target_at(Point point) const {
    for (auto it = impl_->overlays.rbegin(); it != impl_->overlays.rend(); ++it) {
        if (it->widget == nullptr || !it->widget->is_visible()) {
            continue;
        }
        if (auto* hit = hit_test_widget(it->widget.get(), point)) {
            return hit;
        }
        if (it->modal) {
            return accepts_input(it->widget.get()) ? it->widget.get() : nullptr;
        }
    }

    if (accepts_input(impl_->focused_widget) && impl_->focused_widget->hit_test(point)) {
        return impl_->focused_widget;
    }
    return hit_test_widget(impl_->child.get(), point);
}

void Window::start_drag(DragPayload payload, DragOperation operation) {
    if (operation == DragOperation::None) {
        operation = DragOperation::Copy;
    }
    cancel_drag();
    // Prefer a native system drag (OLE DoDragDrop on Windows) so text and file
    // payloads can leave the process; the synthetic in-process drag stays the
    // fallback for payloads the OS cannot carry.
    if (impl_->surface != nullptr && impl_->surface->start_native_drag(payload, operation)) {
        return;
    }
    impl_->active_drag_payload = std::make_shared<DragPayload>(std::move(payload));
    impl_->active_drag_operation = operation;
}

void Window::cancel_drag() {
    if (impl_->drag_hovered_widget != nullptr && impl_->active_drag_payload != nullptr) {
        DragDropEvent leave_event{
            .type = DragDropEventType::Leave,
            .payload = impl_->active_drag_payload,
            .requested_operation = impl_->active_drag_operation,
        };
        (void)dispatch_drag_drop_bubble(impl_->drag_hovered_widget, leave_event);
    }
    impl_->drag_hovered_widget = nullptr;
    impl_->active_drag_payload.reset();
    impl_->active_drag_operation = DragOperation::None;
}

bool Window::is_drag_active() const {
    return impl_->active_drag_payload != nullptr;
}

DragOperation Window::dispatch_drag_drop_event(DragDropEvent event) {
    if (event.payload == nullptr) {
        return DragOperation::None;
    }

    auto* target = event.type == DragDropEventType::Leave ? impl_->drag_hovered_widget
                                                          : drag_target_at(event.position);
    const auto target_keep_alive = target != nullptr ? target->shared_from_this() : nullptr;
    DragOperation enter_accepted = DragOperation::None;
    if (event.type == DragDropEventType::Enter || event.type == DragDropEventType::Motion ||
        event.type == DragDropEventType::Drop) {
        if (impl_->drag_hovered_widget != target) {
            if (impl_->drag_hovered_widget != nullptr) {
                DragDropEvent leave_event{
                    .type = DragDropEventType::Leave,
                    .position = event.position,
                    .payload = event.payload,
                    .requested_operation = event.requested_operation,
                    .modifiers = event.modifiers,
                    .external = event.external,
                };
                (void)dispatch_drag_drop_bubble(impl_->drag_hovered_widget, leave_event);
            }
            impl_->drag_hovered_widget = target;
            if (impl_->drag_hovered_widget != nullptr) {
                DragDropEvent enter_event{
                    .type = DragDropEventType::Enter,
                    .position = event.position,
                    .payload = event.payload,
                    .requested_operation = event.requested_operation,
                    .modifiers = event.modifiers,
                    .external = event.external,
                };
                enter_accepted = dispatch_drag_drop_bubble(impl_->drag_hovered_widget, enter_event);
            }
        }
    }

    DragOperation accepted = DragOperation::None;
    if (event.type != DragDropEventType::Leave && target != drag_target_at(event.position)) {
        impl_->drag_hovered_widget = nullptr;
        return DragOperation::None;
    }
    if (target != nullptr && event.type != DragDropEventType::Enter) {
        accepted = dispatch_drag_drop_bubble(target, event);
    } else if (target != nullptr) {
        accepted = enter_accepted;
    }

    if (event.type == DragDropEventType::Leave || event.type == DragDropEventType::Drop) {
        impl_->drag_hovered_widget = nullptr;
    }

    return accepted;
}

// --- Event dispatch ---

bool WindowInspector::handle_panel_pointer(const MouseEvent& event) {
    if (event.type == MouseEvent::Type::Leave || window_.impl_->debug_picker_enabled) {
        return false;
    }
    const auto point = Point{event.x, event.y};
    std::vector<std::shared_ptr<Widget>> overlay_widgets;
    overlay_widgets.reserve(window_.impl_->overlays.size());
    for (const auto& overlay : window_.impl_->overlays) {
        overlay_widgets.push_back(overlay.widget);
    }
    const auto inspector_entries = build_inspector_entries(
        window_.impl_->child.get(), overlay_widgets, window_.impl_->debug_widget_filter);
    const auto inspector_selected_index =
        selected_entry_index(inspector_entries, window_.impl_->debug_selected_widget);
    const auto* selected_frame = selected_history_frame(window_.impl_->frame_history,
                                                        window_.impl_->debug_selected_frame_id);
    const auto render_entries =
        selected_frame != nullptr ? build_render_inspector_entries(selected_frame->render_snapshot)
                                  : std::vector<RenderInspectorEntry>{};
    const auto render_selected_index =
        selected_render_entry_index(render_entries, window_.impl_->debug_selected_render_path);
    const auto viewport_size = window_.size();
    const auto content_area = apply_surface_content_insets(
        compute_debug_content_area(viewport_size,
                                   window_.impl_->debug_overlay_flags,
                                   window_.impl_->debug_inspector_presentation),
        window_.impl_->surface.get());
    const auto inspector_layout =
        compute_inspector_panel_layout(viewport_size,
                                       content_area,
                                       window_.impl_->debug_inspector_presentation,
                                       window_.impl_->debug_detached_inspector_origin,
                                       inspector_entries.size(),
                                       inspector_selected_index,
                                       render_entries.size(),
                                       render_selected_index);
    const auto selected_timeline_frame_id =
        frame_id_at_timeline_point(window_.impl_->frame_history,
                                   window_.impl_->debug_selected_frame_id,
                                   inspector_layout,
                                   point);
    auto inspector_entry_at_point = [&]() -> Widget* {
        if (!has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                                    DebugOverlayFlags::InspectorPanel) ||
            !inspector_layout.tree_area.contains(point)) {
            return nullptr;
        }
        const float relative_y = point.y - inspector_layout.tree_top;
        if (relative_y < 0.0F) {
            return nullptr;
        }
        const auto row =
            static_cast<std::size_t>(std::floor(relative_y / inspector_layout.tree_row_height));
        if (row >= inspector_layout.visible_count) {
            return nullptr;
        }
        const std::size_t entry_index = inspector_layout.visible_start + row;
        if (entry_index >= inspector_entries.size()) {
            return nullptr;
        }
        return inspector_entries[entry_index].widget;
    };
    auto render_entry_at_point = [&]() -> const RenderInspectorEntry* {
        if (!has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                                    DebugOverlayFlags::InspectorPanel) ||
            !inspector_layout.render_tree_area.contains(point)) {
            return nullptr;
        }
        const float relative_y = point.y - inspector_layout.render_tree_top;
        if (relative_y < 0.0F) {
            return nullptr;
        }
        const auto row =
            static_cast<std::size_t>(std::floor(relative_y / inspector_layout.tree_row_height));
        if (row >= inspector_layout.render_visible_count) {
            return nullptr;
        }
        const std::size_t entry_index = inspector_layout.render_visible_start + row;
        if (entry_index >= render_entries.size()) {
            return nullptr;
        }
        return &render_entries[entry_index];
    };

    if (event.type == MouseEvent::Type::Move || event.type == MouseEvent::Type::Enter) {
        if (window_.impl_->debug_detached_inspector_drag_active &&
            window_.impl_->debug_inspector_presentation == DebugInspectorPresentation::Detached) {
            window_.impl_->debug_detached_inspector_origin = {
                std::clamp(
                    point.x - window_.impl_->debug_detached_inspector_drag_offset.x,
                    12.0F,
                    std::max(12.0F, viewport_size.width - inspector_layout.panel.width - 12.0F)),
                std::clamp(
                    point.y - window_.impl_->debug_detached_inspector_drag_offset.y,
                    12.0F,
                    std::max(12.0F, viewport_size.height - inspector_layout.panel.height - 12.0F)),
            };
            window_.request_frame(FrameRequestReason::DebugOverlayChanged);
            return true;
        }
    }
    if (!inspector_layout.panel.contains(point)) {
        return false;
    }
    if (event.type == MouseEvent::Type::Press) {
        if (event.button == 1) {
            if (window_.impl_->debug_inspector_presentation ==
                    DebugInspectorPresentation::Detached &&
                inspector_layout.titlebar_area.contains(point)) {
                window_.impl_->debug_detached_inspector_drag_active = true;
                window_.impl_->debug_detached_inspector_drag_offset = {
                    point.x - inspector_layout.panel.x,
                    point.y - inspector_layout.panel.y,
                };
            } else if (selected_timeline_frame_id != 0) {
                window_.impl_->debug_selected_frame_id = selected_timeline_frame_id;
                sync_debug_selected_render_path();
                window_.request_frame(FrameRequestReason::DebugSelectionChanged);
            } else if (const auto* render_entry = render_entry_at_point();
                       render_entry != nullptr) {
                window_.impl_->debug_selected_render_path = render_entry->path;
                sync_debug_selected_widget_from_render_selection();
                window_.request_frame(FrameRequestReason::DebugSelectionChanged);
            } else {
                set_debug_selected_widget(inspector_entry_at_point());
            }
        }
    }
    return true;
}

void Window::dispatch_mouse_event(const MouseEvent& event) {
    if (event.type == MouseEvent::Type::Press) {
        impl_->last_input_keyboard = false;
    }
    if (!impl_->child) {
        return;
    }

    const auto point = Point{event.x, event.y};
    auto resolve_overlay_target = [this, point]() -> Widget* {
        for (auto it = impl_->overlays.rbegin(); it != impl_->overlays.rend(); ++it) {
            if (it->widget == nullptr || !it->widget->is_visible()) {
                continue;
            }
            // The focused control owns the pointer inside its own hit area
            // first, matching the plain-window path below. Painted popups (a
            // combo box dropdown, for example) extend their owner's hit test
            // past its allocation, so a sibling painted after the owner must
            // not steal the click from the list drawn over it.
            if (accepts_input(impl_->focused_widget) &&
                is_descendant_of(impl_->focused_widget, it->widget.get()) &&
                impl_->focused_widget->hit_test(point)) {
                return impl_->focused_widget;
            }
            if (auto* hit = hit_test_widget(it->widget.get(), point)) {
                return hit;
            }
            if (it->modal) {
                return it->widget.get();
            }
        }
        return nullptr;
    };
    auto resolve_target = [this, point, &resolve_overlay_target]() -> Widget* {
        if (auto* overlay_target = resolve_overlay_target()) {
            return accepts_input(overlay_target) ? overlay_target : nullptr;
        }
        if (accepts_input(impl_->focused_widget) && impl_->focused_widget->hit_test(point)) {
            return impl_->focused_widget;
        }
        return hit_test_widget(impl_->child.get(), point);
    };
    auto alive = impl_->alive;
    auto set_hovered_widget = [this, point, alive](Widget* widget) {
        if (impl_->hovered_widget == widget) {
            return;
        }

        const auto previous_path = widget_path_to_root(impl_->hovered_widget);
        const auto next_path = widget_path_to_root(widget);
        std::size_t shared_suffix = 0;
        while (shared_suffix < previous_path.size() && shared_suffix < next_path.size() &&
               previous_path[previous_path.size() - 1 - shared_suffix] ==
                   next_path[next_path.size() - 1 - shared_suffix]) {
            ++shared_suffix;
        }

        MouseEvent leave_event{
            .type = MouseEvent::Type::Leave,
            .x = point.x,
            .y = point.y,
        };
        for (std::size_t i = 0; i + shared_suffix < previous_path.size(); ++i) {
            previous_path[i]->dispatch_pointer_controllers(leave_event);
            if (!*alive) {
                return;
            }
        }

        if (impl_->hovered_widget != nullptr) {
            impl_->hovered_widget->set_state_flag(StateFlags::Hovered, false);
        }
        impl_->hovered_widget = accepts_input(widget) ? widget : nullptr;
        if (impl_->hovered_widget != nullptr) {
            impl_->hovered_widget->set_state_flag(StateFlags::Hovered, true);
        }

        MouseEvent enter_event{
            .type = MouseEvent::Type::Enter,
            .x = point.x,
            .y = point.y,
        };
        for (std::size_t remaining = next_path.size() - shared_suffix; remaining > 0; --remaining) {
            if (!*alive || !accepts_input(widget)) {
                return;
            }
            next_path[remaining - 1]->dispatch_pointer_controllers(enter_event);
        }
    };
    auto dispatch_mouse_bubble = [this, &event, alive = impl_->alive](Widget* target) {
        std::vector<std::shared_ptr<Widget>> path;
        for (auto* current = target; current != nullptr; current = current->parent()) {
            path.push_back(current->shared_from_this());
        }
        for (const auto& current : path) {
            if (!accepts_input(current.get())) {
                return true;
            }
            current->dispatch_pointer_controllers(event);
            if (!*alive || !accepts_input(current.get())) {
                return true;
            }
            if (current->handle_mouse_event(event)) {
                return true;
            }
        }
        return false;
    };
    auto update_cursor_shape = [this](Widget* widget) {
        if (impl_->debug_picker_enabled) {
            if (impl_->surface != nullptr) {
                impl_->surface->set_cursor_shape(CursorShape::PointingHand);
            }
            return;
        }
        const CursorShape next_shape =
            widget != nullptr ? widget->cursor_shape() : CursorShape::Default;
        if (impl_->current_cursor_shape == next_shape) {
            return;
        }
        impl_->current_cursor_shape = next_shape;
        if (impl_->surface != nullptr) {
            impl_->surface->set_cursor_shape(next_shape);
        }
    };

    if (impl_->active_drag_payload != nullptr &&
        (event.type == MouseEvent::Type::DragStart || event.type == MouseEvent::Type::DragUpdate ||
         event.type == MouseEvent::Type::DragEnd)) {
        const auto drag_type =
            event.type == MouseEvent::Type::DragEnd
                ? DragDropEventType::Drop
                : (event.type == MouseEvent::Type::DragStart ? DragDropEventType::Enter
                                                             : DragDropEventType::Motion);
        DragDropEvent drag_event{
            .type = drag_type,
            .position = point,
            .payload = impl_->active_drag_payload,
            .requested_operation = impl_->active_drag_operation,
            .modifiers = event.modifiers,
        };
        (void)dispatch_drag_drop_event(std::move(drag_event));
        if (event.type == MouseEvent::Type::DragEnd) {
            impl_->active_drag_payload.reset();
            impl_->active_drag_operation = DragOperation::None;
        }
        return;
    }

    if (event.type == MouseEvent::Type::Release || event.type == MouseEvent::Type::Leave) {
        impl_->debug_detached_inspector_drag_active = false;
    }
    const bool panel_handled =
        has_debug_overlay_flag(impl_->debug_overlay_flags, DebugOverlayFlags::InspectorPanel) &&
        inspector().handle_panel_pointer(event);
    if (panel_handled && event.type != MouseEvent::Type::Enter &&
        event.type != MouseEvent::Type::Move) {
        return;
    }
    auto* target =
        panel_handled || event.type == MouseEvent::Type::Leave ? nullptr : resolve_target();
    // Enter/leave callbacks may detach the target or tear down its window.
    auto retained = target ? target->shared_from_this() : nullptr;
    set_hovered_widget(target);
    if (!*alive || (retained && !accepts_input(retained.get()))) {
        return;
    }
    update_cursor_shape(target);
    if (panel_handled) {
        return;
    }

    switch (event.type) {
    case MouseEvent::Type::Enter:
    case MouseEvent::Type::Move: {
        if (impl_->debug_picker_enabled) {
            inspector().set_debug_selected_widget(target);
            break;
        }
        if (impl_->pressed_widget != nullptr) {
            impl_->pressed_widget->set_state_flag(StateFlags::Pressed,
                                                  impl_->pressed_widget == target);
        }
        // Keep drag motion with the press owner, matching release routing.
        // Hover tracking still follows the widget under the pointer.
        auto* recipient = event.type == MouseEvent::Type::Move && impl_->pressed_widget != nullptr
                              ? impl_->pressed_widget
                              : target;
        if (recipient != nullptr) {
            (void)dispatch_mouse_bubble(recipient);
        }
        break;
    }
    case MouseEvent::Type::Leave:
        if (impl_->pressed_widget != nullptr) {
            impl_->pressed_widget->set_state_flag(StateFlags::Pressed, false);
        }
        break;
    case MouseEvent::Type::Press: {
        if (impl_->debug_picker_enabled && event.button == 1) {
            inspector().set_debug_selected_widget(target);
            inspector().set_debug_picker_enabled(false);
            break;
        }
        impl_->pressed_widget = target;
        if (impl_->pressed_widget != nullptr) {
            impl_->pressed_widget->set_state_flag(StateFlags::Pressed, true);
        }
        // Keep pointer coordinates over the pressed control for the whole click.
        focus_widget(target, false);
        if (*alive && accepts_input(target)) {
            (void)dispatch_mouse_bubble(target);
        }
        break;
    }
    case MouseEvent::Type::Release: {
        if (impl_->pressed_widget != nullptr) {
            auto* pressed = impl_->pressed_widget;
            auto pressed_keep_alive = pressed->weak_from_this().lock();
            (void)pressed_keep_alive;
            (void)dispatch_mouse_bubble(pressed);
            if (*alive && impl_->pressed_widget == pressed) {
                pressed->set_state_flag(StateFlags::Pressed, false);
                impl_->pressed_widget = nullptr;
            }
        } else if (target != nullptr) {
            (void)dispatch_mouse_bubble(target);
        }
        break;
    }
    case MouseEvent::Type::Scroll:
    case MouseEvent::Type::DragStart:
    case MouseEvent::Type::DragUpdate:
    case MouseEvent::Type::DragEnd: {
        if (target != nullptr) {
            (void)dispatch_mouse_bubble(target);
        }
        break;
    }
    }
}

bool WindowInspector::handle_key_press(const KeyEvent& event) {
    const auto ctrl_shift = Modifiers::Ctrl | Modifiers::Shift;
    if (event.modifiers == ctrl_shift && event.key == KeyCode::I) {
        const auto has_panel = has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                                                      DebugOverlayFlags::InspectorPanel);
        if (has_panel) {
            window_.impl_->debug_overlay_flags = static_cast<DebugOverlayFlags>(
                static_cast<uint32_t>(window_.impl_->debug_overlay_flags) &
                ~static_cast<uint32_t>(DebugOverlayFlags::InspectorPanel));
            window_.impl_->debug_picker_enabled = false;
        } else {
            window_.impl_->debug_overlay_flags |= DebugOverlayFlags::InspectorPanel;
        }
        window_.request_frame(FrameRequestReason::DebugOverlayChanged);
        return true;
    }
    if (event.modifiers == ctrl_shift && event.key == KeyCode::P) {
        if (!has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                                    DebugOverlayFlags::InspectorPanel)) {
            window_.impl_->debug_overlay_flags |= DebugOverlayFlags::InspectorPanel;
        }
        set_debug_picker_enabled(!window_.impl_->debug_picker_enabled);
        return true;
    }
    if (event.modifiers == ctrl_shift && event.key == KeyCode::D) {
        if (!has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                                    DebugOverlayFlags::InspectorPanel)) {
            window_.impl_->debug_overlay_flags |= DebugOverlayFlags::InspectorPanel;
        }
        const auto next_presentation =
            window_.impl_->debug_inspector_presentation == DebugInspectorPresentation::Overlay
                ? DebugInspectorPresentation::DockedRight
                : (window_.impl_->debug_inspector_presentation ==
                           DebugInspectorPresentation::DockedRight
                       ? DebugInspectorPresentation::Detached
                       : DebugInspectorPresentation::Overlay);
        set_debug_inspector_presentation(next_presentation);
        return true;
    }
    if (event.modifiers == ctrl_shift && event.key == KeyCode::W &&
        has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                               DebugOverlayFlags::InspectorPanel) &&
        !window_.impl_->debug_picker_enabled) {
        (void)copy_selected_widget_details_to_clipboard();
        return true;
    }
    if (event.modifiers == ctrl_shift && event.key == KeyCode::R &&
        has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                               DebugOverlayFlags::InspectorPanel) &&
        !window_.impl_->debug_picker_enabled) {
        (void)copy_selected_render_node_details_to_clipboard();
        return true;
    }
    if (event.modifiers == ctrl_shift && event.key == KeyCode::F &&
        has_debug_overlay_flag(window_.impl_->debug_overlay_flags,
                               DebugOverlayFlags::InspectorPanel) &&
        !window_.impl_->debug_picker_enabled) {
        (void)copy_selected_frame_summary_to_clipboard();
        return true;
    }
    if (window_.impl_->debug_picker_enabled && event.key == KeyCode::Escape) {
        set_debug_picker_enabled(false);
        return true;
    }

    // The editor owns typing and navigation, even when the inspector is open.
    // Backends can send a separate text commit for the same key.
    if (window_.impl_->debug_picker_enabled ||
        !has_debug_overlay_flag(debug_overlay_flags(), DebugOverlayFlags::InspectorPanel) ||
        window_.current_text_input_state().has_value()) {
        return false;
    }
    std::vector<std::shared_ptr<Widget>> overlay_widgets;
    overlay_widgets.reserve(window_.impl_->overlays.size());
    for (const auto& overlay : window_.impl_->overlays) {
        overlay_widgets.push_back(overlay.widget);
    }
    auto inspector_entries = build_inspector_entries(
        window_.impl_->child.get(), overlay_widgets, window_.impl_->debug_widget_filter);
    const auto* selected_frame = selected_history_frame(window_.impl_->frame_history,
                                                        window_.impl_->debug_selected_frame_id);
    auto render_entries = selected_frame != nullptr
                              ? build_render_inspector_entries(selected_frame->render_snapshot)
                              : std::vector<RenderInspectorEntry>{};
    auto move_debug_selection = [this, &inspector_entries](int delta) {
        if (inspector_entries.empty()) {
            set_debug_selected_widget(nullptr);
            return;
        }
        const auto normalized_selected =
            normalized_selected_widget(inspector_entries, window_.impl_->debug_selected_widget);
        const auto first_index = first_navigable_entry_index(inspector_entries);
        const auto last_index = last_navigable_entry_index(inspector_entries);
        if (normalized_selected == nullptr) {
            const std::size_t initial_index = delta < 0 ? last_index : first_index;
            set_debug_selected_widget(inspector_entries[initial_index].widget);
            return;
        }
        const auto current_index = selected_entry_index(inspector_entries, normalized_selected);
        const int next_index = std::clamp(static_cast<int>(current_index) + delta,
                                          static_cast<int>(first_index),
                                          static_cast<int>(last_index));
        set_debug_selected_widget(inspector_entries[static_cast<std::size_t>(next_index)].widget);
    };
    auto move_selected_frame = [this](int delta) {
        if (window_.impl_->frame_history.empty()) {
            return;
        }
        const auto current_index = selected_history_index(window_.impl_->frame_history,
                                                          window_.impl_->debug_selected_frame_id);
        const auto next_index = static_cast<std::size_t>(
            std::clamp(static_cast<int>(current_index) + delta,
                       0,
                       static_cast<int>(window_.impl_->frame_history.size() - 1)));
        const uint64_t next_frame_id = window_.impl_->frame_history[next_index].frame_id;
        if (window_.impl_->debug_selected_frame_id == next_frame_id) {
            return;
        }
        window_.impl_->debug_selected_frame_id = next_frame_id;
        sync_debug_selected_render_path();
        window_.request_frame(FrameRequestReason::DebugSelectionChanged);
    };
    auto move_selected_render = [this, &render_entries](int delta) {
        if (render_entries.empty()) {
            window_.impl_->debug_selected_render_path.clear();
            return;
        }
        const auto first_index = first_navigable_render_entry_index(render_entries);
        const auto last_index = last_navigable_render_entry_index(render_entries);
        if (window_.impl_->debug_selected_render_path.empty()) {
            const std::size_t initial_index = delta < 0 ? last_index : first_index;
            window_.impl_->debug_selected_render_path = render_entries[initial_index].path;
            window_.request_frame(FrameRequestReason::DebugSelectionChanged);
            return;
        }
        const auto current_index =
            selected_render_entry_index(render_entries, window_.impl_->debug_selected_render_path);
        const int next_index = std::clamp(static_cast<int>(current_index) + delta,
                                          static_cast<int>(first_index),
                                          static_cast<int>(last_index));
        if (render_entries[static_cast<std::size_t>(next_index)].path ==
            window_.impl_->debug_selected_render_path) {
            return;
        }
        window_.impl_->debug_selected_render_path =
            render_entries[static_cast<std::size_t>(next_index)].path;
        sync_debug_selected_widget_from_render_selection();
        window_.request_frame(FrameRequestReason::DebugSelectionChanged);
    };

    if (event.key == KeyCode::Escape && !window_.impl_->debug_widget_filter.empty()) {
        set_debug_widget_filter({});
        return true;
    }
    if (event.key == KeyCode::Backspace && !window_.impl_->debug_widget_filter.empty()) {
        auto next_filter = window_.impl_->debug_widget_filter;
        next_filter.pop_back();
        set_debug_widget_filter(next_filter);
        return true;
    }
    if (const auto typed = debug_filter_character(event.key, event.modifiers); typed.has_value()) {
        auto next_filter = window_.impl_->debug_widget_filter;
        next_filter += *typed;
        set_debug_widget_filter(next_filter);
        return true;
    }
    if (event.key == KeyCode::Up) {
        move_debug_selection(-1);
        return true;
    }
    if (event.key == KeyCode::Down) {
        move_debug_selection(1);
        return true;
    }
    if (event.key == KeyCode::Left) {
        move_selected_frame(-1);
        return true;
    }
    if (event.key == KeyCode::Right) {
        move_selected_frame(1);
        return true;
    }
    if (event.key == KeyCode::PageUp) {
        move_selected_render(-1);
        return true;
    }
    if (event.key == KeyCode::PageDown) {
        move_selected_render(1);
        return true;
    }
    if (event.key == KeyCode::Home && !inspector_entries.empty()) {
        set_debug_selected_widget(
            inspector_entries[first_navigable_entry_index(inspector_entries)].widget);
        return true;
    }
    if (event.key == KeyCode::End && !inspector_entries.empty()) {
        set_debug_selected_widget(
            inspector_entries[last_navigable_entry_index(inspector_entries)].widget);
        return true;
    }

    return false;
}

void Window::dispatch_key_event(const KeyEvent& event) {
    if (event.type == KeyEvent::Type::Press) {
        impl_->last_input_keyboard = true;
    }
    // A visible modal sheet owns input: game-style polled keys (key_state)
    // must not latch while it is up, or the surface behind keeps reacting.
    const bool modal_overlay_visible = std::any_of(
        impl_->overlays.begin(), impl_->overlays.end(), [](const Impl::OverlayEntry& entry) {
            return entry.modal && entry.widget != nullptr && entry.widget->is_visible();
        });
    if (modal_overlay_visible) {
        impl_->key_state.fill(false);
    } else {
        const auto key_index = static_cast<std::size_t>(event.key);
        if (key_index < impl_->key_state.size()) {
            impl_->key_state[key_index] = event.type == KeyEvent::Type::Press;
        }
    }

    if (event.type == KeyEvent::Type::Press &&
        (has_debug_overlay_flag(impl_->debug_overlay_flags, DebugOverlayFlags::InspectorPanel) ||
         event.modifiers == (Modifiers::Ctrl | Modifiers::Shift)) &&
        inspector().handle_key_press(event)) {
        return;
    }

    if (dispatch_shortcut(event)) {
        return;
    }

    auto dispatch_key_bubble = [this, &event, alive = impl_->alive](Widget* target) {
        std::vector<std::shared_ptr<Widget>> path;
        for (auto* current = target; current != nullptr; current = current->parent()) {
            path.push_back(current->shared_from_this());
        }
        for (const auto& current : path) {
            if (!accepts_input(current.get())) {
                return true;
            }
            current->dispatch_keyboard_controllers(event);
            if (!*alive || !accepts_input(current.get())) {
                return true;
            }
            if (current->handle_key_event(event)) {
                return true;
            }
        }
        return false;
    };

    auto advance_focus = [this](bool reverse) -> bool {
        Widget* scope = impl_->child.get();
        for (auto it = impl_->overlays.rbegin(); it != impl_->overlays.rend(); ++it) {
            if (it->modal && it->widget != nullptr && it->widget->is_visible()) {
                scope = it->widget.get();
                break;
            }
        }

        std::vector<Widget*> focusable_widgets;
        collect_focusable_widgets(scope, focusable_widgets);
        if (focusable_widgets.empty()) {
            focus_widget(nullptr);
            return false;
        }

        const auto current =
            std::find(focusable_widgets.begin(), focusable_widgets.end(), impl_->focused_widget);
        std::size_t index = 0;
        if (current == focusable_widgets.end()) {
            index = reverse ? focusable_widgets.size() - 1 : 0;
        } else if (reverse) {
            index = current == focusable_widgets.begin()
                        ? focusable_widgets.size() - 1
                        : static_cast<std::size_t>((current - focusable_widgets.begin()) - 1);
        } else {
            index = static_cast<std::size_t>((current - focusable_widgets.begin() + 1) %
                                             focusable_widgets.size());
        }

        focus_widget(focusable_widgets[index]);
        return true;
    };

    if (event.type == KeyEvent::Type::Press && event.key == KeyCode::Tab &&
        (event.modifiers == Modifiers::None || event.modifiers == Modifiers::Shift)) {
        (void)advance_focus((event.modifiers & Modifiers::Shift) == Modifiers::Shift);
        return;
    }

    for (auto it = impl_->overlays.rbegin(); it != impl_->overlays.rend(); ++it) {
        if (!it->modal || it->widget == nullptr || !it->widget->is_visible()) {
            continue;
        }

        if (impl_->focused_widget != nullptr &&
            is_descendant_of(impl_->focused_widget, it->widget.get())) {
            (void)dispatch_key_bubble(impl_->focused_widget);
        } else {
            (void)dispatch_key_bubble(it->widget.get());
        }
        return;
    }

    if (impl_->focused_widget != nullptr) {
        (void)dispatch_key_bubble(impl_->focused_widget);
    }
}

void Window::dispatch_text_input_event(const TextInputEvent& event) {
    auto dispatch_text_input_bubble = [this, &event, alive = impl_->alive](Widget* target) {
        std::vector<std::shared_ptr<Widget>> path;
        for (auto* current = target; current != nullptr; current = current->parent()) {
            path.push_back(current->shared_from_this());
        }
        for (const auto& current : path) {
            if (!*alive || !accepts_input(current.get())) {
                return true;
            }
            if (current->handle_text_input_event(event)) {
                return true;
            }
        }
        return false;
    };

    for (auto it = impl_->overlays.rbegin(); it != impl_->overlays.rend(); ++it) {
        if (!it->modal || it->widget == nullptr || !it->widget->is_visible()) {
            continue;
        }

        if (impl_->focused_widget != nullptr &&
            is_descendant_of(impl_->focused_widget, it->widget.get())) {
            (void)dispatch_text_input_bubble(impl_->focused_widget);
        } else {
            (void)dispatch_text_input_bubble(it->widget.get());
        }
        return;
    }

    if (impl_->focused_widget != nullptr) {
        (void)dispatch_text_input_bubble(impl_->focused_widget);
    }
}

void Window::dispatch_window_event(const WindowEvent& event) {
    auto set_hovered_widget = [this](Widget* widget) {
        if (impl_->hovered_widget == widget) {
            return;
        }

        if (impl_->hovered_widget != nullptr) {
            impl_->hovered_widget->set_state_flag(StateFlags::Hovered, false);
        }
        impl_->hovered_widget = widget;
        if (impl_->hovered_widget != nullptr) {
            impl_->hovered_widget->set_state_flag(StateFlags::Hovered, true);
        }
    };

    switch (event.type) {
    case WindowEvent::Type::Resize:
        impl_->config.width = event.width;
        impl_->config.height = event.height;
        impl_->needs_layout = true;
        impl_->resize_signal.emit(event.width, event.height);
        request_frame(FrameRequestReason::Resize);
        break;
    case WindowEvent::Type::ScaleFactorChanged:
        impl_->scale_factor_signal.emit(event.scale_factor);
        request_frame(FrameRequestReason::ScaleFactorChanged);
        break;
    case WindowEvent::Type::Close:
        request_close();
        break;
    case WindowEvent::Type::Expose:
        request_frame(FrameRequestReason::Expose);
        break;
    case WindowEvent::Type::NativeChromeChanged:
        impl_->needs_layout = true;
        impl_->window_state_changed_signal.emit();
        request_frame(FrameRequestReason::Resize);
        break;
    case WindowEvent::Type::FocusIn:
        impl_->window_focused = true;
        if (impl_->child) {
            impl_->child->remove_style_class("window-inactive");
        }
        restore_focus_or_first(impl_->pending_focus_restore);
        request_frame(FrameRequestReason::Expose);
        break;
    case WindowEvent::Type::FocusOut:
        set_hovered_widget(nullptr);
        impl_->current_cursor_shape = CursorShape::Default;
        if (impl_->surface != nullptr) {
            impl_->surface->set_cursor_shape(CursorShape::Default);
        }
        if (impl_->pressed_widget != nullptr) {
            impl_->pressed_widget->set_state_flag(StateFlags::Pressed, false);
            impl_->pressed_widget = nullptr;
        }
        if (impl_->focused_widget != nullptr) {
            impl_->pending_focus_restore = impl_->focused_widget->shared_from_this();
        }
        impl_->window_focused = false;
        if (impl_->child) {
            impl_->child->add_style_class("window-inactive");
        }
        impl_->key_state.fill(false);
        focus_widget(nullptr);
        request_frame(FrameRequestReason::Expose);
        break;
    }
}

NativeSurface* Window::native_surface() const {
    return impl_->surface.get();
}

RendererBackend Window::renderer_backend() const {
    return impl_->renderer != nullptr ? impl_->renderer->backend() : RendererBackend::Software;
}

TextShaper* Window::text_shaper() const {
    return impl_->text_shaper.get();
}

const SystemPreferences& Window::system_preferences() const {
    return impl_->system_preferences;
}

void Window::apply_system_font_preferences_to_shaper(const SystemPreferences& preferences) {
    if (impl_->text_shaper == nullptr) {
        return;
    }
    impl_->text_shaper->set_system_default_family(preferences.system_font_name.value_or(""), false);
    impl_->text_shaper->set_system_document_family(
        preferences.system_document_font_name.value_or(""));
    impl_->text_shaper->set_system_default_family(
        preferences.system_monospace_font_name.value_or(""), true);
}

bool Window::begin_system_move(std::uint32_t native_serial) {
    return impl_->surface != nullptr && impl_->surface->begin_system_move(native_serial);
}

void Window::show_overlay(std::shared_ptr<Widget> overlay, bool modal) {
    if (overlay == nullptr) {
        return;
    }

    for (auto& entry : impl_->overlays) {
        if (entry.widget.get() == overlay.get()) {
            append_unique_widget(impl_->dirty_widgets, entry.widget.get());
            entry.widget = std::move(overlay);
            entry.modal = modal;
            if (modal) {
                // A re-shown modal sheet re-takes the keyboard. Focus already
                // inside it must not overwrite the restore target with a
                // widget from the sheet itself.
                if (impl_->focused_widget == nullptr ||
                    !is_descendant_of(impl_->focused_widget, entry.widget.get())) {
                    if (impl_->focused_widget != nullptr) {
                        entry.previous_focus = impl_->focused_widget->shared_from_this();
                    }
                    std::vector<Widget*> focusable;
                    collect_focusable_widgets(entry.widget.get(), focusable);
                    focus_widget(focusable.empty() ? entry.widget.get() : focusable.front());
                }
                impl_->key_state.fill(false);
            } else {
                entry.previous_focus = std::weak_ptr<Widget>{};
            }
            entry.widget->set_host_window(this);
            append_unique_widget(impl_->dirty_widgets, entry.widget.get());
            impl_->needs_layout = true;
            request_frame(FrameRequestReason::OverlayChanged);
            sync_native_toolbar_state();
            return;
        }
    }

    overlay->require_detached();
    overlay->set_host_window(this);
    append_unique_widget(impl_->dirty_widgets, overlay.get());
    Widget* overlay_ptr = overlay.get();
    impl_->overlays.push_back({std::move(overlay),
                               modal,
                               modal && impl_->focused_widget != nullptr
                                   ? impl_->focused_widget->shared_from_this()
                                   : std::weak_ptr<Widget>{}});
    if (modal) {
        // Modal sheets own the keyboard: move focus inside so Tab, Return,
        // and Escape operate on the sheet instead of the occluded surface,
        // and drop latched polled keys so consumers behind the sheet see a
        // clean state.
        std::vector<Widget*> focusable;
        collect_focusable_widgets(overlay_ptr, focusable);
        focus_widget(focusable.empty() ? overlay_ptr : focusable.front());
        impl_->key_state.fill(false);
    }
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::OverlayChanged);
    sync_native_toolbar_state();
}

void Window::dismiss_overlay(Widget& overlay) {
    auto it = std::find_if(
        impl_->overlays.begin(), impl_->overlays.end(), [&](const Impl::OverlayEntry& entry) {
            return entry.widget.get() == &overlay;
        });
    if (it == impl_->overlays.end()) {
        return;
    }

    if (impl_->hovered_widget != nullptr && is_descendant_of(impl_->hovered_widget, &overlay)) {
        impl_->hovered_widget->set_state_flag(StateFlags::Hovered, false);
        impl_->hovered_widget = nullptr;
    }
    if (impl_->pressed_widget != nullptr && is_descendant_of(impl_->pressed_widget, &overlay)) {
        impl_->pressed_widget->set_state_flag(StateFlags::Pressed, false);
        impl_->pressed_widget = nullptr;
    }
    if (impl_->focused_widget != nullptr && is_descendant_of(impl_->focused_widget, &overlay)) {
        focus_widget(nullptr);
    }

    auto restore_focus = it->previous_focus;

    for (const auto& rect : it->widget->debug_damage_regions()) {
        impl_->preserved_overlay_damage_regions.push_back(rect);
    }
    for (const auto& rect : it->widget->debug_preserved_damage_regions()) {
        impl_->preserved_overlay_damage_regions.push_back(rect);
    }

    it->widget->set_host_window(nullptr);
    impl_->overlays.erase(it);
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::OverlayChanged);

    restore_focus_or_first(restore_focus);
    sync_native_toolbar_state();
}

void Window::restore_focus_or_first(const std::weak_ptr<Widget>& previous) {
    if (const auto widget = previous.lock()) {
        focus_widget(widget.get());
    }
    if (impl_->focused_widget != nullptr) {
        return;
    }
    Widget* scope = impl_->child.get();
    for (const auto& entry : std::views::reverse(impl_->overlays)) {
        if (entry.modal && entry.widget != nullptr && entry.widget->is_visible()) {
            scope = entry.widget.get();
            break;
        }
    }
    std::vector<Widget*> focusable;
    collect_focusable_widgets(scope, focusable);
    if (!focusable.empty()) {
        focus_widget(focusable.front());
    }
}

Signal<>& Window::on_close_requested() {
    return impl_->close_requested;
}

Signal<int, int>& Window::on_resize() {
    return impl_->resize_signal;
}

Signal<float>& Window::on_scale_factor_changed() {
    return impl_->scale_factor_signal;
}

Signal<>& Window::on_window_state_changed() {
    return impl_->window_state_changed_signal;
}

} // namespace nk
