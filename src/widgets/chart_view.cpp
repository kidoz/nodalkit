#include <algorithm>
#include <array>
#include <cmath>
#include <nk/platform/events.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/chart_view.h>
#include <numbers>
#include <sstream>

namespace nk {
namespace {
constexpr std::array<uint32_t, 7> palette{
    0xff3577db, 0xff119d86, 0xffec9c31, 0xff8767d9, 0xffdc5d75, 0xff36a4c7, 0xff67953f};

bool valid(ChartType type, std::span<const ChartPoint> points) {
    bool positive = false;
    for (auto& p : points) {
        if (!std::isfinite(p.value) || (type == ChartType::Pie && p.value < 0)) {
            return false;
        }
        positive |= p.value > 0;
    }
    return type != ChartType::Pie || points.empty() || positive;
}

std::string number(double v) {
    std::ostringstream s;
    s << v;
    return s.str();
}

std::size_t slice(double x, double y, std::span<const double> ends) {
    auto angle = std::atan2(x, -y) / (2 * std::numbers::pi);
    if (angle < 0) {
        angle += 1;
    }
    return std::min(
        ends.size() - 1,
        static_cast<std::size_t>(std::upper_bound(ends.begin(), ends.end(), angle) - ends.begin()));
}
} // namespace

std::shared_ptr<ChartView> ChartView::create(ChartType type) {
    return std::shared_ptr<ChartView>(new ChartView(type));
}

ChartView::ChartView(ChartType type) : type_(type) {
    add_style_class("chart-view");
    set_focusable(true);
    ensure_accessible().set_role(AccessibleRole::Image);
    ensure_accessible().set_name("Chart");
    update();
}

ChartType ChartView::type() const {
    return type_;
}

bool ChartView::set_type(ChartType type) {
    if (!valid(type, points_)) {
        return false;
    }
    type_ = type;
    update();
    return true;
}

bool ChartView::set_points(std::vector<ChartPoint> points) {
    if (!valid(type_, points)) {
        return false;
    }
    points_ = std::move(points);
    selected_.reset();
    if (!points_.empty()) {
        selected_ = 0;
    }
    update();
    return true;
}

std::span<const ChartPoint> ChartView::points() const {
    return points_;
}

std::optional<std::size_t> ChartView::selected_index() const {
    return selected_;
}

Signal<std::size_t>& ChartView::on_selection_changed() {
    return changed_;
}

bool ChartView::select(std::size_t i) {
    if (i >= points_.size()) {
        return false;
    }
    if (selected_ != i) {
        selected_ = i;
        update();
        changed_.emit(i);
    }
    return true;
}

void ChartView::update() {
    pie_.reset();
    fractions_.clear();
    if (type_ == ChartType::Pie && !points_.empty()) {
        const auto scale = std::ranges::max_element(points_, {}, &ChartPoint::value)->value;
        double sum = 0;
        for (auto& p : points_) {
            sum += p.value / scale;
            fractions_.push_back(sum);
        }
        for (auto& f : fractions_) {
            f /= sum;
        }
    }
    auto& a = ensure_accessible();
    a.set_description(std::to_string(points_.size()) +
                      " points. Use Left and Right to inspect values.");
    a.set_value(selected_ ? points_[*selected_].label + "   " + number(points_[*selected_].value)
                          : "No data");
    queue_redraw();
}

SizeRequest ChartView::measure(const Constraints&) const {
    return {140, 115, 420, 245};
}

Rect ChartView::plot() const {
    auto a = allocation();
    const float gutter = type_ == ChartType::Pie ? 0.F : std::min(68.F, a.width * 0.14F);
    const float top = std::max(40.F, measure_text("Ag", {.family = {}, .size = 14}).height + 24);
    const float bottom = std::max(34.F, measure_text("Ag", {}).height + 10);
    return {a.x + 16 + gutter,
            a.y + top,
            std::max(0.F, a.width - 32 - gutter),
            std::max(0.F, a.height - top - bottom)};
}

bool ChartView::handle_key_event(const KeyEvent& e) {
    if (!selected_ || e.type != KeyEvent::Type::Press) {
        return false;
    }
    switch (e.key) {
    case KeyCode::Home:
        return select(0);
    case KeyCode::End:
        return select(points_.size() - 1);
    case KeyCode::Left:
        return select(*selected_ ? *selected_ - 1 : 0);
    case KeyCode::Right:
        return select(std::min(*selected_ + 1, points_.size() - 1));
    default:
        return false;
    }
}

bool ChartView::handle_mouse_event(const MouseEvent& e) {
    const auto r = plot();
    if (e.type != MouseEvent::Type::Press || e.button != 1 || !selected_ || r.width <= 0 ||
        !r.contains({e.x, e.y})) {
        return false;
    }
    grab_focus();
    const float x = e.x - r.x, y = e.y - r.y;
    if (type_ == ChartType::Pie) {
        const auto dx = x - r.width / 2, dy = y - r.height / 2;
        if (std::hypot(dx, dy) > std::min(r.width, r.height) / 2) {
            return false;
        }
        return select(slice(dx, dy, fractions_));
    }
    return select(
        std::min(points_.size() - 1, static_cast<std::size_t>(x / r.width * points_.size())));
}

void ChartView::snapshot(SnapshotContext& ctx) const {
    const auto a = allocation(), r = plot();
    if (a.width < 1 || a.height < 1) {
        return;
    }
    const auto accent = theme_color("accent-color"), text = theme_color("text-color");
    ctx.push_rounded_clip(a, 8);
    const auto background = theme_color("surface-card", Color::from_rgb(248, 249, 250));
    ctx.add_color_rect(a, background);
    ctx.add_border(a,
                   has_flag(state_flags(), StateFlags::Focused) ? theme_color("focus-ring-color")
                                                                : theme_color("border-color"),
                   1,
                   8);
    add_text_elided(ctx,
                    {a.x + 14, a.y + 10},
                    accessible()->value(),
                    r.width,
                    text,
                    {.family = {}, .size = 14, .weight = FontWeight::Bold});
    if (!selected_ || r.width < 2 || r.height < 2) {
        ctx.pop_container();
        return;
    }
    const auto n = points_.size();
    if (type_ == ChartType::Pie) {
        constexpr int size = 384;
        if (!pie_) {
            auto pixels = std::make_shared<std::vector<uint32_t>>(size * size);
            for (int y = 0; y < size; ++y) {
                for (int x = 0; x < size; ++x) {
                    auto dx = x + .5 - size / 2, dy = y + .5 - size / 2;
                    if (dx * dx + dy * dy > size * size / 4) {
                        continue;
                    }
                    auto i = slice(dx, dy, fractions_);
                    auto color = palette[i % palette.size()];
                    (*pixels)[y * size + x] =
                        i == selected_ ? color : (color & 0xffffffU) | 0xb0000000U;
                }
            }
            pie_ = pixels;
        }
        const float side = std::min(r.width, r.height);
        ctx.add_image({r.x + (r.width - side) / 2, r.y + (r.height - side) / 2, side, side},
                      pie_,
                      size,
                      size,
                      ScaleMode::Bilinear);
        auto start = *selected_ ? fractions_[*selected_ - 1] : 0.;
        auto percent =
            std::to_string(std::lround((fractions_[*selected_] - start) * 100)) + "% of total";
        ctx.add_text({r.x, r.bottom() + 7}, percent, text);
    } else {
        double magnitude = 0;
        for (auto& p : points_) {
            magnitude = std::max(magnitude, std::abs(p.value));
        }
        if (magnitude == 0) {
            magnitude = 1;
        }
        double low = 0, high = 0;
        for (auto& p : points_) {
            low = std::min(low, p.value / magnitude);
            high = std::max(high, p.value / magnitude);
        }
        if (high == low) {
            high = 1;
        }
        auto y = [&](double v) {
            return r.bottom() - r.height * static_cast<float>((v / magnitude - low) / (high - low));
        };
        // Use the same normalized range as the series, including zero and negative values.
        const float line_height = measure_text("0", {}).height;
        const int steps = std::clamp(static_cast<int>(r.height / (line_height + 12)), 1, 4);
        const float label_width = r.x - a.x - 12;
        const auto guide = theme_color("border-color");
        for (int i = 0; i <= steps && r.height >= line_height; ++i) {
            const double fraction = static_cast<double>(i) / steps;
            const auto tick = number(std::lerp(low, high, fraction) * magnitude);
            const float top = r.bottom() - static_cast<float>(fraction) * r.height;
            const float width = measure_text(tick, {}).width;
            if (width <= label_width) {
                ctx.add_text({r.x - width - 7, top - line_height / 2}, tick, text);
                ctx.add_line({r.x, top}, {r.right(), top}, guide);
            }
        }
        const auto zero = y(0);
        const auto step = r.width / static_cast<float>(n);
        auto point = [&](std::size_t i) {
            return Point{r.x + step * (static_cast<float>(i) + .5F), y(points_[i].value)};
        };
        auto muted = accent;
        muted.a = .52F;
        if (type_ == ChartType::Area && n > 1) {
            // Paint below all lines and markers. Overlap opaque strips slightly
            // to avoid antialiased seams at fractional device scales.
            const Color fill{std::lerp(background.r, accent.r, .24F),
                             std::lerp(background.g, accent.g, .24F),
                             std::lerp(background.b, accent.b, .24F),
                             1.F};
            const auto left = std::round(point(0).x);
            const auto right = std::round(point(n - 1).x);
            const int strips = static_cast<int>(std::clamp(right - left, 1.F, 4096.F));
            for (int i = 0; i < strips; ++i) {
                const auto t = (i + .5) / strips * (n - 1);
                const auto j = std::min(n - 2, static_cast<std::size_t>(t));
                const auto edge = std::lerp(point(j).y, point(j + 1).y, static_cast<float>(t - j));
                const auto width = (right - left) / strips;
                ctx.add_color_rect(
                    {left + i * width, std::min(edge, zero), width + 1.F, std::abs(edge - zero)},
                    fill);
            }
        }
        ctx.add_line({r.x, zero}, {r.right(), zero}, theme_color("border-color"));
        for (std::size_t i = 0; i < n; ++i) {
            const auto p = point(i);
            if (type_ == ChartType::Bar) {
                ctx.add_rounded_rect({p.x - step * .34F,
                                      std::min(p.y, zero),
                                      step * .68F,
                                      std::max(1.F, std::abs(p.y - zero))},
                                     i == selected_ ? accent : muted,
                                     3);
            } else {
                if (i) {
                    auto prev = point(i - 1);
                    ctx.add_line(prev, p, accent, 2);
                }
                float dot = i == selected_ ? 6.F : 3.F;
                ctx.add_rounded_rect({p.x - dot, p.y - dot, 2 * dot, 2 * dot}, accent, dot);
            }
            if (n <= r.width / 56 || i == selected_) {
                const auto& label = points_[i].label;
                const auto width =
                    std::min({std::max(step, 52.F), r.width, measure_text(label, {}).width + 1.F});
                const auto x = std::clamp(p.x - width / 2, r.x, std::max(r.x, r.right() - width));
                add_text_elided(ctx, {x, r.bottom() + 8}, label, width, text, {});
            }
        }
    }
    ctx.pop_container();
}
} // namespace nk
