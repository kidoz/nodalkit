#include <algorithm>
#include <cmath>
#include <nk/platform/events.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/range_slider.h>
#include <sstream>
#include <stdexcept>

namespace nk {
class RangeSlider::Handle final : public Widget {
public:
    explicit Handle(bool upper) : upper_(upper) {
        set_focusable(true);
        auto& info = ensure_accessible();
        info.set_role(AccessibleRole::Slider);
        info.set_name(upper ? "Upper bound" : "Lower bound");
        info.set_numeric_setter([this](double v) { return parent() && owner().adjust(upper_, v); });
        info.add_action(AccessibleAction::Focus, [this] {
            grab_focus();
            return true;
        });
        info.add_action(AccessibleAction::Increment, [this] { return move(KeyCode::Right); });
        info.add_action(AccessibleAction::Decrement, [this] { return move(KeyCode::Left); });
    }

    bool hit_test(Point) const override { return false; }

    bool handle_key_event(const KeyEvent& e) override {
        return e.type == KeyEvent::Type::Press && move(e.key);
    }

    void sync(double value, double min, double max, double step, Rect bounds) {
        auto& info = ensure_accessible();
        info.set_numeric_range({min, max, step});
        std::ostringstream stream;
        stream << value;
        info.set_value(stream.str());
        allocate(bounds);
    }

private:
    RangeSlider& owner() const { return static_cast<RangeSlider&>(*parent()); }

    bool move(KeyCode code) {
        if (!parent()) {
            return false;
        }
        auto& slider = owner();
        double v = upper_ ? slider.upper_ : slider.lower_;
        switch (code) {
        case KeyCode::Home:
            v = slider.minimum_;
            break;
        case KeyCode::End:
            v = slider.maximum_;
            break;
        case KeyCode::Up:
        case KeyCode::Right:
            v += slider.step_;
            break;
        case KeyCode::Down:
        case KeyCode::Left:
            v -= slider.step_;
            break;
        default:
            return false;
        }
        slider.adjust(upper_, v);
        return true;
    }

    bool upper_;
};

std::shared_ptr<RangeSlider> RangeSlider::create(double min, double max) {
    if (!(min < max) || !std::isfinite(max - min)) {
        throw std::invalid_argument("Invalid slider bounds");
    }
    return std::shared_ptr<RangeSlider>(new RangeSlider(min, max));
}

RangeSlider::RangeSlider(double min, double max)
    : minimum_(min)
    , maximum_(max)
    , lower_(min)
    , upper_(max)
    , step_((max - min) / 100)
    , low_(std::make_shared<Handle>(false))
    , high_(std::make_shared<Handle>(true)) {
    add_style_class("slider");
    add_style_class("range-slider");
    append_child(low_);
    append_child(high_);
    sync_handles();
}

double RangeSlider::lower() const {
    return lower_;
}

double RangeSlider::upper() const {
    return upper_;
}

void RangeSlider::set_step(double step) {
    if (step > 0 && std::isfinite(step)) {
        step_ = step;
        sync_handles();
    }
}

Signal<double, double>& RangeSlider::on_values_changed() {
    return changed_;
}

bool RangeSlider::set_values(double low, double high) {
    if (low > high || !std::isfinite(low) || !std::isfinite(high)) {
        return false;
    }
    low = std::clamp(low, minimum_, maximum_);
    high = std::clamp(high, minimum_, maximum_);
    if (low != lower_ || high != upper_) {
        lower_ = low;
        upper_ = high;
        sync_handles();
        queue_redraw();
        changed_.emit(low, high);
    }
    return true;
}

bool RangeSlider::adjust(bool upper, double v) {
    if (!std::isfinite(v)) {
        return false;
    }
    return upper ? set_values(lower_, std::max(v, lower_))
                 : set_values(std::min(v, upper_), upper_);
}

float RangeSlider::diameter() const {
    return std::max(
        0.0F,
        std::min({theme_number("thumb-diameter", 16), allocation().height, allocation().width}));
}

float RangeSlider::position(double value) const {
    return allocation().x + diameter() / 2 +
           (allocation().width - diameter()) *
               static_cast<float>((value - minimum_) / (maximum_ - minimum_));
}

SizeRequest RangeSlider::measure(const Constraints&) const {
    return {64, 28, 200, 32};
}

void RangeSlider::allocate(const Rect& rect) {
    Widget::allocate(rect);
    sync_handles();
}

void RangeSlider::sync_handles() {
    auto bounds = [this](double v) {
        const auto d = diameter();
        return Rect{position(v) - d / 2, allocation().y + (allocation().height - d) / 2, d, d};
    };
    low_->sync(lower_, minimum_, upper_, step_, bounds(lower_));
    high_->sync(upper_, lower_, maximum_, step_, bounds(upper_));
}

bool RangeSlider::handle_mouse_event(const MouseEvent& e) {
    const float span = allocation().width - diameter();
    if (span <= 0) {
        return false;
    }
    if (e.type == MouseEvent::Type::Press && e.button == 1 && allocation().contains({e.x, e.y})) {
        dragging_ = true;
        drag_upper_ = e.x >= (position(lower_) + position(upper_)) / 2;
        (drag_upper_ ? high_ : low_)->grab_focus();
    } else if (!dragging_) {
        return false;
    } else if (e.type == MouseEvent::Type::Release) {
        dragging_ = false;
    } else if (e.type != MouseEvent::Type::Move) {
        return false;
    }
    const auto fraction = std::clamp((e.x - allocation().x - diameter() / 2) / span, 0.0F, 1.0F);
    return adjust(drag_upper_, minimum_ + fraction * (maximum_ - minimum_));
}

void RangeSlider::snapshot(SnapshotContext& ctx) const {
    const auto a = allocation();
    const float h = theme_number("track-thickness", 4);
    const float y = a.y + (a.height - h) / 2;
    ctx.add_rounded_rect({position(minimum_), y, a.width - diameter(), h},
                         theme_color("track-background", Color{.8F, .8F, .8F, 1}),
                         h / 2);
    ctx.add_rounded_rect({position(lower_), y, position(upper_) - position(lower_), h},
                         theme_color("fill-color", Color{.3F, .56F, .9F, 1}),
                         h / 2);
    auto draw = [&](const Handle& thumb) {
        const bool focused = has_flag(thumb.state_flags(), StateFlags::Focused);
        ctx.add_rounded_rect(
            thumb.allocation(), theme_color("thumb-color", Color{1, 1, 1, 1}), diameter() / 2);
        ctx.add_border(thumb.allocation(),
                       focused ? theme_color("focus-ring-color")
                               : theme_color("thumb-border-color", theme_color("border-color")),
                       focused ? 2.0F : 1.0F,
                       diameter() / 2);
    };
    if (has_flag(low_->state_flags(), StateFlags::Focused)) {
        draw(*high_);
        draw(*low_);
    } else {
        draw(*low_);
        draw(*high_);
    }
}
} // namespace nk
