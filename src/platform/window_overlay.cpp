#include "window_impl.h"

namespace nk {

Widget* Window::Impl::top_modal() const {
    for (const auto& entry : std::views::reverse(overlays)) {
        if (entry.modal && entry.widget && entry.widget->is_visible()) {
            return entry.widget.get();
        }
    }
    return nullptr;
}

std::vector<Widget*> Window::accessibility_roots() const {
    if (!impl_ || impl_->window_destroying) {
        return {};
    }
    if (auto* modal = impl_->top_modal()) {
        return {modal};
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

void Window::show_overlay(std::shared_ptr<Widget> overlay, bool modal) {
    if (!overlay || impl_->window_destroying) {
        return;
    }
    const auto alive = impl_->alive;
    auto& entries = impl_->overlays;
    auto it = std::ranges::find(entries, overlay, &Impl::OverlayEntry::widget);
    if (it == entries.end()) {
        overlay->require_detached();
        entries.push_back({overlay, modal, {}});
        it = std::prev(entries.end());
    }
    it->modal = modal;
    if (!modal) {
        it->previous_focus.reset();
    } else {
        impl_->key_state.fill(false);
        if (!impl_->focused_widget) {
            it->previous_focus = impl_->pending_focus_restore;
        } else if (!detail::is_descendant_of(impl_->focused_widget, overlay.get())) {
            it->previous_focus = impl_->focused_widget->weak_from_this();
        }
    }

    // Publish the entry first. Host and focus callbacks may edit the overlay stack.
    overlay->set_host_window(this);
    if (!*alive || overlay->host_window() != this) {
        return;
    }
    impl_->mark_dirty(overlay.get());
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::OverlayChanged);
    sync_native_toolbar_state();
    if (modal && impl_->top_modal() == overlay.get() &&
        !detail::is_descendant_of(impl_->focused_widget, overlay.get())) {
        std::vector<Widget*> focusable;
        detail::collect_focusable_widgets(overlay.get(), focusable);
        focus_widget(focusable.empty() ? overlay.get() : focusable.front());
    }
}

void Window::dismiss_overlay(Widget& overlay) {
    auto& entries = impl_->overlays;
    const auto it = std::ranges::find_if(
        entries, [&](const auto& entry) { return entry.widget.get() == &overlay; });
    if (it == entries.end()) {
        return;
    }

    // No iterator into the active stack may survive a focus-out callback.
    const bool was_top = impl_->top_modal() == &overlay;
    auto outgoing = std::move(*it);
    entries.erase(it);
    for (auto& entry : entries) {
        if (auto previous = entry.previous_focus.lock();
            previous && detail::is_descendant_of(previous.get(), &overlay)) {
            entry.previous_focus = outgoing.previous_focus;
        }
    }
    const auto alive = impl_->alive;
    for (const auto& rect : overlay.debug_damage_regions()) {
        impl_->preserved_overlay_damage_regions.push_back(rect);
    }
    for (const auto& rect : overlay.debug_preserved_damage_regions()) {
        impl_->preserved_overlay_damage_regions.push_back(rect);
    }

    // A replacement dialog opened by a blur listener inherits the original
    // restore target, even while focus is temporarily null.
    if (was_top) {
        impl_->pending_focus_restore = outgoing.previous_focus;
    }
    overlay.set_host_window(nullptr);
    if (!*alive) {
        return;
    }
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::OverlayChanged);
    sync_native_toolbar_state();
    if (was_top && !impl_->focused_widget) {
        restore_focus_or_first(outgoing.previous_focus);
    }
}

} // namespace nk
