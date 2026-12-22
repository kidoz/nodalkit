#pragma once
#include <functional>
#include <nk/widgets/button.h>
#include <nk/widgets/calendar.h>
#include <optional>

namespace nk {
/// A compact date button with a modal month chooser. Dates use the Gregorian calendar.
class DatePicker final : public Button {
public:
    static std::shared_ptr<DatePicker> create();
    std::optional<Date> date() const;
    /// Invalid or out-of-range dates are rejected. Pass nullopt to clear.
    bool set_date(std::optional<Date> date);
    /// Inclusive bounds. Rejects a range that excludes the current choice.
    bool set_range(Date first, Date last);
    /// Supply localized display text. Defaults to YYYY-MM-DD.
    void set_formatter(std::function<std::string(Date)> formatter);
    Signal<std::optional<Date>>& on_date_changed();

private:
    DatePicker();
    void open();
    void refresh();
    std::optional<Date> date_;
    Date first_{1, 1, 1}, last_{9999, 12, 31};
    std::function<std::string(Date)> format_;
    Signal<std::optional<Date>> changed_;
    ScopedConnection clicked_;
};
} // namespace nk
