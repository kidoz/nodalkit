/// Built-in controls in a filterable list and a preferences page.
#include <array>
#include <chrono>
#include <nk/layout/wrap_layout.h>
#include <nk/model/list_model_adapters.h>
#include <nk/platform/application.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/widgets/box.h>
#include <nk/widgets/color_picker.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/date_picker.h>
#include <nk/widgets/file_picker.h>
#include <nk/widgets/filter_chip.h>
#include <nk/widgets/form_field.h>
#include <nk/widgets/label.h>
#include <nk/widgets/range_slider.h>
#include <nk/widgets/shortcut_recorder.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/time_picker.h>
#include <string>

int main(int argc, char** argv) {
    nk::Application app(argc, argv);
    nk::Window window({.title = "Desktop controls", .width = 760, .height = 540});
    auto tabs = nk::TabBar::create();
    tabs->append_tab("Library");
    tabs->append_tab("Preferences");
    auto library = nk::Box::create(nk::Orientation::Vertical, 12);
    library->set_padding(nk::Insets::uniform(18));
    auto people = nk::ComboBox::create();
    people->set_searchable(true);
    people->set_items({"All owners", "Alex", "Blair", "Casey", "Dana"});
    people->set_selected_index(0);
    people->ensure_accessible().set_name("Owner");
    library->append(people);
    auto filters = nk::WrapBox::create(12, 6);
    auto all = nk::CheckBox::create("All states");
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
              [model, people](const auto&, std::size_t row) {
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
    library->append(table);
    library->append(nk::Label::create("Drag column dividers to resize. Drag tabs to reorder."));
    tabs->set_tab_page(0, library);
    bool syncing = false;
    auto refresh = [&] {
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
        syncing = false;
    };
    (void)all->on_check_state_changed().connect([&](nk::CheckState state) {
        if (syncing) {
            return;
        }
        syncing = true;
        for (auto& chip : chips) {
            chip->set_checked(state == nk::CheckState::Checked);
        }
        syncing = false;
        refresh();
    });
    for (auto& chip : chips) {
        (void)chip->on_toggled().connect([&](bool) { refresh(); });
    }
    (void)interval->on_values_changed().connect([&](double, double) { refresh(); });
    (void)people->on_selection_changed().connect([&](int) { refresh(); });
    auto settings = nk::Box::create(nk::Orientation::Vertical, 10);
    settings->set_padding(nk::Insets::uniform(18));
    auto title = nk::TextField::create();
    title->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    title->set_placeholder("Collection name");
    auto name = nk::FormField::create("collection", title, [](std::string_view text) {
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
    auto reminder = nk::WrapBox::create();
    reminder->append(nk::DatePicker::create());
    reminder->append(nk::TimePicker::create(true));
    settings->append(reminder);
    settings->append(nk::Label::create("Highlight color and keyboard shortcut"));
    auto row = nk::WrapBox::create();
    auto color = nk::ColorPicker::create(nk::Color::from_rgb(44, 100, 200));
    row->append(color);
    row->append(nk::ShortcutRecorder::create());
    settings->append(row);
    auto check = nk::Button::create("Validate");
    (void)check->on_clicked().connect([name] { nk::FormField::validate_all(std::array{name}); });
    settings->append(check);
    tabs->set_tab_page(1, settings);
    window.set_child(tabs);
    window.present();
    if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") {
        (void)app.event_loop().set_interval(
            std::chrono::milliseconds(180), [&, stage = 0]() mutable {
                constexpr std::array paths{
                    "library.ppm", "choices.ppm", "preferences.ppm", "colors.ppm", "dates.ppm"};
                if (!window.inspector().save_debug_screenshot_ppm_file(paths.at(stage))) {
                    app.quit(1);
                    return;
                }
                auto press = [&](nk::KeyCode k) {
                    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = k});
                };
                switch (stage++) {
                case 0:
                    people->grab_focus();
                    press(nk::KeyCode::Return);
                    window.dispatch_text_input_event(
                        {.type = nk::TextInputEvent::Type::Commit, .text = "al"});
                    break;
                case 1:
                    press(nk::KeyCode::Escape);
                    tabs->set_selected_index(1);
                    name->validate();
                    break;
                case 2:
                    color->grab_focus();
                    press(nk::KeyCode::Return);
                    break;
                case 3:
                    press(nk::KeyCode::Escape);
                    reminder->children()[0]->grab_focus();
                    press(nk::KeyCode::Return);
                    break;
                default:
                    app.quit();
                }
            });
    }
    return app.run();
}
