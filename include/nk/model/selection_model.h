#pragma once

/// @file selection_model.h
/// @brief Selection tracking for item views.

#include <cstddef>
#include <memory>
#include <nk/foundation/signal.h>
#include <set>

namespace nk {

class AbstractListModel;

/// Selection behavior mode.
enum class SelectionMode {
    None,     ///< No selection allowed.
    Single,   ///< At most one item selected.
    Multiple, ///< Multiple items can be selected.
};

/// Tracks which rows are selected in an item view. ListView, GridView and
/// DataTable share one subscription per model and selection. Insertions and
/// removals shift surviving source indices. A full reset clears the selection.
/// Share a selection only between views of the same source model.
class SelectionModel {
public:
    explicit SelectionModel(SelectionMode mode = SelectionMode::Single);
    ~SelectionModel();

    SelectionModel(const SelectionModel&) = delete;
    SelectionModel& operator=(const SelectionModel&) = delete;

    [[nodiscard]] SelectionMode mode() const;
    void set_mode(SelectionMode mode);

    /// Select a single row (for Single mode, deselects others).
    void select(std::size_t row);

    /// Deselect a row.
    void deselect(std::size_t row);

    /// Toggle selection for a row.
    void toggle(std::size_t row);

    /// Clear all selection.
    void clear();

    /// Whether a row is selected.
    [[nodiscard]] bool is_selected(std::size_t row) const;

    /// All selected rows.
    [[nodiscard]] const std::set<std::size_t>& selected_rows() const;

    /// The "current" row (e.g. for keyboard navigation). -1 if none.
    [[nodiscard]] std::size_t current_row() const;
    void set_current_row(std::size_t row);

    /// Emitted when the selection changes.
    Signal<>& on_selection_changed();

    /// Emitted when the current row changes.
    Signal<std::size_t>& on_current_changed();

private:
    friend class ListView;
    friend class GridView;
    friend class DataTable;
    struct RowBinding;
    static std::shared_ptr<RowBinding> track_rows(const std::shared_ptr<SelectionModel>& selection,
                                                  const std::shared_ptr<AbstractListModel>& model);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace nk
