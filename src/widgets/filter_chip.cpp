#include <algorithm>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/filter_chip.h>

namespace nk {
std::shared_ptr<FilterChip> FilterChip::create(std::string label) {
    return std::shared_ptr<FilterChip>(new FilterChip(std::move(label)));
}

FilterChip::FilterChip(std::string label) : CheckBox(std::move(label)) {
    add_style_class("filter-chip");
}

SizeRequest FilterChip::measure(const Constraints&) const {
    auto measured = measure_text(label(), FontDescriptor{});
    const float h = std::max(theme_number("min-height", 28), measured.height + 10);
    return {h, h, measured.width + h + 14, h};
}

void FilterChip::snapshot(SnapshotContext& ctx) const {
    const auto a = allocation();
    const float r = a.height / 2;
    const bool active = check_state() != CheckState::Unchecked;
    const auto fg =
        active ? theme_color("check-color", Color{1, 1, 1, 1}) : theme_color("text-color");
    ctx.add_rounded_rect(a,
                         active ? theme_color("checked-background", Color{.2F, .45F, .85F, 1})
                                : theme_color("background", theme_color("popup-background")),
                         r);
    const bool focused = has_flag(state_flags(), StateFlags::Focused);
    ctx.add_border(
        a, theme_color(focused ? "focus-ring-color" : "border-color"), focused ? 2.0F : 1.0F, r);
    if (is_checked()) {
        ctx.add_line({a.x + r - 5, a.y + r}, {a.x + r - 2, a.y + r + 3}, fg, 2);
        ctx.add_line({a.x + r - 2, a.y + r + 3}, {a.x + r + 5, a.y + r - 4}, fg, 2);
    } else if (active) {
        ctx.add_line({a.x + r - 4, a.y + r}, {a.x + r + 4, a.y + r}, fg, 2);
    }
    const auto font = FontDescriptor{};
    const float y = a.y + (a.height - measure_text(label(), font).height) * .5F;
    add_text_elided(ctx, {a.x + r + 9, y}, label(), std::max(0.0F, a.width - r - 19), fg, font);
}
} // namespace nk
