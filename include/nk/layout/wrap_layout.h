#pragma once
#include <nk/layout/layout_manager.h>
#include <nk/ui_core/widget.h>

namespace nk {
/// Packs natural-width children into rows in tree order. Gaps are logical pixels.
class WrapLayout final : public LayoutManager {
public:
    explicit WrapLayout(float column_gap = 6, float row_gap = 6);
    SizeRequest measure(const Widget& widget, const Constraints& constraints) const override;
    bool has_height_for_width(const Widget&) const override;
    float height_for_width(const Widget& widget, float width) const override;
    void allocate(Widget& widget, const Rect& allocation) override;

private:
    SizeRequest arrange(const Widget&, Rect, bool place) const;
    float column_gap_;
    float row_gap_;
};

/// Container with a WrapLayout. The layout also works on custom containers.
class WrapBox final : public Widget {
public:
    static std::shared_ptr<WrapBox> create(float column_gap = 6, float row_gap = 6);
    void append(std::shared_ptr<Widget> child);
    void remove(Widget& child);

private:
    WrapBox(float column_gap, float row_gap);
};
} // namespace nk
