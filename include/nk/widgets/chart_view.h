#pragma once
/// @file chart_view.h
/// @brief Keyboard-accessible single series charts.
#include <nk/foundation/signal.h>
#include <nk/ui_core/widget.h>
#include <span>

namespace nk {
enum class ChartType { Line, Bar, Area, Pie };

struct ChartPoint {
    std::string label;
    double value;
};

class ChartView final : public Widget {
public:
    static std::shared_ptr<ChartView> create(ChartType type = ChartType::Line);
    [[nodiscard]] ChartType type() const;
    /// Pie charts require nonnegative slices with a positive total.
    bool set_type(ChartType type);
    bool set_points(std::vector<ChartPoint> points);
    [[nodiscard]] std::span<const ChartPoint> points() const;
    [[nodiscard]] std::optional<std::size_t> selected_index() const;
    bool select(std::size_t index);
    Signal<std::size_t>& on_selection_changed();
    SizeRequest measure(const Constraints&) const override;
    bool handle_key_event(const KeyEvent&) override;
    bool handle_mouse_event(const MouseEvent&) override;

protected:
    void snapshot(SnapshotContext&) const override;

private:
    explicit ChartView(ChartType type);
    void update();
    Rect plot() const;
    ChartType type_;
    std::vector<ChartPoint> points_;
    std::optional<std::size_t> selected_;
    Signal<std::size_t> changed_;
    std::vector<double> fractions_;
    mutable std::shared_ptr<const std::vector<uint32_t>> pie_;
};
} // namespace nk
