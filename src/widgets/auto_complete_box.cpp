#include "accessible_item.h"

#include <algorithm>
#include <cmath>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/auto_complete_box.h>

namespace nk {
struct AutoCompleteBox::Impl {
    Items local, results;
    Provider provider;
    EventLoop::TaskPoster post;
    std::size_t generation = 0, first = 0;
    std::optional<std::size_t> current, pressed, visible_first;
    bool waiting = false, accepting = false;
    Signal<std::string> accepted;
    std::vector<std::shared_ptr<detail::AccessibleItem>> options;
    std::optional<std::string> original_description;
    ScopedConnection changed;
};

std::shared_ptr<AutoCompleteBox> AutoCompleteBox::create(std::string placeholder) {
    return std::shared_ptr<AutoCompleteBox>(new AutoCompleteBox(std::move(placeholder)));
}

AutoCompleteBox::AutoCompleteBox(std::string placeholder)
    : TextField({}), data_(std::make_unique<Impl>()) {
    add_style_class("auto-complete-box");
    set_placeholder(std::move(placeholder));
    data_->changed = ScopedConnection(on_text_changed().connect([this](std::string_view) {
        if (!data_->accepting) {
            request();
        }
    }));
}

AutoCompleteBox::~AutoCompleteBox() = default;

void AutoCompleteBox::set_items(Items items) {
    data_->local = std::move(items);
    data_->provider = {};
    data_->post = {};
    request();
}

void AutoCompleteBox::set_provider(EventLoop& loop, Provider provider) {
    data_->local.clear();
    data_->post = loop.task_poster("autocomplete");
    data_->provider = std::move(provider);
    request();
}

std::span<const std::string> AutoCompleteBox::suggestions() const {
    return data_->results;
}

bool AutoCompleteBox::pending() const {
    return data_->waiting;
}

Signal<std::string>& AutoCompleteBox::on_suggestion_accepted() {
    return data_->accepted;
}

void AutoCompleteBox::dismiss() {
    ++data_->generation;
    if (data_->waiting || !data_->results.empty()) {
        show({});
    }
}

void AutoCompleteBox::request() {
    dismiss();
    if (text().empty() || !is_editable() || !is_sensitive() || is_secure_text_entry() ||
        !has_flag(state_flags(), StateFlags::Focused)) {
        return;
    }
    if (data_->provider) {
        const auto token = data_->generation;
        data_->waiting = true;
        const auto provider = data_->provider;
        provider(std::string(text()),
                 [weak = weak_from_this(), token, post = data_->post](Items items) {
                     post([weak, token, results = std::move(items)]() mutable {
                         auto self = std::static_pointer_cast<AutoCompleteBox>(weak.lock());
                         if (self && self->data_->generation == token && self->pending()) {
                             if (self->is_secure_text_entry() || !self->is_editable() ||
                                 !self->is_sensitive()) {
                                 self->dismiss();
                             } else {
                                 self->show(std::move(results));
                             }
                         }
                     });
                 });
        return;
    }
    Items found;
    auto fold = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : int(c); };
    for (const auto& item : data_->local) {
        if (std::search(
                item.begin(), item.end(), text().begin(), text().end(), [fold](char a, char b) {
                    return fold(a) == fold(b);
                }) != item.end()) {
            found.push_back(item);
        }
    }
    show(std::move(found));
}

void AutoCompleteBox::show(Items items) {
    preserve_damage_regions_for_next_redraw();
    data_->waiting = false;
    data_->pressed.reset();
    data_->current.reset();
    data_->first = 0;
    data_->results = std::move(items);
    data_->visible_first.reset();
    sync_options();
    queue_redraw();
}

bool AutoCompleteBox::accept(std::size_t index) {
    if (index >= data_->results.size() || !is_sensitive() || !is_editable() ||
        is_secure_text_entry()) {
        return false;
    }
    const auto alive = shared_from_this();
    auto value = data_->results[index];
    dismiss();
    data_->accepting = true;
    set_text(value);
    data_->accepting = false;
    data_->accepted.emit(value);
    return true;
}

void AutoCompleteBox::on_focus_changed(bool focused) {
    TextField::on_focus_changed(focused);
    if (!focused) {
        dismiss();
    }
}

std::size_t AutoCompleteBox::visible_count() const {
    std::size_t limit = 6;
    if (host_window()) {
        const auto a = allocation();
        const auto room = std::max(a.y, host_window()->size().height - a.bottom()) - 3;
        const auto rows = std::floor(room / std::max(26.0F, a.height));
        limit = static_cast<std::size_t>(std::clamp(rows, 1.0F, 6.0F));
    }
    return std::min(limit, data_->results.size());
}

Rect AutoCompleteBox::popup() const {
    const auto a = allocation();
    float h = static_cast<float>(visible_count()) * std::max(26.0F, a.height);
    float y = a.bottom() + 3;
    if (host_window() && y + h > host_window()->size().height && a.y >= h + 3) {
        y = a.y - h - 3;
    }
    return {a.x, y, a.width, h};
}

void AutoCompleteBox::allocate(const Rect& bounds) {
    TextField::allocate(bounds);
    sync_options();
}

void AutoCompleteBox::sync_options() {
    auto& field = ensure_accessible();
    if (data_->results.empty()) {
        if (data_->original_description) {
            field.set_description(std::move(*data_->original_description));
            data_->original_description.reset();
        }
    } else {
        if (!data_->original_description) {
            data_->original_description = field.description();
        }
        auto summary = std::to_string(data_->results.size()) + " suggestions";
        if (data_->current) {
            summary += ", " + data_->results[*data_->current];
        }
        field.set_description(std::move(summary));
    }
    const auto count = visible_count();
    data_->first = std::min(data_->first, data_->results.size() - count);
    if (data_->current && *data_->current >= data_->first + count) {
        data_->first = *data_->current + 1 - count;
    }
    // Bound widget creation and accessibility work to the visible slice.
    if (data_->visible_first != data_->first || data_->options.size() != count) {
        for (auto& item : data_->options) {
            remove_child(*item);
        }
        data_->options.clear();
        data_->visible_first = data_->first;
        for (auto i = data_->first; i < data_->first + count; ++i) {
            auto option = detail::AccessibleItem::create(
                data_->results[i],
                AccessibleRole::ListItem,
                [weak = weak_from_this(), i, token = data_->generation] {
                    auto self = std::static_pointer_cast<AutoCompleteBox>(weak.lock());
                    return self && token == self->data_->generation && i >= self->data_->first &&
                           i < self->data_->first + self->visible_count() && self->accept(i);
                });
            append_child(option);
            data_->options.push_back(std::move(option));
        }
    }
    const auto bounds = popup();
    const float h = std::max(26.0F, allocation().height);
    for (std::size_t i = 0; i < count; ++i) {
        auto& item = data_->options[i];
        item->set_state_flag(StateFlags::Selected, data_->current == data_->first + i);
        item->allocate({bounds.x, bounds.y + h * static_cast<float>(i), bounds.width, h});
    }
}

bool AutoCompleteBox::hit_test(Point p) const {
    return TextField::hit_test(p) || (!suggestions().empty() && popup().contains(p));
}

std::vector<Rect> AutoCompleteBox::damage_regions() const {
    if (suggestions().empty()) {
        return TextField::damage_regions();
    }
    return {allocation(), popup()};
}

bool AutoCompleteBox::handle_key_event(const KeyEvent& e) {
    if (e.type == KeyEvent::Type::Press && !has_preedit()) {
        if (e.key == KeyCode::Escape && (pending() || !suggestions().empty())) {
            dismiss();
            return true;
        }
        if (e.key == KeyCode::Return) {
            if (data_->current) {
                return accept(*data_->current);
            }
            dismiss();
        }
        if (e.key == KeyCode::Down && suggestions().empty() && !pending()) {
            request();
        }
        if ((e.key == KeyCode::Down || e.key == KeyCode::Up) && !suggestions().empty()) {
            auto last = suggestions().size() - 1;
            auto& current = data_->current;
            if (!current) {
                current = e.key == KeyCode::Down ? 0 : last;
            } else if (e.key == KeyCode::Down) {
                current = std::min(*current + 1, last);
            } else if (*current > 0) {
                --*current;
            }
            if (*current < data_->first) {
                data_->first = *current;
            }
            if (*current >= data_->first + visible_count()) {
                data_->first = *current + 1 - visible_count();
            }
            sync_options();
            queue_redraw();
            return true;
        }
    }
    return TextField::handle_key_event(e);
}

bool AutoCompleteBox::handle_mouse_event(const MouseEvent& e) {
    const auto bounds = popup();
    if (!suggestions().empty() && bounds.contains({e.x, e.y})) {
        const auto row =
            std::min(suggestions().size() - 1,
                     data_->first + static_cast<std::size_t>((e.y - bounds.y) /
                                                             std::max(26.0F, allocation().height)));
        if (e.type == MouseEvent::Type::Scroll && e.scroll_dy != 0) {
            if (e.scroll_dy > 0 && data_->first > 0) {
                --data_->first;
            }
            if (e.scroll_dy < 0 && data_->first + visible_count() < suggestions().size()) {
                ++data_->first;
            }
            data_->current.reset();
        } else if (e.type == MouseEvent::Type::Press && e.button == 1) {
            data_->pressed = row;
        } else if (e.type == MouseEvent::Type::Release && e.button == 1) {
            auto armed = data_->pressed;
            data_->pressed.reset();
            if (armed == row) {
                return accept(row);
            }
        } else if (e.type == MouseEvent::Type::Move) {
            data_->current = row;
        }
        sync_options();
        queue_redraw();
        return true;
    }
    if (e.type == MouseEvent::Type::Release) {
        data_->pressed.reset();
    }
    return TextField::handle_mouse_event(e);
}

void AutoCompleteBox::snapshot(SnapshotContext& ctx) const {
    TextField::snapshot(ctx);
    if (suggestions().empty()) {
        return;
    }
    const auto area = popup();
    ctx.push_overlay_container(area);
    ctx.add_rounded_rect(area, theme_color("popup-background"), 6);
    ctx.add_border(area, theme_color("popup-border-color"), 1, 6);
    const FontDescriptor font{};
    for (std::size_t slot = 0; slot < data_->options.size(); ++slot) {
        const auto i = data_->first + slot;
        auto row = data_->options[slot]->allocation();
        if (data_->current == i) {
            ctx.add_rounded_rect(row, theme_color("popup-selected-background"), 5);
        }
        const auto y = row.y + (row.height - measure_text(data_->results[i], font).height) * .5F;
        add_text_elided(ctx,
                        {row.x + 8, y},
                        data_->results[i],
                        std::max(0.0F, row.width - 16),
                        theme_color("text-color"),
                        font);
    }
    ctx.pop_container();
}
} // namespace nk
