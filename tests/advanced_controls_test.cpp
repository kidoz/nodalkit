
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/render_node.h>
#include <nk/render/renderer.h>
#include <nk/render/snapshot_context.h>
#include <nk/style/theme.h>
#include <nk/widgets/auto_complete_box.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/dock_panel.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/property_grid.h>
#include <nk/widgets/range_slider.h>
#include <thread>

namespace {
using namespace nk;

KeyEvent key(KeyCode code, Modifiers mods = Modifiers::None) {
    return {.type = KeyEvent::Type::Press, .key = code, .modifiers = mods};
}

TEST_CASE("Autocomplete keeps free text, IME composition and acceptance separate") {
    Window host;
    auto box = AutoCompleteBox::create("Search");
    box->set_items({"Pear", "Peach", "Plum"});
    host.set_child(box);
    box->allocate({10, 10, 180, 32});
    box->grab_focus();
    std::string accepted;
    int submitted = 0;
    (void)box->on_activate().connect([&] { ++submitted; });
    (void)box->on_suggestion_accepted().connect([&](std::string value) { accepted = value; });
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Preedit, .text = "p"});
    CHECK(box->suggestions().empty());
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Commit, .text = "PE"});
    REQUIRE(box->suggestions().size() == 2);
    host.dispatch_key_event(key(KeyCode::Down));
    host.dispatch_key_event(key(KeyCode::Down));
    CHECK(box->ensure_accessible().description() == "2 suggestions, Peach");
    CHECK(has_flag(box->children()[1]->state_flags(), StateFlags::Selected));
    host.dispatch_key_event(key(KeyCode::Return));
    CHECK(accepted == "Peach");
    CHECK(box->ensure_accessible().description() == "Search");
    CHECK(box->text() == "Peach");
    CHECK(submitted == 0);
    CHECK(box->suggestions().empty());
    box->set_text("Pe");
    host.dispatch_mouse_event({.type = MouseEvent::Type::Press, .x = 28, .y = 58, .button = 1});
    host.dispatch_mouse_event({.type = MouseEvent::Type::Release, .x = 28, .y = 58, .button = 1});
    CHECK(box->text() == "Pear");
    box->set_text("P");
    host.dispatch_key_event(key(KeyCode::Return));
    CHECK(box->text() == "P");
    CHECK(submitted == 1);
    CHECK(box->suggestions().empty());
}

TEST_CASE("Autocomplete limits popup rows and exposes the keyboard selection when scrolled") {
    Window host({.title = "Compact", .width = 190, .height = 140});
    auto box = AutoCompleteBox::create();
    host.set_child(box);
    box->allocate({4, 96, 180, 30});
    box->grab_focus();
    box->set_items({"a1", "a2", "a3", "a4", "a5", "a6", "a7", "a8"});
    box->set_text("a");
    REQUIRE(box->suggestions().size() == 8);
    REQUIRE(box->children().size() == 3);
    CHECK(box->children().front()->allocation().y >= 0);
    CHECK(box->children().back()->allocation().bottom() < 96);
    host.dispatch_key_event(key(KeyCode::Up));
    CHECK(box->children().back()->accessible()->name() == "a8");
    host.dispatch_key_event(key(KeyCode::Return));
    CHECK(box->text() == "a8");
    CHECK(box->children().empty());
}

TEST_CASE("Autocomplete discards stale, dismissed, duplicate and detached results") {
    EventLoop loop;
    Window host;
    auto box = AutoCompleteBox::create();
    host.set_child(box);
    box->grab_focus();
    std::vector<AutoCompleteBox::Completion> replies;
    box->set_provider(loop, [&](std::string, auto done) { replies.push_back(std::move(done)); });
    box->set_text("a");
    box->set_text("ab");
    REQUIRE(replies.size() == 2);
    std::thread([&] {
        replies[1]({"abc"});
        replies[0]({"a"});
        replies[1]({"duplicate"});
    }).join();
    CHECK(box->pending());
    (void)loop.poll();
    REQUIRE(box->suggestions().size() == 1);
    CHECK(box->suggestions()[0] == "abc");
    box->set_text("x");
    host.dispatch_key_event(key(KeyCode::Escape));
    replies.at(2)({"x"});
    (void)loop.poll();
    CHECK_FALSE(box->pending());
    CHECK(box->suggestions().empty());
    box->set_text("y");
    host.set_child(nullptr);
    replies.at(3)({"y"});
    (void)loop.poll();
    CHECK(box->suggestions().empty());
    box.reset();
    replies.at(3)({"late"});
    (void)loop.poll();
}

TEST_CASE("Editing resolves sorted source rows and keeps invalid drafts open") {
    Window host;
    auto table = DataTable::create();
    auto model = std::make_shared<StringListModel>(std::vector<std::string>{"Z", "A"});
    table->set_model(model);
    table->set_columns({{.id = "title",
                         .title = "Title",
                         .commit =
                             [](AbstractListModel& m, std::size_t row, std::string_view text) {
                                 if (text == "?") {
                                     return "Invalid";
                                 }
                                 static_cast<StringListModel&>(m).set_item(row, std::string(text));
                                 return "";
                             }},
                        {.id = "id", .title = "ID"}});
    table->sort_by_column(0, DataTableSortDirection::Ascending);
    host.set_child(table);
    table->allocate({0, 0, 240, 120});
    table->grab_focus();
    CHECK_FALSE(table->begin_edit(0, 1));
    host.dispatch_key_event(key(KeyCode::F2));
    REQUIRE(table->is_editing());
    REQUIRE(host.current_text_input_state());
    CHECK(host.current_text_input_state()->text == "A");
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Commit, .text = "?"});
    host.dispatch_key_event(key(KeyCode::Tab));
    CHECK(table->edit_error() == "Invalid");
    CHECK(model->at(1) == "A");
    host.dispatch_key_event(key(KeyCode::Backspace));
    host.dispatch_text_input_event({.type = TextInputEvent::Type::Commit, .text = "B"});
    host.dispatch_key_event(key(KeyCode::Tab));
    CHECK(model->at(1) == "B");
    REQUIRE(host.current_text_input_state());
    CHECK(host.current_text_input_state()->text == "Z");
    host.dispatch_key_event(key(KeyCode::Tab, Modifiers::Shift));
    REQUIRE(host.current_text_input_state());
    CHECK(host.current_text_input_state()->text == "B");
    host.dispatch_key_event(key(KeyCode::Escape));
    CHECK_FALSE(table->is_editing());
    REQUIRE(table->begin_edit(0, 0));
    model->remove(0);
    CHECK_FALSE(table->is_editing());
    CHECK_FALSE(table->commit_edit());
    CHECK(model->at(0) == "B");
}

TEST_CASE("Property editors preserve types and report actual changes once") {
    auto grid = PropertyGrid::create();
    int changes = 0;
    (void)grid->on_changed().connect([&](std::string key, PropertyValue v) {
        ++changes;
        CHECK(grid->value(key) == v);
    });
    REQUIRE(grid->add_property({"title", "Title", std::string("Note"), "File"}));
    REQUIRE(grid->add_property({"pin", "Pinned", true, "File"}));
    REQUIRE(grid->add_property({"size", "Size", 12.0, "Font", {}, 6, 72}));
    REQUIRE(grid->add_property({"mode", "Mode", std::string("A"), "Font", {"A", "B"}}));
    CHECK_FALSE(grid->add_property({"mode", "Mode", false}));
    CHECK_FALSE(grid->add_property({"bad", "Bad", std::string("C"), "", {"A", "B"}}));
    CHECK_FALSE(grid->set_value("mode", std::string("C")));
    CHECK_FALSE(grid->set_value("pin", 2.0));
    CHECK_FALSE(grid->set_value("size", 90.0));
    CHECK_FALSE(grid->value("absent"));
    CHECK(changes == 0);
    CHECK(grid->set_value("size", 18.0));
    CHECK(grid->set_value("size", 18.0));
    CHECK(grid->set_value("mode", std::string("B")));
    CHECK(changes == 2);
    auto page = std::dynamic_pointer_cast<PreferencesPage>(grid->children().front());
    REQUIRE(page);
    REQUIRE(page->groups().size() == 2);
    REQUIRE(page->groups()[1]->rows().size() == 2);
    auto* choice = page->groups()[1]->rows()[1]->suffix()->accessible();
    REQUIRE(choice);
    CHECK(choice->name() == "Mode");
    CHECK(choice->value() == "B");
    auto row = std::dynamic_pointer_cast<SwitchRow>(page->groups()[0]->rows()[1]);
    REQUIRE(row);
    CHECK(row->suffix()->ensure_accessible().name() == "Pinned");
    row->set_active(false);
    CHECK(grid->value("pin") == PropertyValue{false});
    CHECK(changes == 3);
    grid.reset();
    row->set_active(true);
    CHECK(changes == 3);
}

TEST_CASE("Docked tools keep identity, size and edge across window close") {
    Window host;
    auto document = DataTable::create();
    auto grid = PropertyGrid::create();
    auto dock = DockPanel::create("Tools", document, grid);
    host.set_child(dock);
    int moves = 0;
    (void)dock->on_placement_changed().connect([&](DockPlacement) { ++moves; });
    dock->set_tool_fraction(.25F);
    for (auto p :
         {DockPlacement::Left, DockPlacement::Top, DockPlacement::Bottom, DockPlacement::Right}) {
        dock->set_placement(p);
        dock->allocate({0, 0, 480, 400});
        CHECK(dock->tool_fraction() == .25F);
        if (p == DockPlacement::Top) {
            CHECK(document->allocation().y > 90);
        }
        if (p == DockPlacement::Left) {
            CHECK(document->allocation().x > 110);
        }
        auto* parent = grid->parent();
        dock->set_placement(DockPlacement::Floating);
        dock->allocate({0, 0, 480, 400});
        CHECK(document->allocation().width == 480);
        REQUIRE(dock->floating_window());
        dock->floating_window()->request_close();
        CHECK_FALSE(dock->floating_window());
        CHECK(dock->placement() == p);
        CHECK(grid->parent() == parent);
    }
    CHECK(moves == 12);
}
} // namespace
