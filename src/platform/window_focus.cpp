#include "window_impl.h"

#include <nk/widgets/scroll_area.h>

namespace nk {

void detail::collect_focusable_widgets(Widget* widget, std::vector<Widget*>& out) {
    if (widget == nullptr || !widget->is_visible() || !widget->is_sensitive()) {
        return;
    }

    if (widget->is_focusable()) {
        out.push_back(widget);
    }

    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            detail::collect_focusable_widgets(child.get(), out);
        }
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
    if (const auto* modal = impl_->top_modal()) {
        return root == modal;
    }
    return root == impl_->child.get() ||
           std::ranges::any_of(impl_->overlays,
                               [root](const auto& entry) { return entry.widget.get() == root; });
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
        clear_subtree_input(widget);
    }
}

void Window::handle_widget_detached(Widget& widget) {
    if (auto pending = impl_->pending_focus_restore.lock();
        pending && detail::is_descendant_of(pending.get(), &widget)) {
        impl_->pending_focus_restore.reset();
    }
    clear_subtree_input(widget);
}

void Window::clear_subtree_input(Widget& widget) {
    if (impl_->drag_hovered_widget != nullptr &&
        detail::is_descendant_of(impl_->drag_hovered_widget, &widget)) {
        impl_->drag_hovered_widget = nullptr;
    }
    if (impl_->hovered_widget != nullptr &&
        detail::is_descendant_of(impl_->hovered_widget, &widget)) {
        impl_->hovered_widget->set_state_flag(StateFlags::Hovered, false);
        impl_->hovered_widget = nullptr;
        impl_->current_cursor_shape = CursorShape::Default;
        if (impl_->surface != nullptr) {
            impl_->surface->set_cursor_shape(CursorShape::Default);
        }
    }
    if (impl_->pressed_widget != nullptr &&
        detail::is_descendant_of(impl_->pressed_widget, &widget)) {
        impl_->pressed_widget->set_state_flag(StateFlags::Pressed, false);
        impl_->pressed_widget = nullptr;
    }
    if (impl_->debug_selected_widget != nullptr &&
        detail::is_descendant_of(impl_->debug_selected_widget, &widget)) {
        impl_->debug_selected_widget = nullptr;
        impl_->debug_selected_render_path.clear();
    }
    if (impl_->focused_widget != nullptr &&
        detail::is_descendant_of(impl_->focused_widget, &widget)) {
        focus_widget(nullptr);
    }
}

Widget* Window::focused_widget() const {
    return impl_->focused_widget;
}

void Window::restore_focus_or_first(const std::weak_ptr<Widget>& previous) {
    const auto alive = impl_->alive;
    if (const auto widget = previous.lock()) {
        focus_widget(widget.get());
    }
    if (!*alive || impl_->focused_widget != nullptr) {
        return;
    }
    auto* scope = impl_->focus_scope();
    std::vector<Widget*> focusable;
    detail::collect_focusable_widgets(scope, focusable);
    if (!focusable.empty()) {
        focus_widget(focusable.front());
    }
}

Widget* Window::Impl::focus_scope() const {
    if (auto* modal = top_modal()) {
        return modal;
    }
    return child.get();
}

Widget* Window::Impl::key_target() const {
    auto* modal = top_modal();
    if (modal && !detail::is_descendant_of(focused_widget, modal)) {
        return modal;
    }
    return focused_widget;
}

void Window::advance_focus(bool reverse) {
    auto* scope = impl_->focus_scope();
    std::vector<Widget*> focusable_widgets;
    detail::collect_focusable_widgets(scope, focusable_widgets);
    if (focusable_widgets.empty()) {
        focus_widget(nullptr);
        return;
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
}

} // namespace nk
