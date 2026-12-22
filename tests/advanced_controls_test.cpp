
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
#include <nk/widgets/preferences.h>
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
} // namespace
