#include "desktop_gallery.h"

#include <array>
#include <nk/layout/breakpoint.h>
#include <nk/layout/wrap_layout.h>
#include <nk/model/list_model_adapters.h>
#include <nk/model/selection_model.h>
#include <nk/widgets/box.h>
#include <nk/widgets/color_picker.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/date_picker.h>
#include <nk/widgets/file_picker.h>
#include <nk/widgets/filter_chip.h>
#include <nk/widgets/form_field.h>
#include <nk/widgets/label.h>
#include <nk/widgets/property_grid.h>
#include <nk/widgets/range_slider.h>
#include <nk/widgets/shortcut_recorder.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/time_picker.h>
#include <string>
#include <unordered_map>

DesktopGallery::DesktopGallery() {
    tabs = nk::TabBar::create();
    tabs->append_tab("Library");
    tabs->append_tab("Preferences");
    tabs->append_tab("Workspace");
    auto library = nk::Box::create(nk::Orientation::Vertical, 12);
    library->set_padding(nk::Insets::uniform(18));
    people = nk::ComboBox::create();
    people->set_searchable(true);
    people->set_items({"All owners", "Alex", "Blair", "Casey", "Dana"});
    people->set_selected_index(0);
    people->ensure_accessible().set_name("Owner");
    auto owner = nk::Box::create(nk::Orientation::Horizontal, 8);
    owner->append(nk::Label::create("Owner"));
    owner->append(people);
    library->append(owner);
    auto filters = nk::WrapBox::create(12, 6);
    all_states = nk::CheckBox::create("All states");
    auto all = all_states;
    filters->append(all);
    std::array chips{nk::FilterChip::create("Ready"),
                     nk::FilterChip::create("Draft"),
                     nk::FilterChip::create("Archived")};
    for (auto& chip : chips) {
        chip->set_checked(true);
        filters->append(chip);
    }
    all->set_checked(true);
    library->append(filters);
    auto interval = nk::RangeSlider::create(0, 100);
    auto bounds = nk::Label::create("Size  0 - 100 MB");
    library->append(bounds);
    interval->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    library->append(interval);
    auto table = nk::DataTable::create();
    table->ensure_accessible().set_name("Library documents");
    table->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    table->set_vertical_stretch(1);
    table->set_vertical_size_policy(nk::SizePolicy::Expanding);
    auto source = std::make_shared<nk::StringListModel>(std::vector<std::string>{"Field notes",
                                                                                 "Cover design",
                                                                                 "Archive",
                                                                                 "Draft manuscript",
                                                                                 "Bookmarks",
                                                                                 "Illustrations"});
    constexpr std::array sizes{9, 27, 100, 14, 2, 68};
    auto model = std::make_shared<nk::FilterListModel>(source);
    table->set_model(model);
    table->set_columns(
        {{.id = "name", .title = "Document", .width = 190, .expand = 1},
         {.id = "owner",
          .title = "Owner",
          .text =
              [model, people = people](const auto&, std::size_t row) {
                  return std::string(people->item(1 + model->map_to_source(row) % 4));
              }},
         {.id = "state",
          .title = "State",
          .text =
              [model, chips](const auto&, std::size_t row) {
                  return std::string(chips[model->map_to_source(row) % 3]->label());
              }},
         {.id = "size",
          .title = "Size",
          .text =
              [model, sizes](const auto&, std::size_t row) {
                  return std::to_string(sizes[model->map_to_source(row)]) + " MB";
              },
          .less =
              [model, sizes](const auto&, std::size_t a, std::size_t b) {
                  return sizes[model->map_to_source(a)] < sizes[model->map_to_source(b)];
              }}});
    auto results = nk::WrapBox::create(10, 6);
    result_count = nk::Label::create();
    result_count->ensure_accessible().set_role(nk::AccessibleRole::Status);
    result_count->set_wrapping(true);
    results->append(result_count);
    reset_filters = nk::Button::create("Clear filters");
    results->append(reset_filters);
    library->append(results);
    library->append(table);
    library->append(nk::Label::create("Drag column dividers to resize. Drag tabs to reorder."));
    tabs->set_tab_page(0, library);
    refresh = [this, all, chips, interval, bounds, model, sizes] {
        if (syncing) {
            return;
        }
        syncing = true;
        const int checked = static_cast<int>(chips[0]->is_checked()) +
                            static_cast<int>(chips[1]->is_checked()) +
                            static_cast<int>(chips[2]->is_checked());
        all->set_check_state(checked == 3   ? nk::CheckState::Checked
                             : checked == 0 ? nk::CheckState::Unchecked
                                            : nk::CheckState::Mixed);
        bounds->set_text("Size  " + std::to_string(static_cast<int>(interval->lower())) + " - " +
                         std::to_string(static_cast<int>(interval->upper())) + " MB");
        model->set_filter(
            [active =
                 std::array{chips[0]->is_checked(), chips[1]->is_checked(), chips[2]->is_checked()},
             owner = people->selected_index(),
             low = interval->lower(),
             high = interval->upper(),
             sizes](const auto&, std::size_t row) {
                return active[row % 3] && (owner == 0 || owner == 1 + static_cast<int>(row % 4)) &&
                       sizes[row] >= low && sizes[row] <= high;
            });
        const auto count = model->row_count();
        const bool no_states = checked == 0;
        result_count->set_text(count       ? std::to_string(count) +
                                                 (count == 1 ? " document" : " documents")
                               : no_states ? "Select at least one state to see documents."
                                           : "No documents match these filters.");
        reset_filters->set_label(no_states ? "Show all states" : "Clear filters");
        reset_filters->set_visible(count == 0);
        syncing = false;
    };
    connections.emplace_back(reset_filters->on_clicked().connect([this, all, chips, interval] {
        const bool restore_states = all->check_state() == nk::CheckState::Unchecked;
        syncing = true;
        for (const auto& chip : chips) {
            chip->set_checked(true);
        }
        if (!restore_states) {
            people->set_selected_index(0);
            interval->set_values(0, 100);
        }
        syncing = false;
        refresh();
        all->grab_focus();
    }));
    connections.emplace_back(
        all->on_check_state_changed().connect([this, chips](nk::CheckState state) {
            if (syncing) {
                return;
            }
            syncing = true;
            for (auto& chip : chips) {
                chip->set_checked(state == nk::CheckState::Checked);
            }
            syncing = false;
            refresh();
        }));
    for (auto& chip : chips) {
        connections.emplace_back(chip->on_toggled().connect([this](bool) { refresh(); }));
    }
    connections.emplace_back(
        interval->on_values_changed().connect([this](double, double) { refresh(); }));
    connections.emplace_back(people->on_selection_changed().connect([this](int) { refresh(); }));
    refresh();
    auto settings = nk::Box::create(nk::Orientation::Vertical, 10);
    settings->set_padding(nk::Insets::uniform(18));
    auto title = nk::TextField::create();
    title->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    title->set_placeholder("Collection name");
    name = nk::FormField::create("collection", title, [](std::string_view text) {
        return text.find_first_not_of(" ") == std::string_view::npos ? "Enter a collection name."
                                                                     : "";
    });
    settings->append(nk::Label::create("Collection"));
    name->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    settings->append(name);
    auto file = nk::FilePicker::create();
    file->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    settings->append(file);
    settings->append(nk::Label::create("Reminder date and time"));
    reminder = nk::WrapBox::create();
    reminder->append(nk::DatePicker::create());
    reminder->append(nk::TimePicker::create(true));
    settings->append(reminder);
    settings->append(nk::Label::create("Highlight color and keyboard shortcut"));
    auto row = nk::WrapBox::create();
    color = nk::ColorPicker::create(nk::Color::from_rgb(44, 100, 200));
    row->append(color);
    row->append(nk::ShortcutRecorder::create());
    settings->append(row);
    auto check = nk::Button::create("Validate");
    (void)check->on_clicked().connect(
        [name = name] { nk::FormField::validate_all(std::array{name}); });
    settings->append(check);
    tabs->set_tab_page(1, settings);

    auto workspace = nk::Box::create(nk::Orientation::Vertical, 10);
    workspace->set_padding(nk::Insets::uniform(12));
    search = nk::AutoCompleteBox::create("Find a document");
    search->ensure_accessible().set_name("Find a document");
    search->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    workspace->append(search);
    auto hint = nk::Label::create("Double-click or press F2 to edit.");
    hint->set_wrapping(true);
    workspace->append(hint);
    documents = nk::DataTable::create();
    documents->ensure_accessible().set_name("Workspace documents");
    documents->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    documents->set_vertical_size_policy(nk::SizePolicy::Expanding);
    documents->set_vertical_stretch(1);
    auto titles = std::make_shared<nk::StringListModel>(std::vector<std::string>{
        "Design notes", "Design review", "Draft report", "Press release", "Project plan"});
    documents->set_model(titles);
    documents->set_row_height(32);
    documents->set_selection_model(std::make_shared<nk::SelectionModel>());
    documents->set_columns(
        {{.id = "title",
          .title = "Document",
          .expand = 1,
          .commit = [](nk::AbstractListModel& model, std::size_t row, std::string_view text) {
              if (text.find_first_not_of(" ") == std::string_view::npos) {
                  return "Enter a title.";
              }
              static_cast<nk::StringListModel&>(model).set_item(row, std::string(text));
              return "";
          }}});
    // Source rows are stable in this rename-only model. Disambiguate duplicate titles
    // in the suggestions while keeping the original document names intact.
    auto rows = std::make_shared<std::unordered_map<std::string, std::size_t>>();
    refresh_titles = [this, titles, rows] {
        nk::AutoCompleteBox::Items items;
        rows->clear();
        for (std::size_t i = 0; i < titles->row_count(); ++i) {
            std::string label(titles->at(i));
            while (rows->contains(label)) {
                label += " (" + std::to_string(i + 1) + ")";
            }
            rows->emplace(label, i);
            items.push_back(std::move(label));
        }
        search->set_items(std::move(items));
    };
    refresh_titles();
    connections.emplace_back(
        titles->on_data_changed().connect([this](auto, auto) { refresh_titles(); }));
    connections.emplace_back(
        search->on_suggestion_accepted().connect([rows, documents = documents](std::string text) {
            const auto match = rows->find(text);
            if (match == rows->end()) {
                return;
            }
            const auto row = match->second;
            documents->selection_model()->set_current_row(row);
            documents->selection_model()->select(row);
            documents->reveal_row(row);
            documents->grab_focus();
        }));
    workspace->append(documents);
    auto properties = nk::PropertyGrid::create();
    properties->add_property({"name", "Name", std::string("Library"), "Collection"});
    properties->add_property({"sync", "Sync", true, "Collection"});
    properties->add_property(
        {"mode", "Access", std::string("Team"), "Collection", {"Team", "Private"}});
    properties->add_property({"height", "Row height", 32.0, "Table", {}, 26, 56, 2});
    connections.emplace_back(properties->on_changed().connect(
        [documents = documents](const std::string& key, const nk::PropertyValue& value) {
            if (key == "height") {
                documents->set_row_height(static_cast<float>(std::get<double>(value)));
            }
        }));
    dock = nk::DockPanel::create("Inspector", workspace, properties);
    dock->set_tool_fraction(.54F);
    auto responsive = nk::BreakpointBin::create();
    responsive->set_child(dock);
    nk::BreakpointCondition condition;
    condition.max_width = 700.0F;
    auto compact = nk::Breakpoint::create(condition);
    responsive->add_breakpoint(compact);
    connections.emplace_back(compact->on_active_changed().connect([dock = dock](bool narrow) {
        if (narrow && dock->placement() == nk::DockPlacement::Right) {
            dock->set_placement(nk::DockPlacement::Bottom);
        }
        if (!narrow && dock->placement() == nk::DockPlacement::Bottom) {
            dock->set_placement(nk::DockPlacement::Right);
        }
    }));
    tabs->set_tab_page(2, responsive);
}
