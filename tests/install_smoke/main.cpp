// Install-smoke test: verifies that the installed NodalKit SDK exports a
// usable public API surface across every module listed in the README
// architecture table. This test is intentionally headless — it must not
// construct an Application or a Window, so it can run on any host without
// a display.
//
// The goal is not runtime correctness: the individual test suites under
// tests/ cover that. The goal is to prove that every public header is
// reachable through pkg-config and that every public type links against
// the installed libNodalKit.

#include <chrono>
#include <cstdio>
#include <nk/actions/action.h>
#include <nk/actions/shortcut.h>
#include <nk/foundation/logging.h>
#include <nk/foundation/property.h>
#include <nk/foundation/result.h>
#include <nk/foundation/signal.h>
#include <nk/foundation/types.h>
#include <nk/l10n/message_catalog.h>
#include <nk/layout/box_layout.h>
#include <nk/layout/grid_layout.h>
#include <nk/layout/stack_layout.h>
#include <nk/layout/wrap_layout.h>
#include <nk/model/abstract_list_model.h>
#include <nk/model/list_model_adapters.h>
#include <nk/model/selection_model.h>
#include <nk/model/tree_model.h>
#include <nk/model/undo_stack.h>
#include <nk/platform/events.h>
#include <nk/render/image_node.h>
#include <nk/render/renderer.h>
#include <nk/render/snapshot_context.h>
#include <nk/runtime/event_loop.h>
#include <nk/style/theme.h>
#include <nk/widgets/auto_complete_box.h>
#include <nk/widgets/box.h>
#include <nk/widgets/breadcrumb_bar.h>
#include <nk/widgets/button.h>
#include <nk/widgets/canvas_widget.h>
#include <nk/widgets/chart_view.h>
#include <nk/widgets/code_editor.h>
#include <nk/widgets/color_picker.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/command_palette.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/date_picker.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/dock_manager.h>
#include <nk/widgets/dock_panel.h>
#include <nk/widgets/file_browser.h>
#include <nk/widgets/file_picker.h>
#include <nk/widgets/filter_chip.h>
#include <nk/widgets/form_field.h>
#include <nk/widgets/grid_view.h>
#include <nk/widgets/image_view.h>
#include <nk/widgets/label.h>
#include <nk/widgets/list_view.h>
#include <nk/widgets/menu_bar.h>
#include <nk/widgets/notification_center.h>
#include <nk/widgets/property_grid.h>
#include <nk/widgets/range_slider.h>
#include <nk/widgets/rich_text_editor.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/search_field.h>
#include <nk/widgets/segmented_control.h>
#include <nk/widgets/shortcut_recorder.h>
#include <nk/widgets/status_bar.h>
#include <nk/widgets/text_area.h>
#include <nk/widgets/text_field.h>
#include <nk/widgets/time_picker.h>
#include <nk/widgets/tree_table.h>
#include <nk/widgets/tree_view.h>
#include <nk/widgets/wizard.h>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "install_smoke: FAIL: %s\n", what);
        ++failures;
    }
}

void check_foundation() {
    nk::Signal<int> signal;
    int observed = 0;
    auto conn = signal.connect([&observed](int v) { observed = v; });
    signal.emit(42);
    check(conn.connected(), "Signal connection stays live");
    check(observed == 42, "Signal delivers value");

    nk::Property<int> prop{7};
    int last = 0;
    auto prop_conn = prop.on_changed().connect([&last](const int& v) { last = v; });
    prop.set(11);
    check(prop.get() == 11, "Property stores new value");
    check(last == 11, "Property fires on_changed");
    check(prop_conn.connected(), "Property connection stays live");

    nk::Result<int, std::string> ok{5};
    check(ok.has_value() && ok.value() == 5, "Result success path");
    nk::Result<int, std::string> bad{nk::Unexpected<std::string>{"nope"}};
    check(!bad.has_value() && bad.error() == "nope", "Result error path");

    NK_LOG_INFO("install_smoke", "foundation OK");
}

void check_layout() {
    check(nk::renderer_backend_name(nk::RendererBackend::D3D12) == "d3d12", "D3D12 backend name");
#if defined(_WIN32)
    auto directx11 = nk::create_renderer(nk::RendererBackend::D3D11);
    auto directx12 = nk::create_renderer(nk::RendererBackend::D3D12);
    check(directx11 && directx12, "installed DirectX renderer factories");
#endif
    const uint32_t pixel = 0xFF000000;
    nk::ImageNode image({0, 0, 1, 1}, &pixel, 1, 1);
    image.set_content_revision(7);
    check(image.content_revision() == 7, "Image content revision");
    nk::SnapshotContext snapshot;
    snapshot.add_image({0, 0, 1, 1}, &pixel, 1, 1, nk::ScaleMode::NearestNeighbor, 7);
    check(snapshot.take_root() != nullptr, "Streaming image snapshot");

    auto box = nk::Box::create(nk::Orientation::Horizontal, 8.0F);
    auto nested = nk::Box::create();
    box->append(nested);
    check(box->children().size() == 1 && nested->parent() == box.get(), "Box child ownership");
    box->set_orientation(nk::Orientation::Vertical);
    box->set_homogeneous(true);
    check(box->orientation() == nk::Orientation::Vertical && box->homogeneous(),
          "Box layout setters");
    check(box->spacing() == 8.0F, "Box spacing roundtrip");
    box->clear();
    check(nested->parent() == nullptr, "Box detaches retained children");
    nk::BoxLayout vertical{nk::Orientation::Vertical};
    vertical.set_spacing(4.0F);
    vertical.set_homogeneous(true);
    check(vertical.spacing() == 4.0F, "BoxLayout spacing roundtrip");
    check(vertical.homogeneous(), "BoxLayout homogeneous flag");

    nk::BoxLayout horizontal{nk::Orientation::Horizontal};
    check(horizontal.spacing() == 0.0F, "BoxLayout default spacing");

    nk::GridLayout grid;
    grid.set_row_spacing(2.0F);
    grid.set_column_spacing(3.0F);
    check(grid.row_spacing() == 2.0F, "GridLayout row spacing roundtrip");
    check(grid.column_spacing() == 3.0F, "GridLayout column spacing roundtrip");

    nk::StackLayout stack;
    (void)stack;
}

void check_model() {
    nk::StringListModel model{std::vector<std::string>{"alpha", "beta", "gamma"}};
    check(model.row_count() == 3, "StringListModel row count");
    check(model.display_text(1) == "beta", "StringListModel display text");
    model.append("delta");
    check(model.row_count() == 4, "StringListModel append");

    auto source =
        std::make_shared<nk::StringListModel>(std::vector<std::string>{"gamma", "alpha", "beta"});
    nk::FilterListModel filtered{source, [](const nk::AbstractListModel& m, std::size_t row) {
                                     return m.display_text(row).starts_with('a');
                                 }};
    check(filtered.row_count() == 1, "FilterListModel row count");
    check(filtered.display_text(0) == "alpha", "FilterListModel display text");

    nk::SortListModel sorted{source,
                             [](const nk::AbstractListModel& m, std::size_t lhs, std::size_t rhs) {
                                 return m.display_text(lhs) < m.display_text(rhs);
                             }};
    check(sorted.row_count() == 3, "SortListModel row count");
    check(sorted.display_text(0) == "alpha", "SortListModel display text");
    std::size_t key_calls = 0;
    sorted.set_sort_key(
        [&](const nk::AbstractListModel& m, std::size_t row) {
            ++key_calls;
            return m.display_text(row);
        },
        nk::ListModelSortDirection::Descending);
    check(sorted.has_sort_key() && !sorted.has_less(), "SortListModel key sorting mode");
    check(key_calls == 3 && sorted.display_text(0) == "gamma", "SortListModel cached keys");

    nk::SelectionModel single{nk::SelectionMode::Single};
    single.select(2);
    check(single.is_selected(2), "SelectionModel single select");
    single.select(5);
    check(single.is_selected(5) && !single.is_selected(2),
          "SelectionModel single mode replaces prior selection");

    nk::SelectionModel multi{nk::SelectionMode::Multiple};
    multi.select(0);
    multi.select(2);
    check(multi.is_selected(0) && multi.is_selected(2), "SelectionModel multi select");
    multi.toggle(0);
    check(!multi.is_selected(0) && multi.is_selected(2), "SelectionModel toggle deselect");
    multi.clear();
    check(!multi.is_selected(2), "SelectionModel clear");

    nk::TreeModel tree;
    const auto root = tree.add_root("Project");
    const auto child = tree.append_child(root, "main.cpp");
    check(tree.visible_row_count() == 2, "TreeModel visible rows");
    tree.set_expanded(root, false);
    check(tree.visible_row_count() == 1, "TreeModel collapse");
    tree.set_expanded(root, true);
    check(tree.visible_node_at(1) == child, "TreeModel visible node mapping");
}

void check_actions() {
    auto action = std::make_shared<nk::Action>("app.quit");
    int activations = 0;
    auto conn = action->on_activated().connect([&activations] { ++activations; });
    action->activate();
    check(activations == 1, "Action fires on_activated");
    check(action->is_enabled(), "Action enabled by default");
    action->set_enabled(false);
    action->activate();
    check(activations == 1, "Disabled Action does not fire");
    check(conn.connected(), "Action connection stays live");

    nk::ActionGroup group;
    group.add(action);
    check(group.lookup("app.quit") == action.get(), "ActionGroup lookup by name");
    check(group.find("app.quit") == action, "ActionGroup shared lookup");
    int changes = 0;
    auto changed = group.on_changed().connect([&](std::string_view) { ++changes; });
    action->set_enabled(true);
    action->set_checkable(true);
    auto button = nk::Button::create("Quit");
    button->set_action(action);
    group.activate("app.quit");
    check(action->is_checkable() && action->is_checked() &&
              nk::has_flag(button->state_flags(), nk::StateFlags::Checked),
          "Shared checkable action updates a bound button");
    check(changes == 3 && changed.connected(), "ActionGroup observes effective state changes");
    action->set_checked(false);
    check(!nk::has_flag(button->state_flags(), nk::StateFlags::Checked),
          "Action checked setter synchronizes the button");
    group.remove("app.quit");
    check(!group.find("app.quit"), "ActionGroup removal");

    auto shared_group = std::make_shared<nk::ActionGroup>();
    shared_group->add(action);
    auto palette = nk::CommandPalette::create();
    palette->set_commands({{.id = "app.quit", .title = "Quit", .subtitle = {}, .category = {}}});
    palette->set_action_group(shared_group);
    auto menu = nk::MenuBar::create();
    menu->set_action_group(shared_group);
    action->set_enabled(false);
    check(button->action() == action.get() && menu->action_group() == shared_group.get() &&
              palette->action_group() == shared_group.get() &&
              !palette->commands().front().enabled && !button->is_sensitive(),
          "Installed control bindings share action state");

    nk::Shortcut shortcut{.key_code = 83, .modifiers = nk::Modifiers::Ctrl};
    check(shortcut.key_code == 83, "Shortcut aggregate init");
    nk::ShortcutBinding binding{.shortcut = shortcut, .action_name = "app.quit"};
    check(binding.action_name == "app.quit", "ShortcutBinding aggregate init");
}

void check_style() {
    auto theme = nk::Theme::make_light();
    check(theme != nullptr, "Theme::make_light returns a theme");
    theme->set_token("smoke-token", nk::StyleValue{std::string{"value"}});
    const auto* token = theme->token("smoke-token");
    check(token != nullptr, "Theme token is retrievable");

    auto dark = nk::Theme::make_dark();
    check(dark != nullptr, "Theme::make_dark returns a theme");
}

void check_widgets() {
    auto label = nk::Label::create("hello");
    check(label != nullptr && label->text() == "hello", "Label::create");

    auto button = nk::Button::create("click");
    check(button != nullptr && button->label() == "click", "Button::create");

    auto text_field = nk::TextField::create("seed");
    check(text_field != nullptr && text_field->text() == "seed", "TextField::create");

    auto search = nk::SearchField::create("Search records");
    search->set_text("query");
    nk::TextField& editor = *search;
    editor.select_all();
    check(search->placeholder() == "Search records" && editor.has_selection() &&
              editor.selection_end() == search->text().size(),
          "SearchField exposes the shared TextField editor through the installed SDK");
    int searches = 0;
    auto search_connection = search->on_search().connect([&](std::string_view query) {
        check(query == "query", "SearchField activation carries current text");
        ++searches;
    });
    editor.on_activate().emit();
    check(search_connection.connected() && searches == 1, "SearchField bridges activation once");

    auto area = nk::TextArea::create();
    area->allocate({0, 0, 160, 56});
    area->set_text("first\nlast");
    const auto caret = area->text_input_caret_rect();
    check(area->cursor_position() == area->text().size() && caret.x >= 8 && caret.right() <= 152 &&
              caret.y >= 8 && caret.bottom() <= 48,
          "TextArea exports caret queries and reveals the caret through the installed SDK");
    area->select_all();
    check(area->has_selection() && area->selection_start() == 0 &&
              area->selection_end() == area->text().size(),
          "TextArea exports selection queries through the installed SDK");
    const auto input_state = area->text_input_state();
    check(input_state && input_state->text == area->text() &&
              input_state->cursor == area->text().size() && input_state->anchor == 0 &&
              !input_state->composing,
          "TextArea exports committed surrounding text and selection through the installed SDK");
    area->set_text("cafe");
    check(area->handle_text_input_event({.type = nk::TextInputEvent::Type::Preedit,
                                         .text = "e",
                                         .replacement_range = nk::TextInputRange{3, 4}}) &&
              area->text_input_state()->composing &&
              area->handle_text_input_event(
                  {.type = nk::TextInputEvent::Type::Commit, .text = "\u00E9"}) &&
              area->text() == "caf\u00E9" && !area->text_input_state()->composing,
          "TextArea applies input-method replacement ranges through the installed SDK");
    area->set_editable(false);
    check(!area->text_input_state(), "Read-only TextArea does not request native text input");

    auto canvas = nk::CanvasWidget::create();
    check(canvas != nullptr, "CanvasWidget::create");

    auto scroll = nk::ScrollArea::create();
    check(scroll != nullptr, "ScrollArea::create");
    scroll->set_content(label);
    check(scroll->content() == label.get(), "ScrollArea holds content");

    auto list_view = nk::ListView::create();
    check(list_view != nullptr, "ListView::create");
    auto list_model =
        std::make_shared<nk::StringListModel>(std::vector<std::string>{"row-0", "row-1"});
    list_view->set_model(list_model);
    check(list_view->model() == list_model.get(), "ListView::set_model");

    auto table = nk::DataTable::create();
    check(table != nullptr, "DataTable::create");
    table->set_model(list_model);
    table->set_columns({nk::DataTableColumn{
        .id = "name",
        .title = "Name",
        .width = 120.0F,
        .sortable = true,
    }});
    table->sort_by_column(0, nk::DataTableSortDirection::Ascending);
    check(table->model() == list_model.get(), "DataTable::set_model");
    check(table->columns().size() == 1, "DataTable::set_columns");
    check(table->sort_column() == 0, "DataTable::sort_by_column");

    auto tree = std::make_shared<nk::TreeModel>();
    const auto root = tree->add_root("Project");
    (void)tree->append_child(root, "main.cpp");
    auto tree_view = nk::TreeView::create();
    check(tree_view != nullptr, "TreeView::create");
    tree_view->set_model(tree);
    check(tree_view->model() == tree.get(), "TreeView::set_model");

    auto grid_view = nk::GridView::create();
    check(grid_view != nullptr, "GridView::create");
    grid_view->set_model(list_model);
    grid_view->set_cell_width(84.0F);
    grid_view->set_cell_height(64.0F);
    grid_view->set_gap(6.0F);
    check(grid_view->model() == list_model.get(), "GridView::set_model");
    check(grid_view->cell_width() == 84.0F, "GridView::set_cell_width");
    check(grid_view->cell_height() == 64.0F, "GridView::set_cell_height");
    check(grid_view->gap() == 6.0F, "GridView::set_gap");

    auto palette = nk::CommandPalette::create();
    check(palette != nullptr, "CommandPalette::create");
    palette->set_commands({
        nk::CommandPaletteCommand{
            .id = "file.open", .title = "Open File", .subtitle = "", .category = ""},
        nk::CommandPaletteCommand{.id = "file.save",
                                  .title = "Save File",
                                  .subtitle = "",
                                  .category = "File",
                                  .enabled = false},
    });
    palette->set_query("open");
    check(palette->commands().size() == 2, "CommandPalette::set_commands");
    check(palette->query() == "open", "CommandPalette::set_query");
    check(palette->current_command().has_value(), "CommandPalette current command");
    palette->clear_query();
    check(palette->query().empty(), "CommandPalette::clear_query");

    auto dialog = nk::Dialog::create("Confirm", "Save changes?");
    check(dialog != nullptr, "Dialog::create");
    dialog->add_button("Cancel", nk::DialogResponse::Cancel);
    dialog->add_button("Save", nk::DialogResponse::Accept);
    dialog->set_default_response(nk::DialogResponse::Cancel);
    check(!dialog->is_presented(), "Dialog starts unpresented");

    {
        nk::UndoStack history;
        check(!history.can_undo(), "UndoStack");
        auto manager = nk::DockManager::create(nk::CodeEditor::create());
        check(manager->add_panel("files", "Files", nk::FileBrowser::create()),
              "DockManager::add_panel");
        auto steps = nk::Wizard::create();
        steps->add_step("Write", nk::RichTextEditor::create());
        check(steps->next(), "Wizard::next");
        auto chart = nk::ChartView::create();
        check(chart->set_points({{"A", 1}}), "ChartView::set_points");
        auto outline = nk::TreeTable::create(std::make_shared<nk::TreeModel>());
        check(outline->node_at(0) == nk::InvalidTreeNodeId, "TreeTable::node_at");
        auto crumbs = nk::BreadcrumbBar::create();
        crumbs->set_location("a/b");
        check(crumbs->depth() == 2, "BreadcrumbBar::set_location");
        auto notices = nk::NotificationCenter::create();
        notices->post("Ready", "Finished");
        check(notices->unread_count() == 1, "NotificationCenter::post");
    }
    auto suggestions = nk::AutoCompleteBox::create();
    suggestions->set_items({"North", "South"});
    auto inspector = nk::PropertyGrid::create();
    check(inspector->add_property({.key = "enabled", .title = "Enabled", .value = true}),
          "PropertyGrid::add_property");
    auto dock = nk::DockPanel::create("Details", suggestions, inspector);
    dock->set_placement(nk::DockPlacement::Left);
    check(dock->placement() == nk::DockPlacement::Left, "DockPanel::set_placement");
    check(!table->begin_edit(0, 0), "DataTable read-only column");
    auto wrap = nk::WrapBox::create();
    auto filter = nk::FilterChip::create("Ready");
    wrap->append(filter);
    filter->set_check_state(nk::CheckState::Mixed);
    check(filter->check_state() == nk::CheckState::Mixed, "FilterChip mixed state");
    check(nk::ShortcutRecorder::create() != nullptr, "ShortcutRecorder");
    check(nk::RangeSlider::create()->set_values(25, 75), "RangeSlider");
    check(nk::FilePicker::create()->path().empty(), "FilePicker");
    check(nk::DatePicker::create()->set_date(nk::Date{2028, 2, 29}), "DatePicker");
    check(nk::ColorPicker::create() != nullptr, "ColorPicker");
    check(nk::TimePicker::create()->set_time(23, 59), "TimePicker");
    auto validated = nk::FormField::create(
        "name", nk::TextField::create(), [](std::string_view) { return std::string{}; });
    check(validated->validate(), "FormField");
    auto combo = nk::ComboBox::create();
    combo->set_searchable(true);
    check(combo->is_searchable(), "ComboBox searchable");
    combo->set_searchable(false);
    check(combo != nullptr, "ComboBox::create");
    combo->set_items({"one", "two", "three"});
    check(combo->item_count() == 3, "ComboBox::set_items");
    combo->set_selected_index(1);
    check(combo->selected_index() == 1, "ComboBox selection roundtrip");

    auto image_view = nk::ImageView::create();
    check(image_view != nullptr, "ImageView::create");

    auto menu_bar = nk::MenuBar::create();
    check(menu_bar != nullptr, "MenuBar::create");

    auto status_bar = nk::StatusBar::create();
    check(status_bar != nullptr, "StatusBar::create");
    status_bar->set_segments({"Ready", "0 items"});
    check(status_bar->segment_count() == 2, "StatusBar::set_segments");

    auto segmented = nk::SegmentedControl::create();
    check(segmented != nullptr, "SegmentedControl::create");
    segmented->set_segments({"A", "B"});
    check(segmented->segment_count() == 2, "SegmentedControl::set_segments");
    check(segmented->selected_index() == 0, "SegmentedControl auto-selects first");
}

void check_l10n() {
    nk::MessageCatalog catalog;
    check(catalog.size() == 0 && !catalog.contains("hello"), "Empty MessageCatalog");
    check(catalog.translate("hello") == "hello", "MessageCatalog missing-message fallback");
    catalog.clear();
}

} // namespace

int main() {
    {
        nk::EventLoop loop;
        check(loop.poll_timeout(std::chrono::milliseconds(8)) == std::chrono::milliseconds(8),
              "Installed event loop exports native wait scheduling");
        loop.post([&loop] { loop.quit(loop.is_running() ? 7 : 1); });
        check(loop.run() == 7 && !loop.is_running(), "Consumer observes loop lifecycle");
    }
    check_foundation();
    check_layout();
    check_model();
    check_actions();
    check_style();
    check_widgets();
    check_l10n();

    if (failures != 0) {
        std::fprintf(stderr, "install_smoke: %d check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
