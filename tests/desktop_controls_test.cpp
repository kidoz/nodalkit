#include <array>
#include <catch2/catch_test_macros.hpp>
#include <nk/layout/wrap_layout.h>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/render_node.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/box.h>
#include <nk/widgets/check_box.h>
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
#include <nk/widgets/spin_button.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/time_picker.h>

namespace {
using namespace nk;

KeyEvent key(KeyCode code, Modifiers mods = Modifiers::None) {
    return {.type = KeyEvent::Type::Press, .key = code, .modifiers = mods};
}

TEST_CASE("Searchable choices use committed input and map duplicate display rows") {
    Window host({.title = "Choices", .width = 320, .height = 300});
    auto combo = ComboBox::create();
    combo->set_items({"Zero", "Blue sky", "Blue sky"});
    combo->set_selected_index(0);
    combo->set_searchable(true);
    int calls = 0;
    auto change = combo->on_selection_changed().connect([&](int) { ++calls; });
    (void)change;
    host.set_child(combo);
    combo->allocate({10, 10, 200, 36});
    combo->grab_focus();
    host.dispatch_key_event(key(KeyCode::Return));
    REQUIRE(host.current_text_input_state());
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Preedit, .text = "a"});
    host.dispatch_key_event(key(KeyCode::Return));
    REQUIRE(host.current_text_input_state());
    host.dispatch_key_event(key(KeyCode::Escape));
    REQUIRE(host.current_text_input_state());
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Commit, .text = "BLUE s"});
    host.dispatch_key_event(key(KeyCode::Down));
    host.dispatch_key_event(key(KeyCode::Return));
    CHECK(combo->selected_index() == 2);
    CHECK(calls == 1);
    CHECK_FALSE(host.current_text_input_state());
    host.dispatch_key_event(key(KeyCode::Space));
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Commit, .text = "none"});
    host.dispatch_key_event(key(KeyCode::Return));
    REQUIRE(host.current_text_input_state());
    host.dispatch_key_event(key(KeyCode::Escape));
    CHECK(combo->selected_index() == 2);
    CHECK(calls == 1);
    host.dispatch_key_event(key(KeyCode::Return));
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Commit, .text = "sky"});
    host.dispatch_mouse_event({.type = MouseEvent::Type::Press, .x = 32, .y = 62, .button = 1});
    host.dispatch_mouse_event({.type = MouseEvent::Type::Release, .x = 32, .y = 62, .button = 1});
    CHECK(combo->selected_index() == 1);
    host.dispatch_key_event(key(KeyCode::Return));
    combo->set_items({"New"});
    CHECK_FALSE(host.current_text_input_state());
    CHECK(combo->selected_index() == -1);
}

TEST_CASE("Mixed checkbox exposes partial state and promotes it to checked") {
    auto box = CheckBox::create("All");
    int changes = 0, toggles = 0;
    auto a = box->on_check_state_changed().connect([&](CheckState) { ++changes; });
    auto b = box->on_toggled().connect([&](bool) { ++toggles; });
    (void)a;
    (void)b;
    box->set_check_state(CheckState::Mixed);
    box->set_check_state(CheckState::Mixed);
    CHECK(has_flag(box->state_flags(), StateFlags::Mixed));
    CHECK(box->ensure_accessible().value() == "mixed");
    REQUIRE(box->handle_key_event(key(KeyCode::Space)));
    CHECK(box->is_checked());
    CHECK_FALSE(has_flag(box->state_flags(), StateFlags::Mixed));
    REQUIRE(box->ensure_accessible().perform_action(AccessibleAction::Toggle));
    CHECK_FALSE(box->is_checked());
    CHECK(changes == 3);
    CHECK(toggles == 2);
}

TEST_CASE("Numeric table sorting preserves ties and resize does not sort") {
    auto table = DataTable::create();
    auto model = std::make_shared<StringListModel>(std::vector<std::string>{"100", "9", "-4", "9"});
    auto selection = std::make_shared<SelectionModel>();
    table->set_model(model);
    table->set_selection_model(selection);
    table->set_columns({{.id = "price",
                         .title = "Price",
                         .width = 80,
                         .less =
                             [](const AbstractListModel& m, std::size_t a, std::size_t b) {
                                 return std::stoi(m.display_text(a)) < std::stoi(m.display_text(b));
                             }},
                        {.id = "name", .title = "Name", .width = 80}});
    table->allocate({0, 0, 240, 180});
    table->sort_by_column(0, DataTableSortDirection::Ascending);
    REQUIRE(table->handle_key_event(key(KeyCode::Home)));
    CHECK(selection->current_row() == 2);
    REQUIRE(table->handle_key_event(key(KeyCode::Down)));
    CHECK(selection->current_row() == 1);
    table->sort_by_column(0, DataTableSortDirection::Descending);
    CHECK(selection->current_row() == 1);
    REQUIRE(table->handle_key_event(key(KeyCode::Home)));
    CHECK(selection->current_row() == 0);
    REQUIRE(table->handle_key_event(key(KeyCode::Down)));
    CHECK(selection->current_row() == 1);
    REQUIRE(table->handle_key_event(key(KeyCode::Right, Modifiers::Ctrl)));
    REQUIRE(table->handle_key_event(key(KeyCode::Right, Modifiers::Ctrl | Modifiers::Shift)));
    CHECK(table->columns()[1].width == 88);
    REQUIRE(table->handle_mouse_event(
        {.type = MouseEvent::Type::Press, .x = 81, .y = 12, .button = 1}));
    REQUIRE(table->handle_mouse_event({.type = MouseEvent::Type::Move, .x = 121, .y = 12}));
    REQUIRE(table->handle_mouse_event(
        {.type = MouseEvent::Type::Release, .x = 121, .y = 12, .button = 1}));
    CHECK(table->columns()[0].width == 120);
    table->resize_column(1, 1);
    CHECK(table->columns()[1].width == table->min_column_width());
    CHECK(table->sort_direction() == DataTableSortDirection::Descending);
}

TEST_CASE("Validation allows incomplete text then associates and clears the error") {
    Window host({.title = "Form", .width = 300, .height = 200});
    auto field = FormField::create("code", TextField::create(), [](std::string_view text) {
        return text.size() == 3 ? "" : "Enter three characters";
    });
    host.set_child(field);
    field->editor().set_text("a");
    CHECK(field->error().empty());
    CHECK_FALSE(FormField::validate_all(std::array{field}));
    CHECK(field->error() == "Enter three characters");
    CHECK_FALSE(field->editor().ensure_accessible().relations().empty());
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Commit, .text = "bc"});
    CHECK(field->error().empty());
    CHECK(field->editor().ensure_accessible().relations().empty());
    CHECK(field->validate());
}

TEST_CASE("Wrapping honors margins padding and reserved hidden children") {
    auto row = WrapBox::create(6, 5);
    row->set_padding(Insets::uniform(3));
    auto a = Label::create("One");
    auto b = Label::create("Another");
    a->set_margin(Insets::uniform(2));
    row->append(a);
    row->append(b);
    float width = row->measure({}).natural_width;
    row->allocate({0, 0, width, 150});
    CHECK(b->allocation().y == 3);
    row->allocate({0, 0, width - 1, 150});
    CHECK(b->allocation().y == a->allocation().bottom() + 7);
    CHECK(row->height_for_width(width - 1) == b->allocation().bottom() + 3);
    a->set_visible(false);
    row->allocate({0, 0, width - 1, 150});
    CHECK(b->allocation().x == 3);
    a->set_retain_size_when_hidden(true);
    row->allocate({0, 0, width - 1, 150});
    CHECK(b->allocation().y > 3);
}

TEST_CASE("Filter chips allow independent choices and share toggle semantics") {
    auto chips = WrapBox::create();
    auto first = FilterChip::create("Ready");
    auto second = FilterChip::create("Preview");
    chips->append(first);
    chips->append(second);
    REQUIRE(first->handle_key_event(key(KeyCode::Space)));
    REQUIRE(second->ensure_accessible().perform_action(AccessibleAction::Toggle));
    CHECK(first->is_checked());
    CHECK(second->is_checked());
    first->set_checked(false);
    CHECK(second->is_checked());
}

TEST_CASE("Recorder consumes bound shortcuts until completion or cancellation") {
    Window window({.title = "Record"});
    auto group = std::make_shared<ActionGroup>();
    auto action = std::make_shared<Action>("save");
    group->add(action);
    int activated = 0;
    (void)action->on_activated().connect([&] { ++activated; });
    window.set_action_group(group);
    window.add_shortcut(
        {.shortcut = {static_cast<int>(KeyCode::S), Modifiers::Ctrl}, .action_name = "save"});
    auto recorder = ShortcutRecorder::create();
    window.set_child(recorder);
    recorder->set_conflict_check([](NativeMenuShortcut s) { return s.key == KeyCode::A; });
    recorder->begin_recording();
    window.dispatch_key_event(key(KeyCode::A, Modifiers::Ctrl));
    REQUIRE(recorder->recording());
    window.dispatch_key_event(key(KeyCode::S, Modifiers::Ctrl));
    CHECK(recorder->label() == "Ctrl+S");
    CHECK(activated == 0);
    window.dispatch_key_event(key(KeyCode::S, Modifiers::Ctrl));
    CHECK(activated == 1);
    recorder->begin_recording();
    window.dispatch_key_event(key(KeyCode::Escape));
    CHECK_FALSE(recorder->recording());
    CHECK(recorder->shortcut().key == KeyCode::S);
}

TEST_CASE("Asynchronous file choices respect cancellation, manual edits and destruction") {
    FilePicker::Completion finish;
    auto picker = FilePicker::create([&](auto callback) { finish = std::move(callback); });
    picker->set_path("initial");
    picker->browse();
    finish(Unexpected(FileDialogError::Cancelled));
    CHECK(picker->path() == "initial");
    picker->browse();
    finish(std::string("selected"));
    CHECK(picker->path() == "selected");
    picker->browse();
    picker->set_path("typed");
    finish(std::string("late"));
    CHECK(picker->path() == "typed");
    picker->browse();
    picker.reset();
    finish(std::string("ignored"));
}

TEST_CASE("Date picker validates leap dates, applies edits and discards cancellation") {
    Window host({.title = "Dates", .width = 600, .height = 480});
    auto picker = DatePicker::create();
    host.set_child(picker);
    picker->grab_focus();
    CHECK_FALSE(picker->date());
    CHECK_FALSE(picker->set_date(Date{2025, 2, 29}));
    REQUIRE(picker->set_range({2024, 2, 1}, {2024, 3, 1}));
    REQUIRE(picker->set_date(Date{2024, 2, 28}));
    CHECK_FALSE(picker->set_date(Date{2024, 3, 2}));
    host.dispatch_key_event(key(KeyCode::Return));
    host.dispatch_key_event(key(KeyCode::Tab));
    host.dispatch_key_event(key(KeyCode::Right));
    host.dispatch_key_event(key(KeyCode::Escape));
    CHECK(picker->label() == "2024-02-28");
    host.dispatch_key_event(key(KeyCode::Return));
    host.dispatch_key_event(key(KeyCode::Tab));
    host.dispatch_key_event(key(KeyCode::Right));
    host.dispatch_key_event(key(KeyCode::Tab, Modifiers::Shift));
    host.dispatch_key_event(key(KeyCode::Return));
    CHECK(picker->label() == "2024-02-29");
    CHECK(picker->set_date(std::nullopt));
    CHECK_FALSE(picker->date());
}

TEST_CASE("Time picker handles noon, midnight and rejected inputs atomically") {
    auto time = TimePicker::create(true);
    int calls = 0;
    (void)time->on_time_changed().connect([&](int, int) { ++calls; });
    REQUIRE(time->set_time(12, 30));
    REQUIRE(time->hour() == 12);
    CHECK(time->minute() == 30);
    REQUIRE(time->set_time(0, 0));
    CHECK(time->hour() == 0);
    CHECK(calls == 2);
    REQUIRE_FALSE(time->set_time(24, 0));
    REQUIRE_FALSE(time->set_time(23, 60));
    CHECK(calls == 2);
    auto& hour = dynamic_cast<SpinButton&>(*time->children()[0]);
    CHECK(hour.value() == 12);
    CHECK(dynamic_cast<SpinButton&>(*time->children()[2]).text() == "00");
    hour.set_value(2);
    CHECK(time->hour() == 2);
    auto full = TimePicker::create();
    REQUIRE(full->set_time(23, 59));
    CHECK(full->hour() == 23);
}

TEST_CASE("Color picker preserves alpha and commits only on Apply") {
    auto sample = ColorPicker::parse_hex("#abcDEF80");
    REQUIRE(sample);
    CHECK(ColorPicker::hex(*sample) == "#ABCDEF80");
    CHECK_FALSE(ColorPicker::parse_hex("ff11gg"));
    CHECK_FALSE(ColorPicker::parse_hex("#123"));
    Window host({.title = "Colors", .width = 600, .height = 480});
    auto picker = ColorPicker::create(*sample);
    host.set_child(picker);
    picker->grab_focus();
    for (bool accept : {false, true}) {
        host.dispatch_key_event(key(KeyCode::Return));
        host.dispatch_key_event(key(KeyCode::Tab));
        host.dispatch_key_event(key(KeyCode::Space));
        if (accept) {
            host.dispatch_key_event(key(KeyCode::Tab, Modifiers::Shift));
            host.dispatch_key_event(key(KeyCode::Return));
        } else {
            host.dispatch_key_event(key(KeyCode::Escape));
        }
        CHECK(ColorPicker::hex(picker->color()) == (accept ? "#000000FF" : "#ABCDEF80"));
    }
}

TEST_CASE("Invalid picker drafts cannot dismiss through the default dialog action") {
    Window host({.title = "Edit"});
    auto dialog = Dialog::create("Picker");
    auto editor = Label::create("Invalid");
    dialog->set_content(editor);
    dialog->add_button("Cancel", DialogResponse::Cancel);
    dialog->add_button("Apply", DialogResponse::Accept);
    dialog->set_default_response(DialogResponse::Accept);
    dialog->present(host);
    dialog->set_response_enabled(DialogResponse::Accept, false);
    REQUIRE(dialog->handle_key_event(key(KeyCode::Return)));
    REQUIRE(dialog->is_presented());
    dialog->set_response_enabled(DialogResponse::Accept, true);
    REQUIRE(dialog->handle_key_event(key(KeyCode::Return)));
    CHECK_FALSE(dialog->is_presented());
}

TEST_CASE("Both filter states and the range track render with default theme colors") {
    auto root = WrapBox::create();
    auto chip = FilterChip::create("Draft");
    root->append(chip);
    root->append(RangeSlider::create());
    root->allocate({0, 0, 400, 60});
    for (auto state : {CheckState::Unchecked, CheckState::Checked, CheckState::Mixed}) {
        chip->set_check_state(state);
        SnapshotContext context;
        root->snapshot(context);
        REQUIRE(context.take_root() != nullptr);
    }
}

TEST_CASE("Range endpoints adjust independently with keys, pointer and accessibility") {
    Window host({.title = "Range"});
    auto range = RangeSlider::create(0, 100);
    host.set_child(range);
    range->allocate({0, 0, 216, 36});
    REQUIRE(range->set_values(40, 40));
    CHECK_FALSE(range->set_values(50, 40));
    range->set_step(5);
    range->children()[0]->grab_focus();
    host.dispatch_key_event(key(KeyCode::Left));
    CHECK(range->lower() == 35);
    host.dispatch_key_event(key(KeyCode::Tab));
    host.dispatch_key_event(key(KeyCode::Right));
    CHECK(range->upper() == 45);
    REQUIRE(range->children()[1]->ensure_accessible().perform_numeric_set(60));
    CHECK(range->upper() == 60);
    host.dispatch_mouse_event({.type = MouseEvent::Type::Press, .x = 14, .y = 16, .button = 1});
    host.dispatch_mouse_event({.type = MouseEvent::Type::Release, .x = 202, .y = 16, .button = 1});
    CHECK(range->lower() == 60);
    CHECK(range->upper() == 60);
}

TEST_CASE("Reordering document tabs retains pages, selected identity and editor focus") {
    Window host({.title = "Tabs"});
    auto bar = TabBar::create();
    bar->append_tab("First");
    bar->append_tab("Second");
    bar->append_tab("Third");
    auto page = TextField::create();
    bar->set_tab_page(0, page);
    host.set_child(bar);
    bar->allocate({0, 0, 400, 200});
    page->grab_focus();
    bar->move_tab(0, 2);
    REQUIRE(bar->selected_index() == 2);
    CHECK(bar->tab_page(2) == page.get());
    CHECK(host.current_text_input_state());
    REQUIRE(bar->handle_key_event(key(KeyCode::Left, Modifiers::Ctrl | Modifiers::Shift)));
    CHECK(bar->selected_index() == 1);
    REQUIRE(
        bar->handle_mouse_event({.type = MouseEvent::Type::Press, .x = 105, .y = 12, .button = 1}));
    REQUIRE(bar->handle_mouse_event(
        {.type = MouseEvent::Type::Release, .x = 24, .y = 12, .button = 1}));
    CHECK(bar->tab_label(0) == "First");
    CHECK(bar->selected_index() == 0);
}
} // namespace
