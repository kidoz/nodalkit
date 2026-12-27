#include "accessible_item.h"
#include "date_utils.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/render/snapshot_context.h>
#include <nk/text/font.h>
#include <nk/widgets/calendar.h>
#include <sstream>

namespace nk {

namespace {

FontDescriptor calendar_font() {
    return FontDescriptor{
        .family = {},
        .size = 12.0F,
        .weight = FontWeight::Regular,
    };
}

FontDescriptor calendar_header_font() {
    return FontDescriptor{
        .family = {},
        .size = 13.5F,
        .weight = FontWeight::Medium,
    };
}

FontDescriptor calendar_bold_font() {
    return FontDescriptor{
        .family = {},
        .size = 12.0F,
        .weight = FontWeight::Bold,
    };
}

int days_in_month(int year, int month) {
    const auto end = std::chrono::year{year} / month / std::chrono::last;
    return static_cast<int>(static_cast<unsigned>(end.day()));
}

int first_weekday(int year, int month) {
    const auto first = std::chrono::year{year} / month / 1;
    return static_cast<int>(std::chrono::weekday{std::chrono::sys_days{first}}.c_encoding());
}

const char* month_name(int month) {
    static constexpr const char* names[] = {
        "",
        "January",
        "February",
        "March",
        "April",
        "May",
        "June",
        "July",
        "August",
        "September",
        "October",
        "November",
        "December",
    };
    return names[month];
}

} // namespace

struct Calendar::Impl {
    Date selected_date;
    std::function<std::string(Date)> formatter;
    std::array<std::shared_ptr<detail::AccessibleItem>, 31> days;
    std::shared_ptr<detail::AccessibleItem> previous, next;

    std::string format(Date date) const {
        return formatter ? formatter(date)
                         : std::format("{:04}-{:02}-{:02}", date.year, date.month, date.day);
    }

    int display_year = 2026;
    int display_month = 1;
    Signal<Date> date_selected;
    int hovered_day = -1;
};

std::shared_ptr<Calendar> Calendar::create() {
    auto calendar = std::shared_ptr<Calendar>(new Calendar());
    calendar->initialize_cells();
    return calendar;
}

Calendar::Calendar() : impl_(std::make_unique<Impl>()) {
    impl_->selected_date = Date{2026, 1, 1};
    impl_->display_year = impl_->selected_date.year;
    impl_->display_month = impl_->selected_date.month;
    set_focusable(true);
    add_style_class("calendar");
    auto& accessible = ensure_accessible();
    accessible.set_role(AccessibleRole::Grid);
    accessible.set_name("Calendar");
}

Calendar::~Calendar() = default;

void Calendar::initialize_cells() {
    auto navigate = [weak = weak_from_this()](bool previous) {
        auto self = std::static_pointer_cast<Calendar>(weak.lock());
        if (!self || !self->is_sensitive()) {
            return false;
        }
        if (previous) {
            self->go_previous_month();
        } else {
            self->go_next_month();
        }
        return true;
    };
    impl_->previous = detail::AccessibleItem::create(
        "Previous month", AccessibleRole::Button, [navigate] { return navigate(true); });
    impl_->next = detail::AccessibleItem::create(
        "Next month", AccessibleRole::Button, [navigate] { return navigate(false); });
    append_child(impl_->previous);
    append_child(impl_->next);
    for (int day = 1; day <= 31; ++day) {
        auto item = detail::AccessibleItem::create(
            "", AccessibleRole::GridCell, [weak = weak_from_this(), day] {
                auto self = std::static_pointer_cast<Calendar>(weak.lock());
                if (!self || !self->is_sensitive()) {
                    return false;
                }
                Date date{self->displayed_year(), self->displayed_month(), day};
                if (!detail::valid_date(date)) {
                    return false;
                }
                self->select_day(date);
                return true;
            });
        impl_->days[day - 1] = item;
        append_child(item);
    }
    sync_cells();
}

void Calendar::set_date_formatter(std::function<std::string(Date)> formatter) {
    impl_->formatter = std::move(formatter);
    sync_cells();
}

void Calendar::sync_cells() {
    ensure_accessible().set_value(impl_->format(selected_date()));
    if (!impl_->previous) {
        return;
    }
    const auto count = days_in_month(displayed_year(), displayed_month());
    for (int day = 1; day <= 31; ++day) {
        auto& item = *impl_->days[day - 1];
        item.ensure_accessible().set_hidden(day > count);
        if (day <= count) {
            Date date{displayed_year(), displayed_month(), day};
            item.ensure_accessible().set_name(impl_->format(date));
            item.set_state_flag(StateFlags::Selected, date == selected_date());
        }
    }
}

void Calendar::allocate(const Rect& bounds) {
    Widget::allocate(bounds);
    if (!impl_->previous) {
        return;
    }
    const float cell = theme_number("cell-size", 32.0F);
    const float header = theme_number("header-height", 32.0F);
    const float top = bounds.y + header + theme_number("dow-height", 24.0F);
    impl_->previous->allocate({bounds.x, bounds.y, cell, header});
    impl_->next->allocate({bounds.right() - cell, bounds.y, cell, header});
    const int first = first_weekday(displayed_year(), displayed_month());
    for (int i = 0; i < 31; ++i) {
        int index = first + i;
        impl_->days[i]->allocate(
            {bounds.x + cell * (index % 7), top + cell * (index / 7), cell, cell});
    }
}

void Calendar::select_day(Date date) {
    set_displayed_month(date.year, date.month);
    set_selected_date(date);
    impl_->date_selected.emit(date);
}

Date Calendar::selected_date() const {
    return impl_->selected_date;
}

void Calendar::set_selected_date(Date date) {
    if (detail::valid_date(date) && impl_->selected_date != date) {
        auto mark = [this](Date value, bool selected) {
            if (impl_->previous && value.year == displayed_year() &&
                value.month == displayed_month()) {
                impl_->days[value.day - 1]->set_state_flag(StateFlags::Selected, selected);
            }
        };
        mark(impl_->selected_date, false);
        impl_->selected_date = date;
        mark(date, true);
        ensure_accessible().set_value(impl_->format(date));
        queue_redraw();
    }
}

int Calendar::displayed_month() const {
    return impl_->display_month;
}

int Calendar::displayed_year() const {
    return impl_->display_year;
}

void Calendar::set_displayed_month(int year, int month) {
    if (!detail::valid_date({.year = year, .month = month, .day = 1})) {
        return;
    }
    if (impl_->display_year != year || impl_->display_month != month) {
        impl_->display_year = year;
        impl_->display_month = month;
        sync_cells();
        queue_layout();
        queue_redraw();
    }
}

void Calendar::go_previous_month() {
    const auto previous =
        std::chrono::year{displayed_year()} / displayed_month() - std::chrono::months{1};
    set_displayed_month(static_cast<int>(previous.year()),
                        static_cast<int>(static_cast<unsigned>(previous.month())));
}

void Calendar::go_next_month() {
    const auto next =
        std::chrono::year{displayed_year()} / displayed_month() + std::chrono::months{1};
    set_displayed_month(static_cast<int>(next.year()),
                        static_cast<int>(static_cast<unsigned>(next.month())));
}

Signal<Date>& Calendar::on_date_selected() {
    return impl_->date_selected;
}

SizeRequest Calendar::measure(const Constraints& /*constraints*/) const {
    const float cell_size = theme_number("cell-size", 32.0F);
    const float header_height = theme_number("header-height", 32.0F);
    const float dow_height = theme_number("dow-height", 24.0F);
    const float w = cell_size * 7.0F;
    const float h = header_height + dow_height + cell_size * 6.0F;
    return {w, h, w, h};
}

bool Calendar::handle_mouse_event(const MouseEvent& event) {
    const auto a = allocation();
    const float cell_size = theme_number("cell-size", 32.0F);
    const float header_height = theme_number("header-height", 32.0F);
    const float dow_height = theme_number("dow-height", 24.0F);

    const float rel_x = event.x - a.x;
    const float rel_y = event.y - a.y;

    switch (event.type) {
    case MouseEvent::Type::Press: {
        if (event.button != 1) {
            return false;
        }

        // Check navigation arrows in header row.
        if (rel_y >= 0.0F && rel_y < header_height) {
            if (rel_x >= 0.0F && rel_x < cell_size) {
                go_previous_month();
                return true;
            }
            if (rel_x >= a.width - cell_size && rel_x < a.width) {
                go_next_month();
                return true;
            }
            return false;
        }

        // Check day grid.
        const float grid_y = rel_y - header_height - dow_height;
        if (grid_y < 0.0F) {
            return false;
        }

        const int col = static_cast<int>(rel_x / cell_size);
        const int row = static_cast<int>(grid_y / cell_size);
        if (col < 0 || col >= 7 || row < 0 || row >= 6) {
            return false;
        }

        const int first_dow = first_weekday(impl_->display_year, impl_->display_month);
        const int day_index = row * 7 + col - first_dow + 1;
        const int total_days = days_in_month(impl_->display_year, impl_->display_month);
        if (day_index >= 1 && day_index <= total_days) {
            select_day({displayed_year(), displayed_month(), day_index});
            return true;
        }
        return false;
    }

    case MouseEvent::Type::Move: {
        const float grid_y = rel_y - header_height - dow_height;
        int new_hovered = -1;
        if (grid_y >= 0.0F) {
            const int col = static_cast<int>(rel_x / cell_size);
            const int row = static_cast<int>(grid_y / cell_size);
            if (col >= 0 && col < 7 && row >= 0 && row < 6) {
                const int first_dow = first_weekday(impl_->display_year, impl_->display_month);
                const int day_index = row * 7 + col - first_dow + 1;
                const int total_days = days_in_month(impl_->display_year, impl_->display_month);
                if (day_index >= 1 && day_index <= total_days) {
                    new_hovered = day_index;
                }
            }
        }
        if (new_hovered != impl_->hovered_day) {
            impl_->hovered_day = new_hovered;
            queue_redraw();
        }
        return false;
    }

    case MouseEvent::Type::Leave:
        if (impl_->hovered_day != -1) {
            impl_->hovered_day = -1;
            queue_redraw();
        }
        return false;

    case MouseEvent::Type::Release:
    case MouseEvent::Type::Enter:
    case MouseEvent::Type::Scroll:
    case MouseEvent::Type::DragStart:
    case MouseEvent::Type::DragUpdate:
    case MouseEvent::Type::DragEnd:
        return false;
    }

    return false;
}

bool Calendar::handle_key_event(const KeyEvent& event) {
    if (event.type != KeyEvent::Type::Press) {
        return false;
    }

    int offset = 0;
    switch (event.key) {
    case KeyCode::Left:
        offset = -1;
        break;
    case KeyCode::Right:
        offset = 1;
        break;
    case KeyCode::Up:
        offset = -7;
        break;
    case KeyCode::Down:
        offset = 7;
        break;
    case KeyCode::PageUp:
    case KeyCode::PageDown: {
        if (event.key == KeyCode::PageUp) {
            go_previous_month();
        } else {
            go_next_month();
        }
        select_day(
            {displayed_year(),
             displayed_month(),
             std::min(selected_date().day, days_in_month(displayed_year(), displayed_month()))});
        return true;
    }
    case KeyCode::Return:
        impl_->date_selected.emit(impl_->selected_date);
        return true;
    default:
        return false;
    }

    const std::chrono::sys_days current{detail::calendar_date(impl_->selected_date)};
    const std::chrono::year_month_day next{current + std::chrono::days{offset}};
    const Date date{
        .year = static_cast<int>(next.year()),
        .month = static_cast<int>(static_cast<unsigned>(next.month())),
        .day = static_cast<int>(static_cast<unsigned>(next.day())),
    };
    if (detail::valid_date(date)) {
        select_day(date);
    }
    return true;
}

CursorShape Calendar::cursor_shape() const {
    return CursorShape::PointingHand;
}

void Calendar::snapshot(SnapshotContext& ctx) const {
    const auto a = allocation();
    const float cell_size = theme_number("cell-size", 32.0F);
    const float header_height = theme_number("header-height", 32.0F);
    const float dow_height = theme_number("dow-height", 24.0F);
    const float corner_radius = theme_number("corner-radius", 8.0F);

    // Background.
    ctx.add_rounded_rect(
        a, theme_color("background", Color{1.0F, 1.0F, 1.0F, 1.0F}), corner_radius);
    ctx.add_border(a, theme_color("border-color"), 1.0F, corner_radius);

    const auto header_font = calendar_header_font();
    const auto font = calendar_font();

    // Header: "< Month Year >"
    const std::string prev_arrow = "\xe2\x80\xb9"; // single left-pointing angle quotation mark
    const std::string next_arrow = "\xe2\x80\xba"; // single right-pointing angle quotation mark

    const auto prev_measured = measure_text(prev_arrow, header_font);
    const float prev_x = a.x + (cell_size - prev_measured.width) * 0.5F;
    const float prev_y = a.y + (header_height - prev_measured.height) * 0.5F;
    ctx.add_text({prev_x, prev_y},
                 std::string(prev_arrow),
                 theme_color("text-color", Color{0.2F, 0.2F, 0.2F, 1.0F}),
                 header_font);

    const auto next_measured = measure_text(next_arrow, header_font);
    const float next_x = a.x + a.width - cell_size + (cell_size - next_measured.width) * 0.5F;
    const float next_y = a.y + (header_height - next_measured.height) * 0.5F;
    ctx.add_text({next_x, next_y},
                 std::string(next_arrow),
                 theme_color("text-color", Color{0.2F, 0.2F, 0.2F, 1.0F}),
                 header_font);

    std::ostringstream title_ss;
    title_ss << month_name(impl_->display_month) << " " << impl_->display_year;
    const std::string title = title_ss.str();
    const auto title_measured = measure_text(title, header_font);
    const float title_x = a.x + (a.width - title_measured.width) * 0.5F;
    const float title_y = a.y + (header_height - title_measured.height) * 0.5F;
    ctx.add_text({title_x, title_y}, std::string(title), theme_color("text-color"), header_font);

    // Day-of-week header.
    static constexpr const char* dow_labels[] = {"S", "M", "T", "W", "T", "F", "S"};
    const Color dow_color = theme_color("secondary-text-color");
    for (int i = 0; i < 7; ++i) {
        const auto m = measure_text(dow_labels[i], font);
        const float cx = a.x + static_cast<float>(i) * cell_size + (cell_size - m.width) * 0.5F;
        const float cy = a.y + header_height + (dow_height - m.height) * 0.5F;
        ctx.add_text({cx, cy}, std::string(dow_labels[i]), dow_color, font);
    }

    // Day grid.
    const int first_dow = first_weekday(impl_->display_year, impl_->display_month);
    const int total_days = days_in_month(impl_->display_year, impl_->display_month);
    const float grid_top = a.y + header_height + dow_height;

    const Color accent_bg = theme_color("accent-bg", theme_color("accent-color"));
    const Color hover_bg = theme_color("hover-color", Color{0.9F, 0.92F, 0.95F, 1.0F});
    const Color day_text_color = theme_color("text-color");
    const Color selected_text_color = theme_color("accent-contrast", Color{1.0F, 1.0F, 1.0F, 1.0F});

    const bool selected_in_view = (impl_->selected_date.year == impl_->display_year &&
                                   impl_->selected_date.month == impl_->display_month);

    for (int day = 1; day <= total_days; ++day) {
        const int cell_index = first_dow + day - 1;
        const int col = cell_index % 7;
        const int row = cell_index / 7;

        const float cx = a.x + static_cast<float>(col) * cell_size;
        const float cy = grid_top + static_cast<float>(row) * cell_size;

        const bool is_selected = selected_in_view && impl_->selected_date.day == day;
        const bool is_hovered = impl_->hovered_day == day;

        // Highlight background.
        const float dot_radius = cell_size * 0.4F;
        const float dot_x = cx + (cell_size - dot_radius * 2.0F) * 0.5F;
        const float dot_y = cy + (cell_size - dot_radius * 2.0F) * 0.5F;
        const Rect dot_rect{dot_x, dot_y, dot_radius * 2.0F, dot_radius * 2.0F};

        if (is_selected) {
            ctx.add_rounded_rect(dot_rect, accent_bg, dot_radius);
        } else if (is_hovered) {
            ctx.add_rounded_rect(dot_rect, hover_bg, dot_radius);
        }

        // Day number.
        const std::string day_str = std::to_string(day);
        const auto day_font = is_selected ? calendar_bold_font() : font;
        const auto dm = measure_text(day_str, day_font);
        const float dx = cx + (cell_size - dm.width) * 0.5F;
        const float dy = cy + (cell_size - dm.height) * 0.5F;
        ctx.add_text({dx, dy},
                     std::string(day_str),
                     is_selected ? selected_text_color : day_text_color,
                     day_font);
    }

    // Focus ring.
    if (has_flag(state_flags(), StateFlags::Focused)) {
        ctx.add_border(a, theme_color("focus-ring-color"), 2.0F, corner_radius);
    }
}

} // namespace nk
