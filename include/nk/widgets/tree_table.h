#pragma once
/// @file tree_table.h
/// @brief Sortable columns over the visible nodes of a tree.
#include <nk/model/tree_model.h>
#include <nk/widgets/data_table.h>

namespace nk {
struct TreeTableColumn {
    std::string title;
    /// Defaults to the node label. The first column also draws the outline.
    std::function<std::string(const TreeModel&, TreeNodeId)> text{};
    float width = 160;
    std::function<bool(const TreeModel&, TreeNodeId, TreeNodeId)> less{};
};

class TreeTable final : public DataTable {
public:
    static std::shared_ptr<TreeTable> create(std::shared_ptr<TreeModel> tree,
                                             std::vector<TreeTableColumn> columns = {{"Name"}});
    ~TreeTable() override;
    [[nodiscard]] TreeModel& tree() const;
    [[nodiscard]] TreeNodeId node_at(std::size_t display_row) const;
    [[nodiscard]] TreeNodeId current_node() const;
    Signal<TreeNodeId>& on_node_activated();
    bool handle_key_event(const KeyEvent& event) override;

private:
    TreeTable();
    void refresh();
    using DataTable::set_columns;
    using DataTable::set_model;
    using DataTable::set_selection_model;
    struct Impl;
    std::unique_ptr<Impl> tree_;
};
} // namespace nk
