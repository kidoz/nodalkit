#include "../model/row_tracking.h"
#include "row_damage.h"

#include <algorithm>
#include <cmath>
#include <nk/accessibility/role.h>
#include <nk/model/abstract_list_model.h>
#include <nk/model/list_model_adapters.h>
#include <nk/model/selection_model.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/platform/window.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/text_field.h>
#include <numeric>
#include <sstream>

namespace nk {

namespace {

FontDescriptor table_font(float size = 13.0F, FontWeight weight = FontWeight::Regular) {
    return FontDescriptor{
        .family = {},
        .size = size,
        .weight = weight,
    };
}

float total_column_width(std::span<const DataTableColumn> columns) {
    float width = 0.0F;
    for (const auto& column : columns) {
        width += std::max(1.0F, column.width);
    }
    return width;
}

std::vector<float> resolved_column_widths(std::span<const DataTableColumn> columns,
                                          float available_width) {
    std::vector<float> widths;
    widths.reserve(columns.size());
    float base_width = 0.0F;
    float total_expand = 0.0F;
    for (const auto& column : columns) {
        const float width = std::max(1.0F, column.width);
        widths.push_back(width);
        base_width += width;
        total_expand += std::max(0.0F, column.expand);
    }

    const float extra_width = std::max(0.0F, available_width - base_width);
    if (extra_width <= 0.0F || total_expand <= 0.0F) {
        return widths;
    }
    for (std::size_t index = 0; index < columns.size(); ++index) {
        widths[index] += extra_width * (std::max(0.0F, columns[index].expand) / total_expand);
    }
    return widths;
}

Rect table_inner_rect(const DataTable& table) {
    auto body = table.allocation();
    if (has_flag(table.state_flags(), StateFlags::Focused)) {
        body = {body.x + 2.0F, body.y + 2.0F, body.width - 4.0F, body.height - 4.0F};
    }
    return {
        body.x + 1.0F,
        body.y + 1.0F,
        std::max(0.0F, body.width - 2.0F),
        std::max(0.0F, body.height - 2.0F),
    };
}

Rect table_header_rect(const DataTable& table, float header_height) {
    const auto inner = table_inner_rect(table);
    return {inner.x, inner.y, inner.width, std::min(header_height, inner.height)};
}

Rect table_body_rect(const DataTable& table, float header_height) {
    const auto inner = table_inner_rect(table);
    const float header = std::min(header_height, inner.height);
    return {inner.x, inner.y + header, inner.width, std::max(0.0F, inner.height - header)};
}

Rect table_rows_viewport_rect(const DataTable& table,
                              float header_height,
                              std::span<const DataTableColumn> columns) {
    auto body = table_body_rect(table, header_height);
    const bool show_h_scrollbar = total_column_width(columns) > body.width;
    if (show_h_scrollbar) {
        body.height = std::max(0.0F, body.height - 12.0F);
    }
    return body;
}

float max_scroll_offset(const AbstractListModel* model, float row_height, float viewport_height) {
    if (!model || viewport_height <= 0.0F) {
        return 0.0F;
    }
    const float content_height = static_cast<float>(model->row_count()) * row_height;
    return std::max(0.0F, content_height - viewport_height);
}

void clamp_scroll_offset(float& scroll_offset,
                         const AbstractListModel* model,
                         float row_height,
                         float viewport_height) {
    scroll_offset =
        std::clamp(scroll_offset, 0.0F, max_scroll_offset(model, row_height, viewport_height));
}

float max_horizontal_scroll_offset(std::span<const DataTableColumn> columns, float viewport_width) {
    return std::max(0.0F, total_column_width(columns) - std::max(0.0F, viewport_width));
}

void clamp_horizontal_scroll_offset(float& scroll_offset,
                                    std::span<const DataTableColumn> columns,
                                    float viewport_width) {
    scroll_offset =
        std::clamp(scroll_offset, 0.0F, max_horizontal_scroll_offset(columns, viewport_width));
}

int view_row_at_point(const AbstractListModel* display_model,
                      float row_height,
                      float scroll_offset,
                      Rect body,
                      Point point) {
    if (!display_model || row_height <= 0.0F || !body.contains(point)) {
        return -1;
    }

    const float local_y = point.y - body.y + scroll_offset;
    const int row = static_cast<int>(local_y / row_height);
    if (row < 0 || row >= static_cast<int>(display_model->row_count())) {
        return -1;
    }
    return row;
}

int column_at_point(std::span<const float> column_widths,
                    Rect header,
                    float horizontal_scroll_offset,
                    Point point) {
    if (!header.contains(point)) {
        return -1;
    }

    float x = header.x - horizontal_scroll_offset;
    for (std::size_t index = 0; index < column_widths.size(); ++index) {
        const float width = column_widths[index];
        if (point.x >= x && point.x < x + width) {
            return static_cast<int>(index);
        }
        x += width;
    }
    return -1;
}

int resize_column_at_point(std::span<const float> column_widths,
                           Rect header,
                           float horizontal_scroll_offset,
                           Point point) {
    if (!header.contains(point)) {
        return -1;
    }

    float x = header.x - horizontal_scroll_offset;
    constexpr float HitSlop = 5.0F;
    for (std::size_t index = 0; index < column_widths.size(); ++index) {
        x += column_widths[index];
        if (std::abs(point.x - x) <= HitSlop) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

std::string default_cell_text(const AbstractListModel& model, std::size_t row) {
    return model.display_text(row);
}

std::string
cell_text(const DataTableColumn& column, const AbstractListModel& model, std::size_t source_row) {
    if (column.text) {
        return column.text(model, source_row);
    }
    return default_cell_text(model, source_row);
}

DataTableSortDirection toggled_direction(DataTableSortDirection current) {
    return current == DataTableSortDirection::Ascending ? DataTableSortDirection::Descending
                                                        : DataTableSortDirection::Ascending;
}

std::string table_accessible_description(const AbstractListModel* model,
                                         std::span<const DataTableColumn> columns,
                                         const SelectionModel* selection) {
    std::ostringstream stream;
    stream << (model ? model->row_count() : 0) << " rows, " << columns.size() << " columns";
    const auto current = detail::current_row(selection);
    if (model && current < model->row_count()) {
        stream << ", current row " << (current + 1);
    }
    if (selection && !selection->selected_rows().empty()) {
        stream << ", " << selection->selected_rows().size() << " selected";
    }
    return stream.str();
}

} // namespace

class DataTable::Editor final : public TextField {
public:
    Editor() : TextField({}) {}

    bool capture_key_event(const KeyEvent& e) override {
        if (e.type == KeyEvent::Type::Press && e.key == KeyCode::Tab && parent() &&
            !has_preedit() && (e.modifiers == Modifiers::None || e.modifiers == Modifiers::Shift)) {
            return static_cast<DataTable&>(*parent()).advance_edit(e.modifiers == Modifiers::Shift);
        }
        return false;
    }

    bool handle_key_event(const KeyEvent& e) override {
        if (e.type == KeyEvent::Type::Press && !has_preedit() && parent()) {
            auto& table = static_cast<DataTable&>(*parent());
            if (e.key == KeyCode::Escape) {
                table.cancel_edit();
                return true;
            }
            if (e.key == KeyCode::Return) {
                table.commit_edit();
                return true;
            }
        }
        // Keep caret navigation from selecting another row at text boundaries.
        return TextField::handle_key_event(e) || e.key == KeyCode::Up || e.key == KeyCode::Down;
    }

    void on_focus_changed(bool focused) override {
        TextField::on_focus_changed(focused);
        if (!focused && parent()) {
            static_cast<DataTable&>(*parent()).finish_edit(false);
        }
    }
};

struct DataTable::Impl {
    std::shared_ptr<Editor> editor;
    std::optional<std::size_t> editing;
    std::size_t edit_column = 0;
    std::string error;
    bool committing = false;
    ScopedConnection draft_changed;
    std::shared_ptr<AbstractListModel> model;
    std::shared_ptr<SortListModel> display_model = std::make_shared<SortListModel>();
    std::size_t display_row_count = 0;
    std::shared_ptr<SelectionModel> selection;
    std::shared_ptr<SelectionModel::RowBinding> row_binding;
    std::vector<DataTableColumn> columns;
    float row_height = 28.0F;
    float header_height = 30.0F;
    std::size_t active_column = 0;
    float min_column_width = 56.0F;
    std::optional<std::size_t> pending_reveal;
    float scroll_offset = 0.0F;
    float horizontal_scroll_offset = 0.0F;
    bool resizing_column = false;
    std::size_t resize_column = detail::NoRow;
    float resize_start_x = 0.0F;
    float resize_start_width = 0.0F;
    std::optional<std::size_t> sort_column;
    DataTableSortDirection sort_direction = DataTableSortDirection::None;
    Signal<std::size_t> row_activated;
    ScopedConnection model_reset, display_changed;
    detail::RowObserver source_rows;
    ScopedConnection source_changed;
    ScopedConnection selection_changed;
    ScopedConnection current_changed;
};

std::shared_ptr<DataTable> DataTable::create() {
    return std::shared_ptr<DataTable>(new DataTable());
}

DataTable::DataTable() : impl_(std::make_unique<Impl>()) {
    set_focusable(true);
    add_style_class("data-table");
    auto& accessible = ensure_accessible();
    accessible.set_role(AccessibleRole::Grid);
    accessible.set_name("Data table");
    sync_accessible_summary();
}

DataTable::~DataTable() = default;

bool DataTable::is_editing() const {
    return impl_->editing.has_value();
}

std::string_view DataTable::edit_error() const {
    return impl_->error;
}

bool DataTable::begin_edit(std::size_t row, std::size_t column) {
    if (!is_sensitive() || !impl_->model || row >= impl_->model->row_count() ||
        column >= impl_->columns.size() || !impl_->columns[column].commit || impl_->committing) {
        return false;
    }
    const auto alive = shared_from_this();
    finish_edit(false);
    if (!impl_->editor) {
        impl_->editor = std::make_shared<Editor>();
        impl_->editor->set_visible(false);
        append_child(impl_->editor);
        impl_->draft_changed =
            ScopedConnection(impl_->editor->on_text_changed().connect([this](std::string_view) {
                if (!impl_->error.empty()) {
                    impl_->error.clear();
                    impl_->editor->ensure_accessible().set_description({});
                    queue_redraw();
                }
            }));
    }
    impl_->editing = row;
    impl_->edit_column = impl_->active_column = column;
    if (auto selection = impl_->selection) {
        if (selection->current_row() != row) {
            selection->set_current_row(row);
        }
        if (impl_->editing != row || impl_->edit_column != column) {
            return false;
        }
        if (!selection->is_selected(row)) {
            selection->select(row);
        }
        if (impl_->editing != row || impl_->edit_column != column) {
            return false;
        }
    }
    auto& editor = *impl_->editor;
    editor.ensure_accessible().set_name(impl_->columns[column].title);
    editor.set_text(cell_text(impl_->columns[column], *impl_->model, row));
    editor.set_visible(true);
    place_editor();
    editor.grab_focus();
    editor.select_all();
    queue_redraw();
    return true;
}

bool DataTable::advance_edit(bool reverse) {
    if (!is_editing()) {
        return false;
    }
    const auto alive = shared_from_this();
    const auto row = *impl_->editing;
    const auto model = impl_->model;
    auto col = impl_->edit_column;
    if (!commit_edit()) {
        return true;
    }
    if (impl_->model != model || col >= impl_->columns.size()) {
        return false;
    }
    auto view = view_row_for_source_row(row);
    if (!view) {
        return false;
    }
    // Skip read-only columns. At either end normal Tab traversal resumes.
    for (std::size_t n = 0; n < impl_->columns.size(); ++n) {
        if (reverse) {
            if (col == 0) {
                if (*view == 0) {
                    return false;
                }
                --*view;
                col = impl_->columns.size();
            }
            --col;
        } else if (++col == impl_->columns.size()) {
            if (++*view >= impl_->display_model->row_count()) {
                return false;
            }
            col = 0;
        }
        if (impl_->columns[col].commit) {
            return begin_edit(source_row_for_view_row(*view), col);
        }
    }
    return false;
}

void DataTable::place_editor() {
    if (!is_editing()) {
        return;
    }
    auto view = view_row_for_source_row(*impl_->editing);
    if (!view) {
        return;
    }
    const auto body = table_rows_viewport_rect(*this, impl_->header_height, impl_->columns);
    auto widths = resolved_column_widths(impl_->columns, body.width);
    const auto start = std::accumulate(widths.begin(), widths.begin() + impl_->edit_column, 0.0F);
    const auto top = static_cast<float>(*view) * impl_->row_height;
    const auto width = std::min(body.width, widths[impl_->edit_column]);
    const auto height = std::min(body.height, impl_->row_height);
    impl_->horizontal_scroll_offset = std::clamp(
        impl_->horizontal_scroll_offset, std::max(0.0F, start - (body.width - width)), start);
    impl_->scroll_offset =
        std::clamp(impl_->scroll_offset, std::max(0.0F, top - (body.height - height)), top);
    impl_->editor->allocate({body.x + start - impl_->horizontal_scroll_offset,
                             body.y + top - impl_->scroll_offset,
                             width,
                             height});
}

bool DataTable::commit_edit() {
    if (!is_editing() || impl_->committing) {
        return false;
    }
    const auto alive = shared_from_this();
    const auto model = impl_->model;
    const auto commit = impl_->columns[impl_->edit_column].commit;
    const auto draft = std::string(impl_->editor->text());
    impl_->committing = true;
    std::string error;
    try {
        error = commit(*model, *impl_->editing, draft);
    } catch (...) {
        impl_->committing = false;
        throw;
    }
    impl_->committing = false;
    if (!is_editing()) {
        return error.empty();
    }
    if (!error.empty()) {
        impl_->error = std::move(error);
        impl_->editor->ensure_accessible().set_description(impl_->error);
        queue_redraw();
        return false;
    }
    finish_edit(true);
    rebuild_sort();
    sync_accessible_summary();
    return true;
}

void DataTable::cancel_edit() {
    finish_edit(true);
}

void DataTable::finish_edit(bool restore_focus) {
    if (!impl_->editing) {
        return;
    }
    impl_->editing.reset();
    impl_->error.clear();
    impl_->editor->ensure_accessible().set_description({});
    impl_->editor->set_visible(false);
    if (restore_focus) {
        grab_focus();
    }
    queue_redraw();
}

void DataTable::reveal_row(std::size_t source_row) {
    impl_->pending_reveal.reset();
    if (!impl_->model || source_row >= impl_->model->row_count()) {
        return;
    }
    const auto row = view_row_for_source_row(source_row);
    if (!row) {
        return;
    }
    const auto body = table_rows_viewport_rect(*this, impl_->header_height, impl_->columns);
    if (body.height <= 0) {
        impl_->pending_reveal = source_row;
        return;
    }
    const float top = static_cast<float>(*row) * impl_->row_height;
    const float available = std::max(0.F, body.height - impl_->row_height);
    const float next = std::clamp(impl_->scroll_offset, std::max(0.0F, top - available), top);
    if (next != impl_->scroll_offset) {
        impl_->scroll_offset = next;
        queue_redraw();
    }
}

void DataTable::set_model(std::shared_ptr<AbstractListModel> model) {
    if (impl_->model == model) {
        return;
    }

    cancel_edit();
    impl_->pending_reveal.reset();
    impl_->model = std::move(model);
    impl_->row_binding = SelectionModel::track_rows(impl_->selection, impl_->model);
    reconnect_model();
    clamp_scroll_offset(
        impl_->scroll_offset,
        impl_->display_model.get(),
        impl_->row_height,
        table_rows_viewport_rect(*this, impl_->header_height, impl_->columns).height);
    clamp_horizontal_scroll_offset(
        impl_->horizontal_scroll_offset, impl_->columns, table_inner_rect(*this).width);
    sync_accessible_summary();
    queue_layout();
    queue_redraw();
}

AbstractListModel* DataTable::model() const {
    return impl_->model.get();
}

void DataTable::set_selection_model(std::shared_ptr<SelectionModel> model) {
    impl_->selection = std::move(model);
    impl_->selection_changed.disconnect();
    impl_->current_changed.disconnect();
    impl_->row_binding = SelectionModel::track_rows(impl_->selection, impl_->model);
    if (impl_->selection) {
        impl_->selection_changed = ScopedConnection(
            impl_->selection->on_selection_changed().connect([this] { queue_selection_redraw(); }));
        impl_->current_changed = ScopedConnection(impl_->selection->on_current_changed().connect(
            [this](std::size_t) { queue_selection_redraw(); }));
    }
    sync_accessible_summary();
    queue_redraw();
}

SelectionModel* DataTable::selection_model() const {
    return impl_->selection.get();
}

void DataTable::set_columns(std::vector<DataTableColumn> columns) {
    cancel_edit();
    impl_->active_column = 0;
    impl_->resizing_column = false;
    impl_->columns = std::move(columns);
    for (auto& column : impl_->columns) {
        column.width = std::max(impl_->min_column_width, column.width);
        column.expand = std::max(0.0F, column.expand);
    }
    if (impl_->sort_column && *impl_->sort_column >= impl_->columns.size()) {
        clear_sort();
        return;
    }
    rebuild_sort();
    clamp_horizontal_scroll_offset(
        impl_->horizontal_scroll_offset, impl_->columns, table_inner_rect(*this).width);
    sync_accessible_summary();
    queue_layout();
    queue_redraw();
}

std::span<const DataTableColumn> DataTable::columns() const {
    return impl_->columns;
}

void DataTable::resize_column(std::size_t column, float width) {
    if (column >= impl_->columns.size() || !std::isfinite(width)) {
        return;
    }
    auto& target = impl_->columns[column];
    target.width = std::max(impl_->min_column_width, width);
    target.expand = 0;
    clamp_horizontal_scroll_offset(
        impl_->horizontal_scroll_offset, impl_->columns, table_inner_rect(*this).width);
    queue_layout();
    queue_redraw();
}

void DataTable::set_min_column_width(float width) {
    impl_->min_column_width = std::max(1.0F, width);
    for (auto& column : impl_->columns) {
        column.width = std::max(impl_->min_column_width, column.width);
    }
    clamp_horizontal_scroll_offset(
        impl_->horizontal_scroll_offset, impl_->columns, table_inner_rect(*this).width);
    queue_layout();
    queue_redraw();
}

float DataTable::min_column_width() const {
    return impl_->min_column_width;
}

void DataTable::set_row_height(float height) {
    impl_->row_height = std::max(1.0F, height);
    clamp_scroll_offset(
        impl_->scroll_offset,
        impl_->display_model.get(),
        impl_->row_height,
        table_rows_viewport_rect(*this, impl_->header_height, impl_->columns).height);
    queue_layout();
    queue_redraw();
}

float DataTable::row_height() const {
    return impl_->row_height;
}

void DataTable::set_header_height(float height) {
    impl_->header_height = std::max(1.0F, height);
    clamp_scroll_offset(
        impl_->scroll_offset,
        impl_->display_model.get(),
        impl_->row_height,
        table_rows_viewport_rect(*this, impl_->header_height, impl_->columns).height);
    queue_layout();
    queue_redraw();
}

float DataTable::header_height() const {
    return impl_->header_height;
}

void DataTable::sort_by_column(std::size_t column, DataTableSortDirection direction) {
    if (column >= impl_->columns.size() || !impl_->columns[column].sortable ||
        direction == DataTableSortDirection::None) {
        clear_sort();
        return;
    }

    impl_->sort_column = column;
    impl_->sort_direction = direction;
    rebuild_sort();
    sync_accessible_summary();
    queue_redraw();
}

void DataTable::clear_sort() {
    impl_->sort_column.reset();
    impl_->sort_direction = DataTableSortDirection::None;
    rebuild_sort();
    sync_accessible_summary();
    queue_redraw();
}

std::optional<std::size_t> DataTable::sort_column() const {
    return impl_->sort_column;
}

DataTableSortDirection DataTable::sort_direction() const {
    return impl_->sort_direction;
}

Signal<std::size_t>& DataTable::on_row_activated() {
    return impl_->row_activated;
}

SizeRequest DataTable::measure(const Constraints& /*constraints*/) const {
    const float min_width = std::min(220.0F, std::max(1.0F, total_column_width(impl_->columns)));
    const float natural_width = std::max(320.0F, total_column_width(impl_->columns) + 2.0F);
    const float body_rows = static_cast<float>(
        impl_->display_model
            ? std::min<std::size_t>(8, std::max<std::size_t>(4, impl_->display_model->row_count()))
            : 4);
    const float natural_height = impl_->header_height + (body_rows * impl_->row_height) + 2.0F;
    return {
        min_width, impl_->header_height + impl_->row_height + 2.0F, natural_width, natural_height};
}

void DataTable::allocate(const Rect& allocation) {
    Widget::allocate(allocation);
    if (impl_->pending_reveal) {
        reveal_row(*impl_->pending_reveal);
    }
    clamp_scroll_offset(
        impl_->scroll_offset,
        impl_->display_model.get(),
        impl_->row_height,
        table_rows_viewport_rect(*this, impl_->header_height, impl_->columns).height);
    clamp_horizontal_scroll_offset(
        impl_->horizontal_scroll_offset, impl_->columns, table_inner_rect(*this).width);
    place_editor();
}

bool DataTable::handle_mouse_event(const MouseEvent& event) {
    if (event.type == MouseEvent::Type::Press && event.button == 1) {
        const Point point{event.x, event.y};
        const auto header = table_header_rect(*this, impl_->header_height);
        const auto column_widths = resolved_column_widths(impl_->columns, header.width);
        const int resize_column =
            resize_column_at_point(column_widths, header, impl_->horizontal_scroll_offset, point);
        if (resize_column >= 0) {
            impl_->resizing_column = true;
            impl_->resize_column = static_cast<std::size_t>(resize_column);
            impl_->active_column = impl_->resize_column;
            impl_->resize_start_x = event.x;
            impl_->resize_start_width = column_widths[impl_->resize_column];
            impl_->columns[impl_->resize_column].width = impl_->resize_start_width;
            impl_->columns[impl_->resize_column].expand = 0.0F;
            return true;
        }

        const int column =
            column_at_point(column_widths, header, impl_->horizontal_scroll_offset, point);
        if (column >= 0) {
            const auto column_index = static_cast<std::size_t>(column);
            if (impl_->columns[column_index].sortable) {
                const auto next_direction =
                    impl_->sort_column && *impl_->sort_column == column_index
                        ? toggled_direction(impl_->sort_direction)
                        : DataTableSortDirection::Ascending;
                sort_by_column(column_index, next_direction);
            }
            return true;
        }

        const auto body = table_body_rect(*this, impl_->header_height);
        const int view_row = view_row_at_point(
            impl_->display_model.get(), impl_->row_height, impl_->scroll_offset, body, point);
        if (view_row >= 0) {
            const auto source_row = source_row_for_view_row(static_cast<std::size_t>(view_row));
            if (impl_->selection) {
                impl_->selection->set_current_row(source_row);
                impl_->selection->select(source_row);
            }
            const int cell =
                column_at_point(column_widths, body, impl_->horizontal_scroll_offset, point);
            if (cell >= 0) {
                impl_->active_column = static_cast<std::size_t>(cell);
            }
            if (event.click_count >= 2) {
                if (cell >= 0 && begin_edit(source_row, impl_->active_column)) {
                    return true;
                }
                impl_->row_activated.emit(source_row);
            }
            return true;
        }
        return body.contains(point);
    }

    if (event.type == MouseEvent::Type::Move && impl_->resizing_column) {
        if (impl_->resize_column < impl_->columns.size()) {
            const float delta = event.x - impl_->resize_start_x;
            resize_column(impl_->resize_column, impl_->resize_start_width + delta);
        }
        return true;
    }

    if (event.type == MouseEvent::Type::Release && impl_->resizing_column) {
        impl_->resizing_column = false;
        impl_->resize_column = detail::NoRow;
        return true;
    }

    if (event.type == MouseEvent::Type::Scroll) {
        if (is_editing()) {
            return true;
        }
        const auto body = table_body_rect(*this, impl_->header_height);
        if (!body.contains({event.x, event.y}) || !impl_->display_model) {
            return false;
        }
        const float horizontal_unit = event.precise_scrolling ? 1.0F : 32.0F;
        const float vertical_unit = event.precise_scrolling ? 1.0F : impl_->row_height;
        const float next_h =
            std::clamp(impl_->horizontal_scroll_offset - event.scroll_dx * horizontal_unit,
                       0.0F,
                       max_horizontal_scroll_offset(impl_->columns, table_inner_rect(*this).width));
        const float next_v = std::clamp(
            impl_->scroll_offset - event.scroll_dy * vertical_unit,
            0.0F,
            max_scroll_offset(
                impl_->display_model.get(),
                impl_->row_height,
                table_rows_viewport_rect(*this, impl_->header_height, impl_->columns).height));
        if (next_h == impl_->horizontal_scroll_offset && next_v == impl_->scroll_offset) {
            return false;
        }
        impl_->horizontal_scroll_offset = next_h;
        impl_->scroll_offset = next_v;
        queue_redraw();
        return true;
    }

    return false;
}

bool DataTable::handle_key_event(const KeyEvent& event) {
    if (event.type == KeyEvent::Type::Press && !impl_->columns.empty() &&
        (event.key == KeyCode::Left || event.key == KeyCode::Right) &&
        (event.modifiers == Modifiers::Ctrl ||
         event.modifiers == (Modifiers::Ctrl | Modifiers::Shift))) {
        const bool right = event.key == KeyCode::Right;
        auto& index = impl_->active_column;
        const float width = table_inner_rect(*this).width;
        if (event.modifiers == Modifiers::Ctrl) {
            if (right && index + 1 < impl_->columns.size()) {
                ++index;
            }
            if (!right && index) {
                --index;
            }
        } else {
            resize_column(index,
                          resolved_column_widths(impl_->columns, width)[index] + (right ? 8 : -8));
        }
        const auto widths = resolved_column_widths(impl_->columns, width);
        const float start = std::accumulate(widths.begin(), widths.begin() + index, 0.0F);
        impl_->horizontal_scroll_offset =
            std::clamp(impl_->horizontal_scroll_offset,
                       std::clamp(start - std::max(0.0F, width - widths[index]), 0.0F, start),
                       start);
        ensure_accessible().set_description(impl_->columns[index].title + ", " +
                                            std::to_string(static_cast<int>(widths[index])) +
                                            " px");
        queue_redraw();
        return true;
    }
    if (event.type != KeyEvent::Type::Press || !impl_->display_model ||
        impl_->display_model->row_count() == 0) {
        return false;
    }

    auto select_view_row = [this](std::size_t view_row) {
        const auto source_row = source_row_for_view_row(view_row);
        if (impl_->selection) {
            impl_->selection->set_current_row(source_row);
            impl_->selection->select(source_row);
        }

        reveal_row(source_row);
    };

    const auto row_count = impl_->display_model->row_count();
    const auto current_source = detail::current_row(impl_->selection.get());
    const auto current_view =
        current_source == detail::NoRow ? std::nullopt : view_row_for_source_row(current_source);
    if (!current_view && impl_->selection &&
        (event.key == KeyCode::Return || event.key == KeyCode::Space)) {
        return false;
    }
    const auto current_view_row = current_view.value_or(0);

    switch (event.key) {
    case KeyCode::F2:
        return begin_edit(source_row_for_view_row(current_view_row), impl_->active_column);
    case KeyCode::Up:
        select_view_row(current_view_row > 0 ? current_view_row - 1 : 0);
        return true;
    case KeyCode::Down:
        select_view_row(std::min(current_view_row + 1, row_count - 1));
        return true;
    case KeyCode::Home:
        select_view_row(0);
        return true;
    case KeyCode::End:
        select_view_row(row_count - 1);
        return true;
    case KeyCode::PageUp: {
        const auto body = table_rows_viewport_rect(*this, impl_->header_height, impl_->columns);
        const auto page_rows =
            std::max<std::size_t>(1, static_cast<std::size_t>(body.height / impl_->row_height));
        select_view_row(current_view_row > page_rows ? current_view_row - page_rows : 0);
        return true;
    }
    case KeyCode::PageDown: {
        const auto body = table_rows_viewport_rect(*this, impl_->header_height, impl_->columns);
        const auto page_rows =
            std::max<std::size_t>(1, static_cast<std::size_t>(body.height / impl_->row_height));
        select_view_row(std::min(current_view_row + page_rows, row_count - 1));
        return true;
    }
    case KeyCode::Return:
    case KeyCode::Space:
        impl_->row_activated.emit(source_row_for_view_row(current_view_row));
        return true;
    default:
        return false;
    }
}

void DataTable::snapshot(SnapshotContext& ctx) const {
    const auto a = allocation();
    const float corner_radius = theme_number("corner-radius", 8.0F);
    auto body = a;
    if (has_flag(state_flags(), StateFlags::Focused)) {
        const auto focus_ring = theme_color("focus-ring-color");
        ctx.add_rounded_rect(
            a, Color{focus_ring.r, focus_ring.g, focus_ring.b, 0.08F}, corner_radius + 1.0F);
        body = {a.x + 1.5F, a.y + 1.5F, a.width - 3.0F, a.height - 3.0F};
    }

    const auto background = theme_color("background", Color{1.0F, 1.0F, 1.0F, 1.0F});
    const auto border = theme_color("border-color");
    const auto header_bg = theme_color("header-background", Color{0.94F, 0.95F, 0.97F, 1.0F});
    const auto separator = theme_color("row-separator-color");
    const auto text_color = theme_color("text-color");
    const auto muted_text = theme_color("muted-text-color");
    // Selection swaps to the muted pair while the window is inactive so the
    // active-window accent highlight reads as window state.
    const bool window_active = host_window() == nullptr || host_window()->is_focused();
    const auto selected_bg = window_active ? theme_color("selected-background")
                                           : theme_color("inactive-selected-background");
    const auto selected_text = window_active
                                   ? theme_color("selected-text-color", text_color)
                                   : theme_color("inactive-selected-text-color", text_color);
    const auto focus_ring = theme_color("focus-ring-color");
    const auto scrollbar_track = theme_color("scrollbar-track-color");
    const auto scrollbar_thumb = theme_color("scrollbar-thumb-color");

    ctx.add_rounded_rect(body, background, corner_radius);
    ctx.add_border(body, border, 1.0F, corner_radius);

    const Rect inner = {body.x + 1.0F,
                        body.y + 1.0F,
                        std::max(0.0F, body.width - 2.0F),
                        std::max(0.0F, body.height - 2.0F)};
    const Rect header = {
        inner.x, inner.y, inner.width, std::min(impl_->header_height, inner.height)};
    const auto column_widths = resolved_column_widths(impl_->columns, inner.width);
    const bool show_h_scrollbar = total_column_width(impl_->columns) > inner.width;
    const Rect rows = table_rows_viewport_rect(*this, impl_->header_height, impl_->columns);

    ctx.push_rounded_clip(inner, corner_radius);
    ctx.add_color_rect(header, header_bg);
    ctx.add_color_rect({header.x, header.bottom() - 1.0F, header.width, 1.0F}, border);

    const auto header_font = table_font(12.5F, FontWeight::Medium);
    const auto cell_font = table_font();
    ctx.push_rounded_clip(header, 0.0F);
    float x = header.x - impl_->horizontal_scroll_offset;
    for (std::size_t column_index = 0; column_index < impl_->columns.size(); ++column_index) {
        const auto& column = impl_->columns[column_index];
        const float width = column_widths[column_index];
        const Rect cell = {x, header.y, width, header.height};
        if (column_index == impl_->active_column &&
            has_flag(state_flags(), StateFlags::FocusVisible)) {
            ctx.add_border(cell, focus_ring, 2, 0);
        }
        const bool sorted = impl_->sort_column && *impl_->sort_column == column_index;
        const float title_width = std::max(0.0F, width - 10.0F - (sorted ? 22.0F : 12.0F));
        add_text_elided(ctx,
                        {cell.x + 10.0F, cell.y + 8.0F},
                        column.title,
                        title_width,
                        muted_text,
                        header_font);
        if (impl_->sort_column && *impl_->sort_column == column_index) {
            const float arrow_x = cell.right() - 18.0F;
            const float arrow_y = cell.y + 11.0F;
            if (impl_->sort_direction == DataTableSortDirection::Ascending) {
                ctx.add_color_rect({arrow_x + 4.0F, arrow_y, 2.0F, 2.0F}, muted_text);
                ctx.add_color_rect({arrow_x + 2.0F, arrow_y + 2.0F, 6.0F, 2.0F}, muted_text);
                ctx.add_color_rect({arrow_x, arrow_y + 4.0F, 10.0F, 2.0F}, muted_text);
            } else {
                ctx.add_color_rect({arrow_x, arrow_y, 10.0F, 2.0F}, muted_text);
                ctx.add_color_rect({arrow_x + 2.0F, arrow_y + 2.0F, 6.0F, 2.0F}, muted_text);
                ctx.add_color_rect({arrow_x + 4.0F, arrow_y + 4.0F, 2.0F, 2.0F}, muted_text);
            }
        }
        ctx.add_color_rect({cell.right() - 1.0F, cell.y, 1.0F, inner.height}, separator);
        x += width;
    }
    ctx.pop_container();

    if (impl_->model && impl_->display_model && rows.height > 0.0F) {
        ctx.push_rounded_clip(rows, 0.0F);
        const auto total_rows = impl_->display_model->row_count();
        const auto first_row = static_cast<std::size_t>(impl_->scroll_offset / impl_->row_height);
        float y = rows.y - std::fmod(impl_->scroll_offset, impl_->row_height);
        for (std::size_t view_row = first_row; view_row < total_rows && y < rows.bottom();
             ++view_row) {
            if (y + impl_->row_height <= rows.y) {
                y += impl_->row_height;
                continue;
            }

            const auto source_row = source_row_for_view_row(view_row);
            const bool selected = impl_->selection && impl_->selection->is_selected(source_row);
            const bool current = impl_->selection && impl_->selection->current_row() == source_row;
            if (selected) {
                ctx.add_color_rect({rows.x, y, rows.width, impl_->row_height},
                                   Color{selected_bg.r, selected_bg.g, selected_bg.b, 0.8F});
            }
            if (current) {
                ctx.add_border(
                    {rows.x + 2.0F, y + 2.0F, rows.width - 4.0F, impl_->row_height - 4.0F},
                    Color{focus_ring.r, focus_ring.g, focus_ring.b, 0.9F},
                    1.5F,
                    5.0F);
            }

            float cell_x = rows.x - impl_->horizontal_scroll_offset;
            for (std::size_t column_index = 0; column_index < impl_->columns.size();
                 ++column_index) {
                const auto& column = impl_->columns[column_index];
                const float width = column_widths[column_index];
                const auto text = cell_text(column, *impl_->model, source_row);
                // Keep a trailing gap to the next column and elide overflow.
                add_text_elided(ctx,
                                {cell_x + 10.0F, y + 7.0F},
                                text,
                                std::max(0.0F, width - 20.0F),
                                selected ? selected_text : text_color,
                                cell_font);
                cell_x += width;
            }
            ctx.add_color_rect({rows.x, y + impl_->row_height - 1.0F, rows.width, 1.0F}, separator);
            y += impl_->row_height;
        }
        ctx.pop_container();
    }

    if (show_h_scrollbar) {
        // Overlay mode floats a translucent thumb with no persistent track.
        const bool overlay = theme_string("scrollbar-mode", "persistent") == "overlay";
        const float track_height = 8.0F;
        const float track_y = inner.bottom() - track_height - 3.0F;
        const float track_x = inner.x + 8.0F;
        const float track_width = std::max(0.0F, inner.width - 16.0F);
        if (!overlay) {
            ctx.add_rounded_rect({track_x, track_y, track_width, track_height},
                                 scrollbar_track,
                                 track_height * 0.5F);
        }
        const float content_width = total_column_width(impl_->columns);
        const float thumb_width =
            std::max(32.0F, (inner.width / std::max(inner.width, content_width)) * track_width);
        const float max_offset = std::max(1.0F, content_width - inner.width);
        const float thumb_x =
            track_x + (impl_->horizontal_scroll_offset / max_offset) * (track_width - thumb_width);
        const auto thumb_color =
            overlay ? Color{scrollbar_thumb.r, scrollbar_thumb.g, scrollbar_thumb.b, 0.55F}
                    : scrollbar_thumb;
        ctx.add_rounded_rect({thumb_x, track_y + 2.0F, thumb_width, track_height - 4.0F},
                             thumb_color,
                             (track_height - 4.0F) * 0.5F);
    }

    ctx.pop_container();
    if (is_editing()) {
        Widget::snapshot(ctx);
        if (!impl_->error.empty()) {
            const auto cell = impl_->editor->allocation();
            ctx.add_border(cell, focus_ring, 2, 3);
            // Keep the error inside the table's damage bounds.
            ctx.add_color_rect(header, header_bg);
            add_text_elided(ctx,
                            {header.x + 6, header.y + 6},
                            impl_->error,
                            std::max(0.0F, header.width - 12),
                            text_color,
                            header_font);
        }
    }
}

void DataTable::reconnect_model() {
    impl_->model_reset.disconnect();
    impl_->display_changed.disconnect();
    impl_->source_rows = {};
    impl_->source_changed.disconnect();

    // Track source identity before the sort adapter publishes its new mapping.
    // A display reset alone says nothing about whether the draft is still valid.
    if (impl_->model) {
        impl_->source_rows.connect(*impl_->model, [this](detail::RowChange change) {
            if (impl_->pending_reveal) {
                const auto row = change(*impl_->pending_reveal);
                impl_->pending_reveal = row == detail::NoRow ? std::nullopt : std::optional{row};
            }
            if (impl_->editing) {
                const auto row = change(*impl_->editing);
                if (row == detail::NoRow) {
                    cancel_edit();
                } else {
                    impl_->editing = row;
                }
            }
        });
        impl_->source_changed = ScopedConnection(
            impl_->model->on_data_changed().connect([this](std::size_t first, std::size_t last) {
                if (!impl_->committing && impl_->editing && *impl_->editing >= first &&
                    *impl_->editing <= last) {
                    cancel_edit();
                }
            }));
    }
    impl_->display_model->set_source_model(impl_->model);
    impl_->display_row_count = impl_->display_model->row_count();

    auto refresh = [this] {
        place_editor();
        clamp_scroll_offset(
            impl_->scroll_offset,
            impl_->display_model.get(),
            impl_->row_height,
            table_rows_viewport_rect(*this, impl_->header_height, impl_->columns).height);
        sync_accessible_summary();
        const auto row_count = impl_->display_model->row_count();
        if (impl_->display_row_count != row_count) {
            impl_->display_row_count = row_count;
            queue_layout();
        }
        queue_redraw();
    };
    impl_->display_changed = ScopedConnection(impl_->display_model->on_data_changed().connect(
        [this](std::size_t first, std::size_t last) {
            // Sorted updates arrive as resets and still reposition the editor.
            sync_accessible_summary();
            const auto viewport =
                table_rows_viewport_rect(*this, impl_->header_height, impl_->columns);
            queue_redraw(detail::row_damage(
                allocation(), viewport, impl_->scroll_offset, impl_->row_height, first, last));
        }));
    impl_->model_reset =
        ScopedConnection(impl_->display_model->on_model_reset().connect(std::move(refresh)));
}

void DataTable::rebuild_sort() {
    if (!impl_->display_model) {
        return;
    }

    if (!impl_->sort_column || impl_->sort_direction == DataTableSortDirection::None ||
        *impl_->sort_column >= impl_->columns.size()) {
        impl_->display_model->set_less({});
        return;
    }

    const auto column_index = *impl_->sort_column;
    const auto direction = impl_->sort_direction == DataTableSortDirection::Ascending
                               ? ListModelSortDirection::Ascending
                               : ListModelSortDirection::Descending;
    if (auto less = impl_->columns[column_index].less) {
        impl_->display_model->set_less(
            [less = std::move(less),
             direction](const AbstractListModel& model, std::size_t a, std::size_t b) {
                return direction == ListModelSortDirection::Ascending ? less(model, a, b)
                                                                      : less(model, b, a);
            });
        return;
    }
    impl_->display_model->set_sort_key(
        [this, column_index](const AbstractListModel& model, std::size_t row) {
            return cell_text(impl_->columns[column_index], model, row);
        },
        direction);
}

void DataTable::queue_selection_redraw() {
    sync_accessible_summary();
    queue_redraw();
}

void DataTable::sync_accessible_summary() {
    auto& accessible = ensure_accessible();
    accessible.set_description(
        table_accessible_description(impl_->model.get(), impl_->columns, impl_->selection.get()));
    const auto current = detail::current_row(impl_->selection.get());
    if (impl_->model && current != detail::NoRow && current < impl_->model->row_count()) {
        std::ostringstream value;
        value << "Row " << (current + 1);
        for (const auto& column : impl_->columns) {
            value << ", " << column.title << ": " << cell_text(column, *impl_->model, current);
        }
        accessible.set_value(value.str());
    } else {
        accessible.set_value({});
    }
}

std::size_t DataTable::source_row_for_view_row(std::size_t view_row) const {
    if (!impl_->display_model) {
        return view_row;
    }
    return impl_->display_model->map_to_source(view_row);
}

std::optional<std::size_t> DataTable::view_row_for_source_row(std::size_t source_row) const {
    if (!impl_->display_model) {
        return source_row;
    }
    return impl_->display_model->map_from_source(source_row);
}

} // namespace nk
