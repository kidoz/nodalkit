#pragma once
#include <nk/widgets/box.h>

namespace nk {
class SpinButton;
class ComboBox;

/// Local wall-clock time with minute precision. Hours use 0..23 in both display modes.
class TimePicker final : public Box {
public:
    static std::shared_ptr<TimePicker> create(bool twelve_hour = false);
    int hour() const;
    int minute() const;
    /// Rejects invalid times without changing either part.
    bool set_time(int hour, int minute);
    Signal<int, int>& on_time_changed();

private:
    explicit TimePicker(bool twelve_hour);
    void edited();
    std::shared_ptr<SpinButton> hours_, minutes_;
    std::shared_ptr<ComboBox> period_;
    Signal<int, int> changed_;
    ScopedConnection hour_changed_, minute_changed_, period_changed_;
    int total_ = 0;
    bool updating_ = false;
};
} // namespace nk
