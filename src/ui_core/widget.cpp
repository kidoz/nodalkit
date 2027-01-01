#include "../style/text_scale.h"
#include "../text/text_boundaries.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <nk/controllers/event_controller.h>
#include <nk/layout/layout_manager.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/snapshot_context.h>
#include <nk/runtime/event_loop.h>
#include <nk/style/theme.h>
#include <nk/style/theme_defaults.h>
#include <nk/text/font.h>
#include <nk/text/text_shaper.h>
#include <nk/ui_core/widget.h>
#include <stdexcept>
#include <utility>

namespace nk {

namespace {

/// Try widget-level rule resolution only (no global token fallback).
/// `min_specificity` = 1 skips the selector-less base defaults so a parent's
/// class-specific value can be inherited in preference to the generic default.
const StyleValue* resolve_widget_rule(const Theme& theme,
                                      const std::vector<std::string>& classes,
                                      StateFlags state,
                                      std::string_view property_name,
                                      int min_specificity = 0) {
    const auto* value = theme.resolve({}, classes, state, property_name, min_specificity);

    // Allow properties to alias semantic tokens by string name.
    int depth = 0;
    while (value != nullptr && std::holds_alternative<std::string>(*value) && depth < 4) {
        value = theme.token(std::get<std::string>(*value));
        ++depth;
    }

    return value;
}

/// Properties that cascade from parent to child when the child has no
/// explicit value set by a style rule. Modeled after CSS inherited
/// properties — text-related properties inherit; box/visual properties
/// (background, border, corner-radius) do not.
bool is_inheritable_property(std::string_view name) {
    return name == "text-color" || name == "font-family" || name == "font-size" ||
           name == "font-weight";
}

[[nodiscard]] bool rect_is_empty(Rect rect) {
    return rect.width <= 0.0F || rect.height <= 0.0F;
}

[[nodiscard]] bool rects_overlap_or_touch(Rect lhs, Rect rhs) {
    return lhs.x <= rhs.right() && rhs.x <= lhs.right() && lhs.y <= rhs.bottom() &&
           rhs.y <= lhs.bottom();
}

[[nodiscard]] Rect union_rect(Rect lhs, Rect rhs) {
    const float x0 = std::min(lhs.x, rhs.x);
    const float y0 = std::min(lhs.y, rhs.y);
    const float x1 = std::max(lhs.right(), rhs.right());
    const float y1 = std::max(lhs.bottom(), rhs.bottom());
    return {x0, y0, std::max(0.0F, x1 - x0), std::max(0.0F, y1 - y0)};
}

} // namespace

struct Widget::Impl {
    Widget* parent = nullptr;
    std::vector<std::shared_ptr<Widget>> children;
    std::vector<std::shared_ptr<EventController>> controllers;
    std::unique_ptr<LayoutManager> layout_manager;

    Rect allocation{};
    Rect previous_allocation{};
    StateFlags state = StateFlags::None;
    std::vector<std::string> style_classes;
    std::string debug_name;
    std::string tooltip;
    bool tooltip_shown = false;
    CallbackHandle tooltip_timer{};

    bool visible = true;
    bool sensitive = true;
    bool focusable = false;
    bool has_allocation = false;
    bool has_previous_allocation = false;
    bool retain_size_when_hidden = false;
    Insets margin{};
    Insets padding{};
    SizePolicy horizontal_size_policy = SizePolicy::Preferred;
    SizePolicy vertical_size_policy = SizePolicy::Preferred;
    uint8_t horizontal_stretch = 0;
    uint8_t vertical_stretch = 0;
    Window* host_window = nullptr;
    uint64_t host_revision = 0;
    std::unique_ptr<Accessible> accessible;
    WidgetHotspotCounters debug_hotspot_counters;
    bool debug_pending_redraw = false;
    bool debug_pending_layout = false;
    bool debug_has_last_measure = false;
    Constraints debug_last_measure_constraints{};
    SizeRequest debug_last_size_request{};
    std::vector<Rect> queued_redraw_regions;
    std::vector<Rect> preserved_damage_regions;

    Signal<> on_map;
    Signal<> on_unmap;
    Signal<> on_destroy;
    Signal<DragDropEvent&> on_drag_enter;
    Signal<DragDropEvent&> on_drag_motion;
    Signal<DragDropEvent&> on_drag_leave;
    Signal<DragDropEvent&> on_drop;
};

Widget::Widget() : impl_(std::make_unique<Impl>()) {}

Widget::~Widget() {
    cancel_tooltip_timer();
    impl_->on_destroy.emit();
    if (impl_->host_window != nullptr) {
        impl_->host_window->purge_dirty_widget(*this);
    }
    for (auto& child : impl_->children) {
        child->impl_->parent = nullptr;
        child->set_host_window(nullptr);
    }
    for (auto& controller : impl_->controllers) {
        controller->set_widget(nullptr);
    }
}

// --- Tree ---

Widget* Widget::parent() const {
    return impl_->parent;
}

std::span<const std::shared_ptr<Widget>> Widget::children() const {
    return impl_->children;
}

// --- Visibility / Sensitivity ---

bool Widget::is_visible() const {
    return impl_->visible;
}

void Widget::set_visible(bool visible) {
    if (impl_->visible != visible) {
        const auto keep_alive = weak_from_this().lock();
        impl_->visible = visible;
        if (visible) {
            impl_->on_map.emit();
        } else {
            impl_->on_unmap.emit();
            if (impl_->host_window != nullptr) {
                impl_->host_window->handle_widget_state_change(*this);
            }
        }
        sync_accessible_state();
        queue_layout();
        sync_tooltip();
    }
}

bool Widget::is_sensitive() const {
    return impl_->sensitive;
}

void Widget::set_sensitive(bool sensitive) {
    if (impl_->sensitive != sensitive) {
        const auto keep_alive = weak_from_this().lock();
        impl_->sensitive = sensitive;
        if (!sensitive) {
            set_state_flag(StateFlags::Disabled, true);
            if (impl_->host_window != nullptr) {
                impl_->host_window->handle_widget_state_change(*this);
            }
        } else {
            set_state_flag(StateFlags::Disabled, false);
        }
        sync_accessible_state();
        queue_redraw();
    }
}

// --- State ---

StateFlags Widget::state_flags() const {
    return impl_->state;
}

void Widget::set_state_flag(StateFlags flag, bool active) {
    auto previous = impl_->state;
    if (active) {
        impl_->state = impl_->state | flag;
    } else {
        impl_->state = impl_->state & ~flag;
    }
    if (impl_->state != previous) {
        // Some stateful widgets paint transient content outside their base
        // allocation (for example a hovered control's tooltip). Preserve the
        // old footprint before the state changes so clearing that state also
        // damages the pixels occupied by the old transient content.
        preserve_damage_regions_for_next_redraw();
        sync_accessible_state();
        queue_redraw();
        const bool tooltip_state_changed = has_flag(previous, StateFlags::Hovered) !=
                                               has_flag(impl_->state, StateFlags::Hovered) ||
                                           has_flag(previous, StateFlags::Focused) !=
                                               has_flag(impl_->state, StateFlags::Focused) ||
                                           has_flag(previous, StateFlags::FocusVisible) !=
                                               has_flag(impl_->state, StateFlags::FocusVisible);
        if (tooltip_state_changed) {
            sync_tooltip();
        }
    }
}

// --- Style classes ---

void Widget::add_style_class(std::string_view name) {
    const auto s = std::string(name);
    auto& classes = impl_->style_classes;
    if (std::find(classes.begin(), classes.end(), s) == classes.end()) {
        classes.push_back(s);
        queue_redraw();
    }
}

void Widget::remove_style_class(std::string_view name) {
    auto& classes = impl_->style_classes;
    const auto s = std::string(name);
    if (auto it = std::find(classes.begin(), classes.end(), s); it != classes.end()) {
        classes.erase(it);
        queue_redraw();
    }
}

bool Widget::has_style_class(std::string_view name) const {
    const auto& classes = impl_->style_classes;
    const auto s = std::string(name);
    return std::find(classes.begin(), classes.end(), s) != classes.end();
}

std::span<const std::string> Widget::style_classes() const {
    return impl_->style_classes;
}

void Widget::set_debug_name(std::string_view name) {
    const auto value = std::string(name);
    if (impl_->debug_name == value) {
        return;
    }
    impl_->debug_name = value;
}

std::string_view Widget::debug_name() const {
    return impl_->debug_name;
}

void Widget::set_tooltip(std::string text) {
    if (impl_->tooltip == text) {
        return;
    }
    impl_->tooltip = std::move(text);
    ensure_accessible().set_description(impl_->tooltip);
    sync_tooltip();
}

std::string_view Widget::tooltip() const {
    return impl_->tooltip;
}

bool Widget::tooltip_trigger_active() const {
    if (impl_->tooltip.empty() || !impl_->visible) {
        return false;
    }
    const bool hovered = has_flag(impl_->state, StateFlags::Hovered);
    const bool keyboard_focus = has_flag(impl_->state, StateFlags::Focused) &&
                                has_flag(impl_->state, StateFlags::FocusVisible);
    return hovered || keyboard_focus;
}

void Widget::cancel_tooltip_timer() {
    if (!impl_->tooltip_timer.valid()) {
        return;
    }
    if (auto* loop = EventLoop::current()) {
        loop->cancel(impl_->tooltip_timer);
    }
    impl_->tooltip_timer = {};
}

void Widget::sync_tooltip() {
    const bool keyboard_focus = has_flag(impl_->state, StateFlags::Focused) &&
                                has_flag(impl_->state, StateFlags::FocusVisible);
    if (!tooltip_trigger_active()) {
        cancel_tooltip_timer();
        if (impl_->tooltip_shown) {
            preserve_damage_regions_for_next_redraw();
            impl_->tooltip_shown = false;
            queue_redraw();
        }
        return;
    }
    if (keyboard_focus || impl_->tooltip_shown) {
        cancel_tooltip_timer();
        if (!impl_->tooltip_shown) {
            impl_->tooltip_shown = true;
            queue_redraw();
        }
        return;
    }
    if (impl_->tooltip_timer.valid() || weak_from_this().expired()) {
        return;
    }
    auto* loop = EventLoop::current();
    if (loop == nullptr) {
        impl_->tooltip_shown = true;
        queue_redraw();
        return;
    }
    impl_->tooltip_timer = loop->set_timeout(
        std::chrono::milliseconds{400},
        [weak = weak_from_this()] {
            auto widget = weak.lock();
            if (widget == nullptr) {
                return;
            }
            widget->impl_->tooltip_timer = {};
            if (!widget->tooltip_trigger_active()) {
                return;
            }
            widget->impl_->tooltip_shown = true;
            widget->queue_redraw();
        },
        "widget-tooltip");
}

Rect Widget::tooltip_bounds() const {
    const auto font = FontDescriptor{.family = {}, .size = 12.0F, .weight = FontWeight::Regular};
    const auto measured = measure_text(impl_->tooltip, font);
    const float width = measured.width + 16.0F;
    const float height = std::max(24.0F, measured.height + 8.0F);
    float x = allocation().x;
    float y = allocation().bottom() + 4.0F;
    if (impl_->host_window != nullptr) {
        const auto window_size = impl_->host_window->size();
        if (y + height > window_size.height && allocation().y >= height + 4.0F) {
            y = allocation().y - height - 4.0F;
        }
        if (x + width > window_size.width) {
            x = std::max(0.0F, window_size.width - width);
        }
    }
    return {x, y, width, height};
}

void Widget::paint_tooltip(SnapshotContext& ctx) const {
    if (!impl_->tooltip_shown || impl_->tooltip.empty()) {
        return;
    }
    const auto bounds = tooltip_bounds();
    const auto font = FontDescriptor{.family = {}, .size = 12.0F, .weight = FontWeight::Regular};
    const auto measured = measure_text(impl_->tooltip, font);
    ctx.push_overlay_container(bounds);
    ctx.add_rounded_rect(
        bounds, theme_color("tooltip-background", Color{0.15F, 0.15F, 0.17F, 0.95F}), 4.0F);
    ctx.add_text(
        {bounds.x + 8.0F, bounds.y + std::max(0.0F, (bounds.height - measured.height) * 0.5F)},
        impl_->tooltip,
        theme_color("tooltip-text", Color{1.0F, 1.0F, 1.0F, 1.0F}),
        font);
    ctx.pop_container();
}

// --- Layout ---

bool Widget::has_height_for_width() const {
    if (impl_->layout_manager) {
        return impl_->layout_manager->has_height_for_width(*this);
    }
    return false;
}

float Widget::height_for_width(float width) const {
    if (impl_->layout_manager) {
        const auto p = padding();
        return impl_->layout_manager->height_for_width(*this,
                                                       std::max(0.0F, width - p.left - p.right)) +
               p.top + p.bottom;
    }
    return measure(Constraints::unbounded()).natural_height;
}

SizeRequest Widget::measure(const Constraints& constraints) const {
    if (impl_->layout_manager) {
        const auto p = padding();
        const auto horizontal = p.left + p.right;
        const auto vertical = p.top + p.bottom;
        auto inner = constraints;
        inner.min_width = std::max(0.0F, inner.min_width - horizontal);
        inner.max_width = std::max(0.0F, inner.max_width - horizontal);
        inner.min_height = std::max(0.0F, inner.min_height - vertical);
        inner.max_height = std::max(0.0F, inner.max_height - vertical);
        auto request = impl_->layout_manager->measure(*this, inner);
        request.minimum_width += horizontal;
        request.natural_width += horizontal;
        request.minimum_height += vertical;
        request.natural_height += vertical;
        return request;
    }
    return {};
}

SizeRequest Widget::measure_for_diagnostics(const Constraints& constraints) const {
    ++impl_->debug_hotspot_counters.measure_count;
    const auto request = measure(constraints);
    impl_->debug_has_last_measure = true;
    impl_->debug_last_measure_constraints = constraints;
    impl_->debug_last_size_request = request;
    return request;
}

void Widget::allocate(const Rect& allocation) {
    ++impl_->debug_hotspot_counters.allocate_count;
    if (impl_->has_allocation) {
        preserve_damage_regions_for_next_redraw();
        impl_->previous_allocation = impl_->allocation;
        impl_->has_previous_allocation = true;
    }
    impl_->allocation = allocation;
    impl_->has_allocation = true;
    impl_->debug_pending_layout = false;
    if (impl_->layout_manager) {
        impl_->layout_manager->allocate(*this, content_rect());
    }
}

const Rect& Widget::allocation() const {
    return impl_->allocation;
}

void Widget::set_layout_manager(std::unique_ptr<LayoutManager> lm) {
    impl_->layout_manager = std::move(lm);
    queue_layout();
}

LayoutManager* Widget::layout_manager() const {
    return impl_->layout_manager.get();
}

SizePolicy Widget::horizontal_size_policy() const {
    return impl_->horizontal_size_policy;
}

void Widget::set_horizontal_size_policy(SizePolicy policy) {
    if (impl_->horizontal_size_policy == policy) {
        return;
    }
    impl_->horizontal_size_policy = policy;
    queue_layout();
}

SizePolicy Widget::vertical_size_policy() const {
    return impl_->vertical_size_policy;
}

void Widget::set_vertical_size_policy(SizePolicy policy) {
    if (impl_->vertical_size_policy == policy) {
        return;
    }
    impl_->vertical_size_policy = policy;
    queue_layout();
}

uint8_t Widget::horizontal_stretch() const {
    return impl_->horizontal_stretch;
}

void Widget::set_horizontal_stretch(uint8_t stretch) {
    if (impl_->horizontal_stretch == stretch) {
        return;
    }
    impl_->horizontal_stretch = stretch;
    queue_layout();
}

uint8_t Widget::vertical_stretch() const {
    return impl_->vertical_stretch;
}

void Widget::set_vertical_stretch(uint8_t stretch) {
    if (impl_->vertical_stretch == stretch) {
        return;
    }
    impl_->vertical_stretch = stretch;
    queue_layout();
}

bool Widget::retain_size_when_hidden() const {
    return impl_->retain_size_when_hidden;
}

void Widget::set_retain_size_when_hidden(bool retain) {
    if (impl_->retain_size_when_hidden == retain) {
        return;
    }
    impl_->retain_size_when_hidden = retain;
    queue_layout();
}

// --- Margin and padding ---

Insets Widget::margin() const {
    return impl_->margin;
}

void Widget::set_margin(Insets margin) {
    if (impl_->margin == margin) {
        return;
    }
    impl_->margin = margin;
    queue_layout();
}

Insets Widget::padding() const {
    return impl_->padding;
}

void Widget::set_padding(Insets padding) {
    if (impl_->padding == padding) {
        return;
    }
    impl_->padding = padding;
    queue_layout();
    queue_redraw();
}

Rect Widget::content_rect() const {
    const auto& a = impl_->allocation;
    const auto& p = impl_->padding;
    return {
        a.x + p.left,
        a.y + p.top,
        std::max(0.0F, a.width - p.left - p.right),
        std::max(0.0F, a.height - p.top - p.bottom),
    };
}

// --- Focus ---

bool Widget::is_focusable() const {
    return impl_->focusable;
}

void Widget::set_focusable(bool focusable) {
    if (impl_->focusable == focusable) {
        return;
    }
    impl_->focusable = focusable;
    if (impl_->accessible != nullptr) {
        if (focusable) {
            impl_->accessible->add_action(AccessibleAction::Focus, [this]() {
                grab_focus();
                return true;
            });
        } else {
            impl_->accessible->remove_action(AccessibleAction::Focus);
        }
    }
    if (!focusable && impl_->host_window) {
        impl_->host_window->handle_widget_state_change(*this);
    }
}

void Widget::grab_focus() {
    if (impl_->host_window != nullptr) {
        impl_->host_window->focus_widget(this);
        return;
    }
    set_state_flag(StateFlags::Focused, true);
    dispatch_focus_controllers(true);
    on_focus_changed(true);
}

Accessible* Widget::accessible() {
    return impl_->accessible.get();
}

const Accessible* Widget::accessible() const {
    return impl_->accessible.get();
}

Accessible& Widget::ensure_accessible() {
    if (!impl_->accessible) {
        impl_->accessible = std::make_unique<Accessible>();
        if (impl_->focusable) {
            impl_->accessible->add_action(AccessibleAction::Focus, [this]() {
                grab_focus();
                return true;
            });
        }
    }
    sync_accessible_state();
    return *impl_->accessible;
}

WidgetHotspotCounters Widget::debug_hotspot_counters() const {
    return impl_->debug_hotspot_counters;
}

bool Widget::debug_pending_redraw() const {
    return impl_->debug_pending_redraw;
}

bool Widget::debug_pending_layout() const {
    return impl_->debug_pending_layout;
}

bool Widget::debug_has_last_measure() const {
    return impl_->debug_has_last_measure;
}

Constraints Widget::debug_last_measure_constraints() const {
    return impl_->debug_last_measure_constraints;
}

SizeRequest Widget::debug_last_size_request() const {
    return impl_->debug_last_size_request;
}

std::vector<Rect> Widget::debug_damage_regions() const {
    return damage_regions();
}

std::span<const Rect> Widget::debug_preserved_damage_regions() const {
    return impl_->preserved_damage_regions;
}

bool Widget::debug_has_previous_allocation() const {
    return impl_->has_previous_allocation;
}

Rect Widget::debug_previous_allocation() const {
    return impl_->previous_allocation;
}

// --- Invalidation ---

void Widget::queue_redraw() {
    impl_->debug_pending_redraw = true;
    impl_->queued_redraw_regions.clear();
    if (impl_->host_window) {
        impl_->host_window->note_widget_redraw_request(*this);
    }
}

void Widget::queue_redraw(Rect damage) {
    if (rect_is_empty(damage)) {
        return;
    }
    // Preserve a full pending frame while still notifying the host about
    // input state changes on a focused widget.
    if (impl_->host_window && impl_->debug_pending_redraw && impl_->queued_redraw_regions.empty()) {
        queue_redraw();
        return;
    }

    bool merged = false;
    for (auto& existing : impl_->queued_redraw_regions) {
        if (rects_overlap_or_touch(existing, damage)) {
            existing = union_rect(existing, damage);
            merged = true;
            break;
        }
    }
    if (!merged) {
        impl_->queued_redraw_regions.push_back(damage);
    }

    impl_->debug_pending_redraw = true;
    if (impl_->host_window) {
        impl_->host_window->note_widget_redraw_request(*this);
    }
}

void Widget::queue_layout() {
    impl_->debug_pending_layout = true;
    if (impl_->host_window) {
        impl_->host_window->note_widget_layout_request(*this);
    }
}

// --- Controllers ---

void Widget::add_controller(std::shared_ptr<EventController> controller) {
    if (!controller || controller->widget()) {
        throw std::invalid_argument("Controller must be non-null and detached");
    }
    impl_->controllers.push_back(controller);
    controller->set_widget(this);
}

void Widget::dispatch_pointer_controllers(const MouseEvent& event) {
    const auto controllers = impl_->controllers;
    for (const auto& controller : controllers) {
        if (controller->widget() != this) {
            continue;
        }
        auto* pointer = dynamic_cast<PointerController*>(controller.get());
        if (pointer == nullptr) {
            continue;
        }

        switch (event.type) {
        case MouseEvent::Type::Enter:
            pointer->on_enter().emit(event.x, event.y);
            break;
        case MouseEvent::Type::Leave:
            pointer->on_leave().emit();
            break;
        case MouseEvent::Type::Move:
            pointer->on_motion().emit(event.x, event.y);
            break;
        case MouseEvent::Type::Press:
            pointer->on_pressed().emit(event.x, event.y, event.button);
            break;
        case MouseEvent::Type::Release:
            pointer->on_released().emit(event.x, event.y, event.button);
            break;
        case MouseEvent::Type::Scroll:
        case MouseEvent::Type::DragStart:
        case MouseEvent::Type::DragUpdate:
        case MouseEvent::Type::DragEnd:
            break;
        }
    }
}

void Widget::dispatch_keyboard_controllers(const KeyEvent& event) {
    const auto controllers = impl_->controllers;
    for (const auto& controller : controllers) {
        if (controller->widget() != this) {
            continue;
        }
        auto* keyboard = dynamic_cast<KeyboardController*>(controller.get());
        if (keyboard == nullptr) {
            continue;
        }

        if (event.type == KeyEvent::Type::Press) {
            keyboard->on_key_pressed().emit(static_cast<int>(event.key),
                                            static_cast<int>(event.modifiers));
        } else {
            keyboard->on_key_released().emit(static_cast<int>(event.key),
                                             static_cast<int>(event.modifiers));
        }
    }
}

void Widget::dispatch_focus_controllers(bool focused) {
    const auto controllers = impl_->controllers;
    for (const auto& controller : controllers) {
        if (controller->widget() != this) {
            continue;
        }
        auto* focus = dynamic_cast<FocusController*>(controller.get());
        if (focus == nullptr) {
            continue;
        }

        if (focused) {
            focus->on_focus_in().emit();
        } else {
            focus->on_focus_out().emit();
        }
    }
}

void Widget::sync_accessible_state() {
    if (!impl_->accessible) {
        return;
    }
    impl_->accessible->set_hidden(!impl_->visible);
    impl_->accessible->set_state(impl_->state);
}

// --- Signals ---

Signal<>& Widget::on_map() {
    return impl_->on_map;
}

Signal<>& Widget::on_unmap() {
    return impl_->on_unmap;
}

Signal<>& Widget::on_destroy() {
    return impl_->on_destroy;
}

Signal<DragDropEvent&>& Widget::on_drag_enter() {
    return impl_->on_drag_enter;
}

Signal<DragDropEvent&>& Widget::on_drag_motion() {
    return impl_->on_drag_motion;
}

Signal<DragDropEvent&>& Widget::on_drag_leave() {
    return impl_->on_drag_leave;
}

Signal<DragDropEvent&>& Widget::on_drop() {
    return impl_->on_drop;
}

// --- Child management ---

void Widget::require_detached() const {
    if (impl_->parent != nullptr || impl_->host_window != nullptr) {
        throw std::invalid_argument("Widget must be detached from its tree and window");
    }
}

void Widget::validate_child(const std::shared_ptr<Widget>& child) const {
    if (!child) {
        throw std::invalid_argument("Child must be non-null");
    }
    child->require_detached();
    for (const auto* ancestor = this; ancestor != nullptr; ancestor = ancestor->parent()) {
        if (ancestor == child.get()) {
            throw std::invalid_argument("Widget trees cannot contain cycles");
        }
    }
}

void Widget::append_child(std::shared_ptr<Widget> child) {
    insert_child(impl_->children.size(), std::move(child));
}

void Widget::insert_child(std::size_t index, std::shared_ptr<Widget> child) {
    validate_child(child);
    auto& children = impl_->children;
    const auto pos =
        children.begin() + static_cast<std::ptrdiff_t>(std::min(index, children.size()));
    children.insert(pos, child);
    child->impl_->parent = this;
    queue_layout();
    child->set_host_window(impl_->host_window);
}

void Widget::replace_child(std::shared_ptr<Widget>& slot,
                           std::shared_ptr<Widget> child,
                           std::optional<std::size_t> index) {
    if (slot == child) {
        return;
    }
    const auto keep_alive = weak_from_this().lock();
    if (child) {
        validate_child(child);
    }
    // A nested setter must see the new slot and must not be overwritten on return.
    auto old = std::exchange(slot, child);
    if (child) {
        insert_child(index.value_or(impl_->children.size()), child);
    }
    if (old) {
        remove_child(*old);
    }
}

void Widget::remove_child(Widget& child) {
    auto& children = impl_->children;
    const auto it = std::find_if(
        children.rbegin(), children.rend(), [&](const auto& item) { return item.get() == &child; });
    if (it == children.rend()) {
        return;
    }
    auto outgoing = std::move(*it);
    children.erase(std::prev(it.base()));
    outgoing->impl_->parent = nullptr;
    queue_layout();
    outgoing->set_host_window(nullptr);
}

void Widget::clear_children() {
    // Only remove the original children. A listener may add or remove siblings.
    const auto keep_alive = weak_from_this().lock();
    const auto children = impl_->children;
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        if ((*it)->parent() == this) {
            remove_child(**it);
        }
    }
}

void Widget::set_host_window(Window* window) {
    auto* previous = impl_->host_window;
    if (previous == window) {
        return;
    }

    // Change the whole subtree before notifying user code. No old host pointer
    // may remain in a descendant if a focus or host listener destroys the window.
    struct Notice {
        std::shared_ptr<Widget> widget;
        uint64_t revision;
    };

    std::vector<Notice> notices;
    const auto collect = [&](auto&& self, Widget& node) -> void {
        notices.push_back({node.shared_from_this(), node.impl_->host_revision + 1});
        for (const auto& child : node.impl_->children) {
            self(self, *child);
        }
    };
    collect(collect, *this);
    for (const auto& [widget, revision] : notices) {
        if (previous) {
            previous->purge_dirty_widget(*widget);
        }
        widget->impl_->host_window = window;
        widget->impl_->host_revision = revision;
    }
    if (previous) {
        previous->handle_widget_detached(*this);
    }
    for (const auto& [widget, revision] : notices) {
        if (widget->impl_->host_revision == revision) {
            widget->on_host_window_changed(window);
        }
    }
}

void Widget::dispatch_host_window_notice() {
    const auto keep_alive = shared_from_this();
    const auto revision = impl_->host_revision;
    const auto children = impl_->children;
    on_host_window_changed(impl_->host_window);
    for (const auto& child : children) {
        if (impl_->host_revision != revision) {
            return;
        }
        if (child->parent() == this) {
            child->dispatch_host_window_notice();
        }
    }
}

void Widget::on_host_window_changed(Window* /*window*/) {}

Color Widget::theme_color(std::string_view property_name, Color fallback) const {
    auto theme = Theme::active();
    if (!theme) {
        return fallback;
    }

    // 1. Try this widget's own rules. For inheritable properties the
    //    selector-less base defaults are deferred so a parent's class-specific
    //    value can still cascade in preference to the generic default.
    const bool inheritable = is_inheritable_property(property_name);
    const auto* value = resolve_widget_rule(
        *theme, impl_->style_classes, impl_->state, property_name, inheritable ? 1 : 0);

    // 2. Inheritable properties cascade from parent to child, then fall back
    //    to this widget's base-rule default.
    if (value == nullptr && inheritable) {
        for (const Widget* p = parent(); p != nullptr; p = p->parent()) {
            value = resolve_widget_rule(
                *theme, p->impl_->style_classes, p->impl_->state, property_name, 1);
            if (value != nullptr) {
                break;
            }
        }
        if (value == nullptr) {
            value = resolve_widget_rule(*theme, impl_->style_classes, impl_->state, property_name);
        }
    }

    // 3. Global token fallback.
    if (value == nullptr) {
        value = theme->token(property_name);
        int depth = 0;
        while (value != nullptr && std::holds_alternative<std::string>(*value) && depth < 4) {
            value = theme->token(std::get<std::string>(*value));
            ++depth;
        }
    }

    if (value != nullptr && std::holds_alternative<Color>(*value)) {
        return std::get<Color>(*value);
    }
    return fallback;
}

Color Widget::theme_color(std::string_view property_name) const {
    for (const auto& entry : ThemeColorDefaults) {
        if (entry.property != property_name) {
            continue;
        }
        // Prefer the entry's semantic token resolved against the active theme,
        // so a property no rule covers still follows the current palette
        // (dark, high contrast, accent override). The constexpr light value is
        // only the last-resort safety net for a theme missing the token.
        if (auto theme = Theme::active()) {
            const StyleValue* value = theme->token(entry.token);
            int depth = 0;
            while (value != nullptr && std::holds_alternative<std::string>(*value) && depth < 4) {
                value = theme->token(std::get<std::string>(*value));
                ++depth;
            }
            if (value != nullptr && std::holds_alternative<Color>(*value)) {
                return theme_color(property_name, std::get<Color>(*value));
            }
        }
        return theme_color(property_name, entry.value);
    }
    assert(false && "property is missing from ThemeColorDefaults");
    return theme_color(property_name, Color{});
}

float Widget::theme_number(std::string_view property_name, float fallback) const {
    auto theme = Theme::active();
    if (!theme) {
        return fallback;
    }

    // 1. Try this widget's own rules. For inheritable properties the
    //    selector-less base defaults are deferred so a parent's class-specific
    //    value can still cascade in preference to the generic default.
    const bool inheritable = is_inheritable_property(property_name);
    const auto* value = resolve_widget_rule(
        *theme, impl_->style_classes, impl_->state, property_name, inheritable ? 1 : 0);

    // 2. Inheritable properties cascade from parent to child, then fall back
    //    to this widget's base-rule default.
    if (value == nullptr && inheritable) {
        for (const Widget* p = parent(); p != nullptr; p = p->parent()) {
            value = resolve_widget_rule(
                *theme, p->impl_->style_classes, p->impl_->state, property_name, 1);
            if (value != nullptr) {
                break;
            }
        }
        if (value == nullptr) {
            value = resolve_widget_rule(*theme, impl_->style_classes, impl_->state, property_name);
        }
    }

    // 3. Global token fallback.
    if (value == nullptr) {
        value = theme->token(property_name);
        int depth = 0;
        while (value != nullptr && std::holds_alternative<std::string>(*value) && depth < 4) {
            value = theme->token(std::get<std::string>(*value));
            ++depth;
        }
    }

    if (value != nullptr && std::holds_alternative<float>(*value)) {
        return std::get<float>(*value);
    }
    return fallback;
}

std::string Widget::theme_string(std::string_view property_name, std::string_view fallback) const {
    auto theme = Theme::active();
    if (!theme) {
        return std::string(fallback);
    }

    // String policy values must not be dereferenced blindly: "overlay" is a
    // value, not a token name. Resolve the raw rule value, then follow token
    // indirection only while the string names an existing token.
    const StyleValue* value =
        theme->resolve({}, impl_->style_classes, impl_->state, property_name, 0);
    if (value == nullptr) {
        value = theme->token(property_name);
    }
    int depth = 0;
    while (value != nullptr && std::holds_alternative<std::string>(*value) && depth < 4) {
        const auto* target = theme->token(std::get<std::string>(*value));
        if (target == nullptr) {
            break;
        }
        value = target;
        ++depth;
    }

    if (value != nullptr && std::holds_alternative<std::string>(*value)) {
        return std::get<std::string>(*value);
    }
    return std::string(fallback);
}

Window* Widget::host_window() const {
    return impl_->host_window;
}

Widget* Widget::host_focused_widget() const {
    return impl_->host_window != nullptr ? impl_->host_window->focused_widget() : nullptr;
}

void Widget::snapshot(SnapshotContext& ctx) const {
    // Default: recursively snapshot visible children.
    for (const auto& child : impl_->children) {
        if (child && child->is_visible()) {
            child->snapshot_subtree(ctx);
        }
    }
}

std::vector<std::size_t> Widget::debug_tree_path() const {
    std::vector<std::size_t> path;
    for (auto* current = this; current != nullptr && current->impl_->parent != nullptr;
         current = current->impl_->parent) {
        const auto& siblings = current->impl_->parent->impl_->children;
        const auto it =
            std::find_if(siblings.begin(), siblings.end(), [current](const auto& child) {
                return child.get() == current;
            });
        if (it == siblings.end()) {
            break;
        }
        path.push_back(static_cast<std::size_t>(it - siblings.begin()));
    }
    std::reverse(path.begin(), path.end());
    return path;
}

std::string Widget::debug_snapshot_label() const {
    return impl_->debug_name.empty() ? "widget" : impl_->debug_name;
}

void Widget::snapshot_subtree(SnapshotContext& ctx) const {
    if (ctx.debug_annotations_enabled()) {
        ++impl_->debug_hotspot_counters.snapshot_count;
        const auto path = debug_tree_path();
        ctx.push_debug_source(debug_snapshot_label(), path);
        snapshot(ctx);
        ctx.pop_debug_source();
    } else {
        snapshot(ctx);
    }
    paint_tooltip(ctx);
    impl_->debug_pending_redraw = false;
}

void Widget::reset_debug_hotspot_counters_recursive() {
    impl_->debug_hotspot_counters = {};
    for (const auto& child : impl_->children) {
        if (child != nullptr) {
            child->reset_debug_hotspot_counters_recursive();
        }
    }
}

void Widget::clear_preserved_damage_regions() {
    impl_->preserved_damage_regions.clear();
}

void Widget::clear_queued_redraw_regions() {
    impl_->queued_redraw_regions.clear();
}

bool Widget::handle_mouse_event(const MouseEvent& /*event*/) {
    return false;
}

bool Widget::handle_key_event(const KeyEvent& /*event*/) {
    return false;
}

bool Widget::handle_text_input_event(const TextInputEvent& /*event*/) {
    return false;
}

std::optional<WidgetTextInputState> Widget::text_input_state() const {
    return std::nullopt;
}

bool Widget::handle_drag_drop_event(DragDropEvent& event) {
    switch (event.type) {
    case DragDropEventType::Enter:
        impl_->on_drag_enter.emit(event);
        break;
    case DragDropEventType::Motion:
        impl_->on_drag_motion.emit(event);
        break;
    case DragDropEventType::Leave:
        impl_->on_drag_leave.emit(event);
        break;
    case DragDropEventType::Drop:
        impl_->on_drop.emit(event);
        break;
    }
    return event.is_accepted();
}

bool Widget::hit_test(Point point) const {
    return allocation().contains(point);
}

std::vector<Rect> Widget::damage_regions() const {
    std::vector<Rect> regions;
    if (!impl_->queued_redraw_regions.empty()) {
        regions.reserve(impl_->queued_redraw_regions.size() + 1);
        for (const auto& region : impl_->queued_redraw_regions) {
            regions.push_back({
                allocation().x + region.x,
                allocation().y + region.y,
                region.width,
                region.height,
            });
        }
    } else {
        regions.push_back(allocation());
    }
    if (impl_->tooltip_shown) {
        regions.push_back(tooltip_bounds());
    }
    return regions;
}

CursorShape Widget::cursor_shape() const {
    return CursorShape::Default;
}

void Widget::on_focus_changed(bool /*focused*/) {}

Size Widget::measure_text(std::string_view text, const FontDescriptor& font) const {
    if (text.empty()) {
        return {};
    }

    note_text_measure_for_diagnostics();
    const auto effective_font = detail::scaled_font(font);

    if (impl_->host_window != nullptr && impl_->host_window->text_shaper() != nullptr) {
        return impl_->host_window->text_shaper()->measure(text, effective_font);
    }

    const auto length = static_cast<float>(text.size());
    return {length * effective_font.size * 0.55F, effective_font.size * 1.35F};
}

Size Widget::measure_text_wrapped(std::string_view text,
                                  const FontDescriptor& font,
                                  float max_width) const {
    if (text.empty()) {
        return {};
    }
    note_text_measure_for_diagnostics();
    const auto effective_font = detail::scaled_font(font);
    if (impl_->host_window != nullptr && impl_->host_window->text_shaper() != nullptr) {
        return impl_->host_window->text_shaper()->measure_wrapped(text, effective_font, max_width);
    }
    const auto length = static_cast<float>(text.size());
    return {std::min(max_width, length * effective_font.size * 0.55F),
            effective_font.size * 1.35F * 2.0F};
}

std::size_t
Widget::hit_test_text(std::string_view text, const FontDescriptor& font, float x) const {
    note_text_measure_for_diagnostics();
    const auto effective_font = detail::scaled_font(font);
    if (impl_->host_window != nullptr && impl_->host_window->text_shaper() != nullptr) {
        return impl_->host_window->text_shaper()->hit_test(text, effective_font, x);
    }
    std::size_t best = 0;
    float distance = std::numeric_limits<float>::infinity();
    for (const auto boundary : detail::grapheme_boundaries(text)) {
        const float caret = static_cast<float>(boundary) * effective_font.size * 0.55F;
        const float candidate = std::abs(caret - x);
        if (candidate < distance) {
            best = boundary;
            distance = candidate;
        }
    }
    return best;
}

void Widget::add_text_elided(SnapshotContext& ctx,
                             Point origin,
                             std::string_view text,
                             float max_width,
                             Color color,
                             const FontDescriptor& font) const {
    if (text.empty() || max_width <= 0.0F) {
        return;
    }
    // No glyph advances more than one em per byte, so short runs are drawn
    // without measuring at all.
    if (static_cast<float>(text.size()) * detail::scaled_font(font).size <= max_width) {
        ctx.add_text(origin, std::string(text), color, font);
        return;
    }
    add_text_elided(ctx, origin, text, measure_text(text, font), max_width, color, font);
}

void Widget::add_text_elided(SnapshotContext& ctx,
                             Point origin,
                             std::string_view text,
                             Size measured,
                             float max_width,
                             Color color,
                             const FontDescriptor& font) const {
    if (text.empty() || max_width <= 0.0F) {
        return;
    }
    if (measured.width <= max_width) {
        ctx.add_text(origin, std::string(text), color, font);
        return;
    }

    static constexpr std::string_view kEllipsis = "…";

    // Byte offsets where UTF-8 code points start, so truncation never splits
    // a multi-byte sequence.
    std::vector<std::size_t> starts;
    starts.reserve(text.size() + 1);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0U) != 0x80U) {
            starts.push_back(i);
        }
    }
    starts.push_back(text.size());

    const auto candidate_for = [&](std::size_t kept_chars) {
        auto prefix = text.substr(0, starts[kept_chars]);
        while (!prefix.empty() && prefix.back() == ' ') {
            prefix.remove_suffix(1);
        }
        std::string candidate(prefix);
        candidate += kEllipsis;
        return candidate;
    };

    // Binary search for the longest prefix whose "prefix…" still fits.
    std::size_t low = 0;
    std::size_t high = starts.size() - 1;
    while (low < high) {
        const std::size_t mid = (low + high + 1) / 2;
        if (measure_text(candidate_for(mid), font).width <= max_width) {
            low = mid;
        } else {
            high = mid - 1;
        }
    }

    const auto elided = candidate_for(low);
    if (low == 0 && measure_text(elided, font).width > max_width) {
        return;
    }
    ctx.add_text(origin, elided, color, font);
}

void Widget::note_text_measure_for_diagnostics() const {
    ++impl_->debug_hotspot_counters.text_measure_count;
}

void Widget::note_image_snapshot_for_diagnostics() const {
    ++impl_->debug_hotspot_counters.image_snapshot_count;
}

void Widget::note_model_view_sync_for_diagnostics(std::size_t materialized_rows,
                                                  std::size_t reused_rows,
                                                  std::size_t disposed_rows) const {
    ++impl_->debug_hotspot_counters.model_sync_count;
    impl_->debug_hotspot_counters.model_row_materialize_count += materialized_rows;
    impl_->debug_hotspot_counters.model_row_reuse_count += reused_rows;
    impl_->debug_hotspot_counters.model_row_dispose_count += disposed_rows;
}

void Widget::preserve_damage_regions_for_next_redraw() {
    impl_->preserved_damage_regions = damage_regions();
}

} // namespace nk
