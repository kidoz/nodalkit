#include <array>
#include <catch2/catch_test_macros.hpp>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/render_node.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/box.h>
#include <nk/widgets/check_box.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/label.h>
#include <nk/widgets/spin_button.h>
#include <nk/widgets/tab_bar.h>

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
} // namespace
