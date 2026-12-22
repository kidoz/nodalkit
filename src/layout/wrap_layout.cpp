#include <algorithm>
#include <cmath>
#include <nk/layout/wrap_layout.h>

namespace nk {
namespace {
float gap(float value) {
    return std::isfinite(value) ? std::max(0.0F, value) : 0;
}
} // namespace

WrapLayout::WrapLayout(float columns, float rows)
    : column_gap_(gap(columns)), row_gap_(gap(rows)) {}

SizeRequest WrapLayout::arrange(const Widget& widget, Rect rect, bool place) const {
    float x = 0, y = 0, line = 0, widest = 0, minimum = 0;
    bool first = true;
    for (const auto& child : widget.children()) {
        if (!child->is_visible() && !child->retain_size_when_hidden()) {
            continue;
        }
        const auto m = child->margin();
        const float margins = m.left + m.right;
        const auto req = child->measure_for_diagnostics(Constraints::unbounded());
        minimum = std::max(minimum, req.minimum_width + margins);
        const float w = std::clamp(req.natural_width, 0.0F, std::max(0.0F, rect.width - margins));
        if (!first && x + column_gap_ + margins + w > rect.width) {
            x = 0;
            y += line + row_gap_;
            line = 0;
        } else if (!first) {
            x += column_gap_;
        }
        first = false;
        const float h =
            child->has_height_for_width() ? child->height_for_width(w) : req.natural_height;
        if (place) {
            child->allocate({rect.x + x + m.left, rect.y + y + m.top, w, h});
        }
        x += margins + w;
        widest = std::max(widest, x);
        line = std::max(line, h + m.top + m.bottom);
    }
    return {minimum, y + line, std::max(minimum, widest), y + line};
}

SizeRequest WrapLayout::measure(const Widget& widget, const Constraints& constraints) const {
    return arrange(widget, {0, 0, constraints.max_width, 0}, false);
}

bool WrapLayout::has_height_for_width(const Widget&) const {
    return true;
}

float WrapLayout::height_for_width(const Widget& widget, float width) const {
    return arrange(widget, {0, 0, width, 0}, false).natural_height;
}

void WrapLayout::allocate(Widget& widget, const Rect& rect) {
    arrange(widget, rect, true);
}

WrapBox::WrapBox(float columns, float rows) {
    set_layout_manager(std::make_unique<WrapLayout>(columns, rows));
}

std::shared_ptr<WrapBox> WrapBox::create(float columns, float rows) {
    return std::shared_ptr<WrapBox>(new WrapBox(columns, rows));
}

void WrapBox::append(std::shared_ptr<Widget> child) {
    append_child(std::move(child));
}

void WrapBox::remove(Widget& child) {
    remove_child(child);
}
} // namespace nk
