#include <algorithm>
#include <cmath>
#include <nk/platform/window.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/dock_panel.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/split_view.h>
#include <nk/widgets/toolbar_view.h>
#include <stdexcept>

namespace nk {
namespace {
bool leading(DockPlacement p) {
    return p == DockPlacement::Left || p == DockPlacement::Top;
}
} // namespace

struct DockPanel::Impl {
    std::shared_ptr<Widget> document;
    std::shared_ptr<ToolbarView> pane = ToolbarView::create();
    std::shared_ptr<ComboBox> selector = ComboBox::create();
    std::shared_ptr<SplitView> split;
    std::unique_ptr<Window> window;
    std::string title;
    DockPlacement edge = DockPlacement::Right;
    float fraction = 0.4F;
    bool moving = false;
    Signal<DockPlacement> changed;
    ScopedConnection select, close;
};

std::shared_ptr<DockPanel> DockPanel::create(std::string title,
                                             std::shared_ptr<Widget> document,
                                             std::shared_ptr<Widget> tool) {
    if (!document || !tool || document == tool) {
        throw std::invalid_argument("DockPanel requires two distinct widgets");
    }
    auto panel = std::shared_ptr<DockPanel>(new DockPanel);
    auto& d = *panel->impl_;
    d.document = std::move(document);
    d.title = std::move(title);
    d.pane->ensure_accessible().set_role(AccessibleRole::Group);
    d.pane->ensure_accessible().set_name(d.title);
    auto header = PreferencesRow::create(d.title);
    header->set_horizontal_size_policy(SizePolicy::Expanding);
    d.selector->set_items({"Left", "Right", "Top", "Bottom", "Floating"});
    header->set_suffix(d.selector);
    d.pane->add_top_bar(header);
    auto area = ScrollArea::create();
    area->set_h_scroll_policy(ScrollPolicy::Never);
    area->set_horizontal_size_policy(SizePolicy::Expanding);
    area->set_vertical_size_policy(SizePolicy::Expanding);
    area->set_vertical_stretch(1);
    area->set_content(std::move(tool));
    d.pane->set_content(area);
    d.select = ScopedConnection(
        d.selector->on_selection_changed().connect([weak = std::weak_ptr(panel)](int i) {
            if (auto self = weak.lock(); self && i >= 0) {
                self->set_placement(static_cast<DockPlacement>(i));
            }
        }));
    panel->set_placement(d.edge);
    return panel;
}

DockPanel::DockPanel() : impl_(std::make_unique<Impl>()) {
    add_style_class("dock-panel");
    ensure_accessible().set_role(AccessibleRole::Group);
}

DockPanel::~DockPanel() = default;

DockPlacement DockPanel::placement() const {
    return impl_->split ? impl_->edge : DockPlacement::Floating;
}

DockPlacement DockPanel::docked_edge() const {
    return impl_->edge;
}

Window* DockPanel::floating_window() const {
    return impl_->split ? nullptr : impl_->window.get();
}

float DockPanel::tool_fraction() const {
    if (!impl_->split) {
        return impl_->fraction;
    }
    auto ratio = impl_->split->position();
    return leading(impl_->edge) ? ratio : 1 - ratio;
}

void DockPanel::set_tool_fraction(float f) {
    if (!std::isfinite(f)) {
        return;
    }
    impl_->fraction = std::clamp(f, 0.1F, 0.9F);
    if (impl_->split) {
        impl_->split->set_position(leading(impl_->edge) ? impl_->fraction : 1 - impl_->fraction);
    }
}

void DockPanel::set_placement(DockPlacement p) {
    auto& d = *impl_;
    if (d.moving || placement() == p || p < DockPlacement::Left || p > DockPlacement::Floating) {
        return;
    }
    const auto alive = shared_from_this();
    const bool restore_focus = has_flag(d.selector->state_flags(), StateFlags::Focused);
    d.moving = true;
    if (d.split) {
        d.fraction = tool_fraction();
        d.split->set_start_child(nullptr);
        d.split->set_end_child(nullptr);
        remove_child(*d.split);
        d.split.reset();
    } else if (d.window) {
        d.window->hide();
        d.window->set_child(nullptr);
        remove_child(*d.document);
    }
    d.selector->set_selected_index(static_cast<int>(p));
    d.selector->ensure_accessible().set_name(d.title + " position");
    if (p == DockPlacement::Floating) {
        if (!d.window) {
            d.window = std::make_unique<Window>(
                WindowConfig{.title = d.title, .width = 380, .height = 480});
            d.close =
                ScopedConnection(d.window->on_close_requested().connect([weak = weak_from_this()] {
                    if (auto self = std::static_pointer_cast<DockPanel>(weak.lock());
                        self && self->floating_window()) {
                        self->set_placement(self->impl_->edge);
                    }
                }));
        }
        append_child(d.document);
        d.window->set_child(d.pane);
        on_host_window_changed(host_window());
    } else {
        d.edge = p;
        const bool horizontal = p == DockPlacement::Left || p == DockPlacement::Right;
        d.split = SplitView::create(horizontal ? Orientation::Horizontal : Orientation::Vertical);
        d.split->set_start_child(leading(p) ? d.pane : d.document);
        d.split->set_end_child(leading(p) ? d.document : d.pane);
        set_tool_fraction(d.fraction);
        append_child(d.split);
    }
    if (restore_focus) {
        d.selector->grab_focus();
    }
    d.moving = false;
    queue_layout();
    queue_redraw();
    d.changed.emit(p);
}

void DockPanel::on_host_window_changed(Window* host) {
    if (auto* tool = floating_window()) {
        if (host && host->is_visible()) {
            tool->present();
        } else {
            tool->hide();
        }
    }
}

SizeRequest DockPanel::measure(const Constraints& c) const {
    return children().empty() ? SizeRequest{} : children().front()->measure_for_diagnostics(c);
}

void DockPanel::allocate(const Rect& bounds) {
    Widget::allocate(bounds);
    if (!children().empty()) {
        children().front()->allocate(content_rect());
    }
}

Signal<DockPlacement>& DockPanel::on_placement_changed() {
    return impl_->changed;
}
} // namespace nk
