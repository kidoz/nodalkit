#pragma once

#include <cstddef>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>

namespace nk::detail {

inline constexpr auto NoRow = static_cast<std::size_t>(-1);

inline std::size_t current_row(const SelectionModel* selection) {
    if (!selection) {
        return NoRow;
    }
    const auto current = selection->current_row();
    const auto& selected = selection->selected_rows();
    return current == NoRow && !selected.empty() ? *selected.begin() : current;
}

// A reset has no identity mapping. A removed row must never silently become
// the next row at the same index.
struct RowChange {
    enum class Kind { Insert, Remove, Reset };
    Kind kind;
    std::size_t first = 0;
    std::size_t count = 0;

    [[nodiscard]] std::size_t operator()(std::size_t row) const {
        if (kind == Kind::Reset || row == NoRow) {
            return NoRow;
        }
        if (row < first) {
            return row;
        }
        if (kind == Kind::Insert) {
            return row + count;
        }
        return row - first < count ? NoRow : row - count;
    }
};

struct RowObserver {
    ScopedConnection inserted, removed, reset;

    template <class Callback> void connect(AbstractListModel& model, Callback changed) {
        inserted = ScopedConnection(
            model.on_rows_inserted().connect([changed](std::size_t first, std::size_t count) {
                changed(RowChange{RowChange::Kind::Insert, first, count});
            }));
        removed = ScopedConnection(
            model.on_rows_removed().connect([changed](std::size_t first, std::size_t count) {
                changed(RowChange{RowChange::Kind::Remove, first, count});
            }));
        reset = ScopedConnection(model.on_model_reset().connect(
            [changed] { changed(RowChange{RowChange::Kind::Reset}); }));
    }
};

} // namespace nk::detail
