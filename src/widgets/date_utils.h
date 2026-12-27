#pragma once

#include <chrono>
#include <nk/widgets/calendar.h>

namespace nk::detail {

constexpr std::chrono::year_month_day calendar_date(Date date) {
    return std::chrono::year{date.year} / date.month / date.day;
}

constexpr bool valid_date(Date date) {
    // Check bounds before chrono narrows the components.
    return date.year >= 1 && date.year <= 9999 && date.month >= 1 && date.month <= 12 &&
           date.day >= 1 && date.day <= 31 && calendar_date(date).ok();
}

} // namespace nk::detail
