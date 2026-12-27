#include <nk/widgets/combo_box.h>
#include <nk/widgets/label.h>
#include <nk/widgets/spin_button.h>
#include <nk/widgets/time_picker.h>

namespace nk {
std::shared_ptr<TimePicker> TimePicker::create(bool twelve_hour) {
    return std::shared_ptr<TimePicker>(new TimePicker(twelve_hour));
}

TimePicker::TimePicker(bool twelve)
    : Box(Orientation::Horizontal, 4)
    , hours_(SpinButton::create())
    , minutes_(SpinButton::create()) {
    hours_->set_range(twelve ? 1 : 0, twelve ? 12 : 23);
    hours_->set_value(twelve ? 12 : 0);
    if (!twelve) {
        hours_->set_minimum_digits(2);
    }
    minutes_->set_range(0, 59);
    minutes_->set_minimum_digits(2);
    hours_->ensure_accessible().set_name("Hour");
    minutes_->ensure_accessible().set_name("Minute");
    append(hours_);
    append(Label::create(":"));
    append(minutes_);
    if (twelve) {
        period_ = ComboBox::create();
        period_->ensure_accessible().set_name("Day period");
        period_->set_items({"AM", "PM"});
        period_->set_selected_index(0);
        append(period_);
        period_changed_ =
            ScopedConnection(period_->on_selection_changed().connect([this](int) { edited(); }));
    }
    hour_changed_ =
        ScopedConnection(hours_->on_value_changed().connect([this](double) { edited(); }));
    minute_changed_ =
        ScopedConnection(minutes_->on_value_changed().connect([this](double) { edited(); }));
}

void TimePicker::edited() {
    if (updating_) {
        return;
    }
    int h = static_cast<int>(hours_->value());
    if (period_) {
        h = h % 12 + (period_->selected_index() == 1 ? 12 : 0);
    }
    const int next = h * 60 + static_cast<int>(minutes_->value());
    if (next != total_) {
        total_ = next;
        changed_.emit(hour(), minute());
    }
}

int TimePicker::hour() const {
    return total_ / 60;
}

int TimePicker::minute() const {
    return total_ % 60;
}

bool TimePicker::set_time(int h, int m) {
    if (h < 0 || h >= 24 || m < 0 || m >= 60) {
        return false;
    }
    updating_ = true;
    hours_->set_value(period_ ? (h + 11) % 12 + 1 : h);
    minutes_->set_value(m);
    if (period_) {
        period_->set_selected_index(h / 12);
    }
    updating_ = false;
    edited();
    return true;
}

Signal<int, int>& TimePicker::on_time_changed() {
    return changed_;
}
} // namespace nk
