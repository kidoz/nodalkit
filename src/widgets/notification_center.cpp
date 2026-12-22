#include <algorithm>
#include <nk/model/settings.h>
#include <nk/widgets/button.h>
#include <nk/widgets/label.h>
#include <nk/widgets/notification_center.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/scroll_area.h>
#include <stdexcept>

namespace nk {
struct NotificationCenter::Impl {
    std::vector<Notification> items;
    std::size_t limit;
    std::shared_ptr<Label> status = Label::create();
    std::shared_ptr<Box> rows = Box::create(Orientation::Vertical, 5);
    Signal<> changed;
    ScopedConnection mark, clear;
    std::vector<ScopedConnection> actions;
};

std::shared_ptr<NotificationCenter> NotificationCenter::create(std::size_t limit) {
    if (!limit) {
        throw std::invalid_argument("History must hold at least one notification");
    }
    return std::shared_ptr<NotificationCenter>(new NotificationCenter(limit));
}

NotificationCenter::NotificationCenter(std::size_t limit)
    : Box(Orientation::Vertical, 8), impl_(std::make_unique<Impl>()) {
    auto& d = *impl_;
    d.limit = limit;
    auto header = Box::create(Orientation::Horizontal, 8);
    auto all = Button::create("Mark all read"), reset = Button::create("Clear");
    d.status->ensure_accessible().set_role(AccessibleRole::Status);
    d.status->set_text("No notifications");
    header->append(all);
    header->append(reset);
    append(d.status);
    append(header);
    d.mark = ScopedConnection(all->on_clicked().connect([this] { mark_all_read(); }));
    d.clear = ScopedConnection(reset->on_clicked().connect([this] { clear(); }));
    auto scroll = ScrollArea::create();
    scroll->set_h_scroll_policy(ScrollPolicy::Never);
    scroll->set_horizontal_size_policy(SizePolicy::Expanding);
    scroll->set_vertical_size_policy(SizePolicy::Expanding);
    scroll->set_vertical_stretch(1);
    scroll->set_content(d.rows);
    append(scroll);
}

NotificationCenter::~NotificationCenter() = default;

void NotificationCenter::rebuild() {
    auto& d = *impl_;
    d.status->set_text(d.items.empty() ? "No notifications"
                                       : std::to_string(unread_count()) + " unread");
    d.actions.clear();
    d.rows->clear();
    for (std::size_t i = 0; i < d.items.size(); ++i) {
        const auto& item = d.items[i];
        auto row = PreferencesRow::create((item.read ? "" : "New   ") + item.title, item.message);
        row->set_horizontal_size_policy(SizePolicy::Expanding);
        auto action = Button::create(item.read ? "Dismiss" : "Mark read");
        action->ensure_accessible().set_name(std::string(action->label()) + " " + item.title);
        d.actions.emplace_back(action->on_clicked().connect([this, i, read = item.read] {
            if (read) {
                dismiss(i);
            } else {
                mark_read(i);
            }
        }));
        row->set_suffix(action);
        d.rows->append(row);
    }
    d.changed.emit();
}

void NotificationCenter::post(std::string title, std::string message) {
    impl_->items.insert(impl_->items.begin(), Notification{std::move(title), std::move(message)});
    if (history().size() > impl_->limit) {
        impl_->items.pop_back();
    }
    rebuild();
}

std::span<const Notification> NotificationCenter::history() const {
    return impl_->items;
}

std::size_t NotificationCenter::unread_count() const {
    return std::ranges::count(history(), false, &Notification::read);
}

bool NotificationCenter::mark_read(std::size_t i) {
    if (i >= history().size() || history()[i].read) {
        return false;
    }
    impl_->items[i].read = true;
    rebuild();
    return true;
}

bool NotificationCenter::dismiss(std::size_t i) {
    if (i >= history().size()) {
        return false;
    }
    impl_->items.erase(impl_->items.begin() + i);
    rebuild();
    return true;
}

void NotificationCenter::mark_all_read() {
    if (!unread_count()) {
        return;
    }
    for (auto& n : impl_->items) {
        n.read = true;
    }
    rebuild();
}

void NotificationCenter::clear() {
    if (!history().empty()) {
        impl_->items.clear();
        rebuild();
    }
}

Signal<>& NotificationCenter::on_changed() {
    return impl_->changed;
}

void NotificationCenter::save_history(Settings& settings, std::string_view key) const {
    std::vector<std::string> data{"1"};
    for (auto& n : history()) {
        data.insert(data.end(), {n.title, n.message, n.read ? "1" : "0"});
    }
    settings.set_string_list(key, data);
}

bool NotificationCenter::restore_history(const Settings& settings, std::string_view key) {
    auto data = settings.get_string_list(key);
    if (data.empty() || data[0] != "1" || (data.size() - 1) % 3 != 0) {
        return false;
    }
    std::vector<Notification> next;
    for (std::size_t i = 1; i < data.size(); i += 3) {
        if (data[i + 2] != "0" && data[i + 2] != "1") {
            return false;
        }
        if (next.size() < impl_->limit) {
            next.push_back({data[i], data[i + 1], data[i + 2] == "1"});
        }
    }
    impl_->items = std::move(next);
    rebuild();
    return true;
}
} // namespace nk
