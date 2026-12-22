#pragma once
#include <nk/foundation/signal.h>
#include <nk/ui_core/widget.h>

namespace nk {
/// A horizontal interval with two independently focusable handles.
/// Tab traverses the endpoints. Arrows step and Home/End reach the allowed limits.
class RangeSlider final : public Widget {
public:
    static std::shared_ptr<RangeSlider> create(double minimum = 0, double maximum = 100);
    double lower() const;
    double upper() const;
    /// Clamp both endpoints to the track. Reject reversed or non-finite inputs.
    bool set_values(double lower, double upper);
    /// Positive keyboard step, in value units. Defaults to 1% of the range.
    void set_step(double step);
    Signal<double, double>& on_values_changed();
    SizeRequest measure(const Constraints&) const override;
    void allocate(const Rect&) override;
    bool handle_mouse_event(const MouseEvent& event) override;

protected:
    void snapshot(SnapshotContext& ctx) const override;

private:
    class Handle;
    RangeSlider(double min, double max);
    void sync_handles();
    bool adjust(bool upper, double value);
    float diameter() const;
    float position(double value) const;
    double minimum_, maximum_, lower_, upper_, step_;
    std::shared_ptr<Handle> low_, high_;
    Signal<double, double> changed_;
    bool dragging_ = false;
    bool drag_upper_ = false;
};
} // namespace nk
