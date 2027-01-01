#include "row_tracking.h"

#include <cstddef>
#include <memory>
#include <nk/foundation/signal.h>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>
#include <set>
#include <vector>

namespace nk {

struct SelectionModel::Impl {
    SelectionMode mode = SelectionMode::Single;
    std::set<std::size_t> selected;
    std::size_t current = detail::NoRow;
    Signal<> selection_changed;
    Signal<std::size_t> current_changed;
    std::vector<std::weak_ptr<RowBinding>> bindings;

    template <class Map> void remap(Map map) {
        std::set<std::size_t> next;
        for (const auto row : selected) {
            if (const auto mapped = map(row); mapped != detail::NoRow) {
                next.insert(next.end(), mapped);
            }
        }
        const auto previous = current;
        const auto mapped_current = map(current);
        current = mapped_current;
        if (next != selected) {
            selected.swap(next);
            selection_changed.emit();
        }
        if (previous != mapped_current && current == mapped_current) {
            current_changed.emit(mapped_current);
        }
    }
};

struct SelectionModel::RowBinding {
    std::weak_ptr<AbstractListModel> model;
    detail::RowObserver rows;
};

std::shared_ptr<SelectionModel::RowBinding>
SelectionModel::track_rows(const std::shared_ptr<SelectionModel>& selection,
                           const std::shared_ptr<AbstractListModel>& model) {
    if (!selection || !model) {
        return {};
    }
    auto& bindings = selection->impl_->bindings;
    std::erase_if(bindings, [](const auto& entry) { return entry.expired(); });
    for (const auto& entry : bindings) {
        if (auto existing = entry.lock(); existing && existing->model.lock() == model) {
            return existing;
        }
    }

    auto binding = std::make_shared<RowBinding>();
    binding->model = model;
    bindings.emplace_back(binding);
    // Views own the subscription. The model's slots must not keep either object alive.
    const std::weak_ptr weak = selection;
    binding->rows.connect(*model, [weak](detail::RowChange change) {
        if (const auto owner = weak.lock()) {
            owner->impl_->remap(change);
        }
    });
    selection->impl_->remap(
        [size = model->row_count()](auto row) { return row < size ? row : detail::NoRow; });
    return binding;
}

SelectionModel::SelectionModel(SelectionMode mode) : impl_(std::make_unique<Impl>()) {
    impl_->mode = mode;
}

SelectionModel::~SelectionModel() = default;

SelectionMode SelectionModel::mode() const {
    return impl_->mode;
}

void SelectionModel::set_mode(SelectionMode mode) {
    impl_->mode = mode;
    clear();
}

void SelectionModel::select(std::size_t row) {
    if (impl_->mode == SelectionMode::None) {
        return;
    }
    if (impl_->mode == SelectionMode::Single) {
        impl_->selected.clear();
    }
    impl_->selected.insert(row);
    impl_->selection_changed.emit();
}

void SelectionModel::deselect(std::size_t row) {
    if (impl_->selected.erase(row) > 0) {
        impl_->selection_changed.emit();
    }
}

void SelectionModel::toggle(std::size_t row) {
    if (is_selected(row)) {
        deselect(row);
    } else {
        select(row);
    }
}

void SelectionModel::clear() {
    if (!impl_->selected.empty()) {
        impl_->selected.clear();
        impl_->selection_changed.emit();
    }
}

bool SelectionModel::is_selected(std::size_t row) const {
    return impl_->selected.contains(row);
}

const std::set<std::size_t>& SelectionModel::selected_rows() const {
    return impl_->selected;
}

std::size_t SelectionModel::current_row() const {
    return impl_->current;
}

void SelectionModel::set_current_row(std::size_t row) {
    if (impl_->current != row) {
        impl_->current = row;
        impl_->current_changed.emit(row);
    }
}

Signal<>& SelectionModel::on_selection_changed() {
    return impl_->selection_changed;
}

Signal<std::size_t>& SelectionModel::on_current_changed() {
    return impl_->current_changed;
}

} // namespace nk
