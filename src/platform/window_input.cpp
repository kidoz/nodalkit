#include "window_impl.h"

#include <limits>
#include <nk/controllers/event_controller.h>
#include <nk/platform/application.h>

namespace nk {

namespace {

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

std::vector<std::shared_ptr<Widget>> widget_path_to_root(Widget* widget) {
    std::vector<std::shared_ptr<Widget>> path;
    for (auto* current = widget; current != nullptr; current = current->parent()) {
        path.push_back(current->shared_from_this());
    }
    return path;
}

DragOperation
dispatch_drag_drop_bubble(Widget* target, DragDropEvent& event, std::shared_ptr<bool> alive) {
    for (const auto& current : widget_path_to_root(target)) {
        if (!*alive) {
            return DragOperation::None;
        }
        if (current->handle_drag_drop_event(event)) {
            return event.accepted_operation;
        }
    }
    return DragOperation::None;
}

} // namespace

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

    const auto* modal = impl_->top_modal();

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

CursorShape Window::current_cursor_shape() const {
    return impl_->current_cursor_shape;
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
    const auto alive = impl_->alive;
    cancel_drag();
    if (!*alive || impl_->active_drag_payload) {
        return;
    }
    // Prefer a native system drag (OLE DoDragDrop on Windows) so text and file
    // payloads can leave the process; the synthetic in-process drag stays the
    // fallback for payloads the OS cannot carry.
    if (impl_->surface != nullptr && impl_->surface->start_native_drag(payload, operation)) {
        return;
    }
    if (*alive) {
        impl_->active_drag_payload = std::make_shared<DragPayload>(std::move(payload));
        impl_->active_drag_operation = operation;
    }
}

void Window::cancel_drag() {
    // Clear the old drag before callbacks can start a new one.
    auto* hovered = std::exchange(impl_->drag_hovered_widget, nullptr);
    auto payload = std::move(impl_->active_drag_payload);
    auto operation = std::exchange(impl_->active_drag_operation, DragOperation::None);
    if (hovered && payload) {
        DragDropEvent leave_event{
            .type = DragDropEventType::Leave,
            .payload = std::move(payload),
            .requested_operation = operation,
        };
        (void)dispatch_drag_drop_bubble(hovered, leave_event, impl_->alive);
    }
}

bool Window::is_drag_active() const {
    return impl_->active_drag_payload != nullptr;
}

DragOperation Window::dispatch_drag_drop_event(DragDropEvent event) {
    if (event.payload == nullptr) {
        return DragOperation::None;
    }

    const auto alive = impl_->alive;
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
                auto* previous = std::exchange(impl_->drag_hovered_widget, nullptr);
                (void)dispatch_drag_drop_bubble(previous, leave_event, alive);
                if (!*alive || target != drag_target_at(event.position)) {
                    return DragOperation::None;
                }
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
                enter_accepted =
                    dispatch_drag_drop_bubble(impl_->drag_hovered_widget, enter_event, alive);
                if (!*alive) {
                    return DragOperation::None;
                }
            }
        }
    }

    DragOperation accepted = DragOperation::None;
    if (event.type != DragDropEventType::Leave && target != drag_target_at(event.position)) {
        impl_->drag_hovered_widget = nullptr;
        return DragOperation::None;
    }
    if (target != nullptr && event.type != DragDropEventType::Enter) {
        accepted = dispatch_drag_drop_bubble(target, event, alive);
        if (!*alive) {
            return accepted;
        }
    } else if (target != nullptr) {
        accepted = enter_accepted;
    }

    if (event.type == DragDropEventType::Leave || event.type == DragDropEventType::Drop) {
        impl_->drag_hovered_widget = nullptr;
    }

    return accepted;
}

// --- Event dispatch ---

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
                detail::is_descendant_of(impl_->focused_widget, it->widget.get()) &&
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
        const auto path = widget_path_to_root(target);
        for (const auto& current : path) {
            if (!*alive || !accepts_input(current.get())) {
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
        const auto payload = drag_event.payload;
        (void)dispatch_drag_drop_event(std::move(drag_event));
        if (*alive && event.type == MouseEvent::Type::DragEnd &&
            impl_->active_drag_payload == payload) {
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

void Window::dispatch_key_event(const KeyEvent& event) {
    if (event.type == KeyEvent::Type::Press) {
        impl_->last_input_keyboard = true;
    }
    // A visible modal sheet owns input: game-style polled keys (key_state)
    // must not latch while it is up, or the surface behind keeps reacting.
    if (impl_->top_modal()) {
        impl_->key_state.fill(false);
    } else {
        const auto key_index = static_cast<std::size_t>(event.key);
        if (key_index < impl_->key_state.size()) {
            impl_->key_state[key_index] = event.type == KeyEvent::Type::Press;
        }
    }

    if (auto* focused = impl_->focused_widget; focused && accepts_input(focused)) {
        const auto keep_alive = focused->shared_from_this();
        if (focused->capture_key_event(event)) {
            return;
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
        const auto path = widget_path_to_root(target);
        for (const auto& current : path) {
            if (!*alive || !accepts_input(current.get())) {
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

    if (event.type == KeyEvent::Type::Press && event.key == KeyCode::Tab &&
        (event.modifiers == Modifiers::None || event.modifiers == Modifiers::Shift)) {
        advance_focus((event.modifiers & Modifiers::Shift) == Modifiers::Shift);
        return;
    }

    if (auto* target = impl_->key_target()) {
        (void)dispatch_key_bubble(target);
    }
}

void Window::dispatch_text_input_event(const TextInputEvent& event) {
    auto dispatch_text_input_bubble = [this, &event, alive = impl_->alive](Widget* target) {
        const auto path = widget_path_to_root(target);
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

    if (auto* target = impl_->key_target()) {
        (void)dispatch_text_input_bubble(target);
    }
}

} // namespace nk
