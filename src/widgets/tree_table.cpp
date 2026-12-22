#include <algorithm>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>
#include <nk/platform/events.h>
#include <nk/widgets/tree_table.h>
#include <stdexcept>

namespace nk {
namespace {
std::string value(const TreeTableColumn& column, const TreeModel& model, TreeNodeId id) {
    return column.text ? column.text(model, id) : std::string(model.display_text(id));
}

// Compare the first two differing siblings. DataTable reverses its arguments
// for descending order, so preserve parent precedence and tie order explicitly.
bool before(const TreeModel& model,
            const TreeTableColumn& column,
            TreeNodeId a,
            TreeNodeId b,
            bool descending) {
    if (a == b) {
        return false;
    }
    auto x = a, y = b;
    auto dx = model.depth(x), dy = model.depth(y);
    while (dx > dy) {
        x = model.parent(x);
        --dx;
    }
    while (dy > dx) {
        y = model.parent(y);
        --dy;
    }
    if (x == y) {
        return descending ? b == x : a == x;
    }
    while (model.parent(x) != model.parent(y)) {
        x = model.parent(x);
        y = model.parent(y);
    }
    if (column.less) {
        if (column.less(model, x, y)) {
            return true;
        }
        if (column.less(model, y, x)) {
            return false;
        }
    } else {
        const auto left = value(column, model, x), right = value(column, model, y);
        if (left != right) {
            return left < right;
        }
    }
    return descending ? x > y : x < y;
}
} // namespace

struct TreeTable::Impl {
    std::shared_ptr<TreeModel> model;
    std::vector<TreeNodeId> nodes;
    Signal<TreeNodeId> activated;
    ScopedConnection changed, activate;
};

TreeTable::TreeTable() : tree_(std::make_unique<Impl>()) {
    add_style_class("tree-table");
    ensure_accessible().set_name("Tree table");
    set_selection_model(std::make_shared<SelectionModel>());
}

TreeTable::~TreeTable() = default;

std::shared_ptr<TreeTable> TreeTable::create(std::shared_ptr<TreeModel> model,
                                             std::vector<TreeTableColumn> columns) {
    if (!model || columns.empty()) {
        throw std::invalid_argument("TreeTable needs a model and columns");
    }
    auto table = std::shared_ptr<TreeTable>(new TreeTable);
    auto weak = std::weak_ptr(table);
    table->tree_->model = model;
    std::vector<DataTableColumn> adapted;
    for (const auto& column : columns) {
        const bool first = adapted.empty();
        adapted.push_back({.id = std::to_string(adapted.size()),
                           .title = column.title,
                           .width = column.width,
                           .text =
                               [model, column, first](const auto&, std::size_t row) {
                                   if (row >= model->visible_row_count()) {
                                       return std::string{};
                                   }
                                   const auto id = model->visible_node_at(row);
                                   if (id == InvalidTreeNodeId) {
                                       return std::string{};
                                   }
                                   auto label = value(column, *model, id);
                                   if (!first) {
                                       return label;
                                   }
                                   const auto marker = !model->has_children(id) ? "    "
                                                       : model->is_expanded(id) ? "-  "
                                                                                : "+  ";
                                   return std::string(3 * model->depth(id), ' ') + marker + label;
                               },
                           .expand = first ? 1.F : 0.F,
                           .less =
                               [weak, column, model](const auto&, std::size_t a, std::size_t b) {
                                   auto owner = weak.lock();
                                   return owner && before(*model,
                                                          column,
                                                          model->visible_node_at(a),
                                                          model->visible_node_at(b),
                                                          owner->sort_direction() ==
                                                              DataTableSortDirection::Descending);
                               }});
    }
    table->set_columns(std::move(adapted));
    table->tree_->changed = ScopedConnection(model->on_model_reset().connect([weak] {
        if (auto self = weak.lock()) {
            self->refresh();
        }
    }));
    table->tree_->activate =
        ScopedConnection(table->on_row_activated().connect([weak](std::size_t row) {
            auto self = weak.lock();
            if (!self || row >= self->tree_->nodes.size()) {
                return;
            }
            auto id = self->tree_->nodes[row];
            if (self->tree().has_children(id)) {
                self->tree().toggle_expanded(id);
            } else {
                self->tree_->activated.emit(id);
            }
        }));
    table->refresh();
    return table;
}

TreeModel& TreeTable::tree() const {
    return *tree_->model;
}

TreeNodeId TreeTable::current_node() const {
    const auto row = selection_model()->current_row();
    return row < tree_->nodes.size() ? tree_->nodes[row] : InvalidTreeNodeId;
}

TreeNodeId TreeTable::node_at(std::size_t row) const {
    return row < tree_->nodes.size() ? tree_->nodes[source_row_for_view_row(row)]
                                     : InvalidTreeNodeId;
}

void TreeTable::refresh() {
    auto id = current_node();
    if (!tree().contains(id)) {
        id = InvalidTreeNodeId;
    }
    while (id != InvalidTreeNodeId && !tree().visible_row_for_node(id)) {
        id = tree().parent(id);
    }
    tree_->nodes.clear();
    std::vector<std::string> labels;
    for (std::size_t i = 0; i < tree().visible_row_count(); ++i) {
        auto node = tree().visible_node_at(i);
        labels.emplace_back(tree().display_text(node));
        tree_->nodes.push_back(node);
    }
    selection_model()->set_current_row(InvalidTreeNodeId);
    selection_model()->clear();
    set_model(std::make_shared<StringListModel>(std::move(labels)));
    if (id != InvalidTreeNodeId) {
        const auto row = tree().visible_row_for_node(id).value();
        selection_model()->set_current_row(row);
        selection_model()->select(row);
    }
}

Signal<TreeNodeId>& TreeTable::on_node_activated() {
    return tree_->activated;
}

bool TreeTable::handle_key_event(const KeyEvent& e) {
    if (e.type != KeyEvent::Type::Press || e.modifiers != Modifiers::None ||
        (e.key != KeyCode::Left && e.key != KeyCode::Right)) {
        return DataTable::handle_key_event(e);
    }
    auto id = current_node();
    if (id == InvalidTreeNodeId) {
        return DataTable::handle_key_event({.type = KeyEvent::Type::Press, .key = KeyCode::Home});
    }
    const bool expand = e.key == KeyCode::Right;
    if (tree().has_children(id) && tree().is_expanded(id) != expand) {
        tree().set_expanded(id, expand);
    } else if (expand && tree().has_children(id)) {
        return DataTable::handle_key_event({.type = KeyEvent::Type::Press, .key = KeyCode::Down});
    } else if (!expand && tree().parent(id) != InvalidTreeNodeId) {
        auto row = tree().visible_row_for_node(tree().parent(id)).value();
        selection_model()->set_current_row(row);
        selection_model()->select(row);
    }
    return true;
}
} // namespace nk
