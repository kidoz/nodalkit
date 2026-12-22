#pragma once
/// @file dock_panel.h
/// @brief A document and a resizable, detachable tool pane.
#include <nk/foundation/signal.h>
#include <nk/ui_core/widget.h>

namespace nk {
enum class DockPlacement { Left, Right, Top, Bottom, Floating };

/// Nest panels to arrange multiple tools. Closing a floating tool restores its last edge.
class DockPanel final : public Widget {
public:
    [[nodiscard]] static std::shared_ptr<DockPanel>
    create(std::string title, std::shared_ptr<Widget> document, std::shared_ptr<Widget> tool);
    ~DockPanel() override;
    [[nodiscard]] DockPlacement placement() const;
    void set_placement(DockPlacement placement);
    [[nodiscard]] DockPlacement docked_edge() const;
    /// Fraction of the split occupied by the tool, clamped to 10-90 percent.
    [[nodiscard]] float tool_fraction() const;
    void set_tool_fraction(float fraction);
    /// Borrowed for the duration of a floating placement.
    [[nodiscard]] Window* floating_window() const;
    Signal<DockPlacement>& on_placement_changed();
    [[nodiscard]] SizeRequest measure(const Constraints&) const override;
    void allocate(const Rect&) override;

protected:
    void on_host_window_changed(Window*) override;

private:
    DockPanel();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace nk
