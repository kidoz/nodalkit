#include <chrono>
#include <ctime>
#include <format>
#include <nk/widgets/box.h>
#include <nk/widgets/date_picker.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/label.h>
#include <tuple>

namespace nk {
namespace {
Date today() {
    const auto now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &now) != 0) {
        return {};
    }
#else
    if (!localtime_r(&now, &local)) {
        return {};
    }
#endif
    return {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday};
}

auto parts(Date date) {
    return std::tuple{date.year, date.month, date.day};
}

bool valid(Date d) {
    if (d.year < 1 || d.year > 9999 || d.month < 1 || d.month > 12 || d.day < 1 || d.day > 31) {
        return false;
    }
    return (std::chrono::year(d.year) / static_cast<unsigned>(d.month) /
            static_cast<unsigned>(d.day))
        .ok();
}
} // namespace

std::shared_ptr<DatePicker> DatePicker::create() {
    return std::shared_ptr<DatePicker>(new DatePicker());
}

DatePicker::DatePicker() : Button("Choose date") {
    clicked_ = ScopedConnection(on_clicked().connect([this] { open(); }));
}

std::optional<Date> DatePicker::date() const {
    return date_;
}

bool DatePicker::set_range(Date first, Date last) {
    if (!valid(first) || !valid(last) || parts(first) > parts(last) ||
        (date_ && (parts(*date_) < parts(first) || parts(*date_) > parts(last)))) {
        return false;
    }
    first_ = first;
    last_ = last;
    return true;
}

bool DatePicker::set_date(std::optional<Date> d) {
    if (d && (!valid(*d) || parts(*d) < parts(first_) || parts(*d) > parts(last_))) {
        return false;
    }
    if (d != date_) {
        date_ = d;
        refresh();
        changed_.emit(date_);
    }
    return true;
}

void DatePicker::set_formatter(std::function<std::string(Date)> formatter) {
    format_ = std::move(formatter);
    refresh();
}

void DatePicker::refresh() {
    set_label(!date_    ? "Choose date"
              : format_ ? format_(*date_)
                        : std::format("{:04}-{:02}-{:02}", date_->year, date_->month, date_->day));
}

Signal<std::optional<Date>>& DatePicker::on_date_changed() {
    return changed_;
}

void DatePicker::open() {
    if (!host_window()) {
        return;
    }
    auto dialog = Dialog::create("Choose date");
    auto calendar = Calendar::create();
    auto initial = date_.value_or(today());
    if (parts(initial) < parts(first_)) {
        initial = first_;
    }
    if (parts(initial) > parts(last_)) {
        initial = last_;
    }
    calendar->set_selected_date(initial);
    calendar->set_displayed_month(initial.year, initial.month);
    auto panel = Box::create(Orientation::Vertical, 4);
    auto hint = Label::create();
    hint->ensure_accessible().set_role(AccessibleRole::Status);
    panel->append(calendar);
    panel->append(hint);
    dialog->set_content(panel);
    dialog->add_button("Cancel", DialogResponse::Cancel);
    dialog->add_custom_button("Clear", 1);
    dialog->add_button("Apply", DialogResponse::Accept);
    dialog->set_default_response(DialogResponse::Accept);
    (void)calendar->on_date_selected().connect(
        [hint, first = first_, last = last_, weak = std::weak_ptr{dialog}](Date d) {
            const bool ok = valid(d) && parts(d) >= parts(first) && parts(d) <= parts(last);
            hint->set_text(ok ? "" : "Outside allowed dates");
            if (auto panel = weak.lock()) {
                panel->set_response_enabled(DialogResponse::Accept, ok);
            }
        });
    (void)dialog->on_response().connect(
        [weak = weak_from_this(), calendar](DialogResponse response) {
            if (auto self = std::static_pointer_cast<DatePicker>(weak.lock())) {
                if (response == DialogResponse::Accept) {
                    self->set_date(calendar->selected_date());
                }
                if (response == DialogResponse::Custom) {
                    self->set_date(std::nullopt);
                }
            }
        });
    dialog->present(*host_window());
}
} // namespace nk
