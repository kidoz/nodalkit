#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nk/model/selection_model.h>
#include <nk/model/settings.h>
#include <nk/model/undo_stack.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/render_node.h>
#include <nk/render/renderer.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/breadcrumb_bar.h>
#include <nk/widgets/file_browser.h>
#include <nk/widgets/label.h>
#include <stdexcept>

namespace {
using namespace nk;
namespace fs = std::filesystem;

KeyEvent key(KeyCode code, Modifiers mods = Modifiers::None) {
    return {.type = KeyEvent::Type::Press, .key = code, .modifiers = mods};
}

struct Sandbox {
    fs::path dir = fs::temp_directory_path() /
                   ("nk-controls-" +
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    Sandbox() { REQUIRE(fs::create_directory(dir)); }

    ~Sandbox() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

std::unique_ptr<RenderNode> paint(Widget& widget) {
    SnapshotContext ctx;
    widget.snapshot(ctx);
    return ctx.take_root();
}

const TextNode* find(const RenderNode& root, std::string_view text) {
    if (root.kind() == RenderNodeKind::Text) {
        auto& run = static_cast<const TextNode&>(root);
        if (run.text() == text) {
            return &run;
        }
    }
    for (auto& child : root.children()) {
        if (auto* n = find(*child, text)) {
            return n;
        }
    }
    return nullptr;
}

TEST_CASE("Command history rejects recursion and retains its redo branch on failure") {
    UndoStack stack(2);
    int number = 0, events = 0;
    (void)stack.on_changed().connect([&] { ++events; });
    auto add = [&](int n) {
        return stack.push({std::to_string(n),
                           [&, n] {
                               CHECK_FALSE(stack.undo());
                               number += n;
                           },
                           [&, n] { number -= n; }});
    };
    CHECK_FALSE(stack.push({}));
    REQUIRE(add(1));
    REQUIRE(add(2));
    REQUIRE(add(3));
    CHECK(number == 6);
    CHECK(stack.undo_label() == "3");
    REQUIRE(stack.undo());
    REQUIRE(stack.undo());
    CHECK_FALSE(stack.undo());
    CHECK(number == 1);
    CHECK_THROWS_AS(stack.push({"fail", [] { throw std::runtime_error("failed"); }, [] {}}),
                    std::runtime_error);
    CHECK(stack.redo_label() == "2");
    REQUIRE(stack.redo());
    REQUIRE(add(5));
    CHECK_FALSE(stack.can_redo());
    CHECK(number == 8);
    CHECK(events == 7);
    stack.clear();
    CHECK_FALSE(stack.can_undo());
}

TEST_CASE("Breadcrumbs map ancestors and the browser preserves its listing on errors") {
    Sandbox s;
    auto child = s.dir / fs::path(u8"notes-\u03b1");
    fs::create_directory(child);
    std::ofstream(s.dir / "file.txt") << "test";
    auto crumbs = BreadcrumbBar::create();
    crumbs->set_location(child);
    CHECK(crumbs->location() == child);
    fs::path parent;
    (void)crumbs->on_location_requested().connect([&](fs::path location) { parent = location; });
    crumbs->handle_key_event(key(KeyCode::End));
    REQUIRE(crumbs->handle_key_event(key(KeyCode::Return)));
    CHECK(parent == s.dir);
    auto browser = FileBrowser::create();
    REQUIRE(browser->open_directory(s.dir));
    REQUIRE(browser->entries().size() == 2);
    CHECK(browser->entries()[0].directory);
    CHECK_FALSE(browser->open_directory(s.dir / "missing"));
    CHECK(browser->error());
    CHECK(browser->directory() == fs::canonical(s.dir));
    fs::path selected;
    (void)browser->on_file_activated().connect([&](fs::path path) { selected = path; });
    REQUIRE(browser->activate(1));
    CHECK(selected.filename() == "file.txt");
    REQUIRE(browser->activate(0));
    CHECK(browser->entries().empty());
    REQUIRE(browser->go_up());
    CHECK_FALSE(browser->error());
    CHECK_FALSE(browser->activate(9));
    std::ofstream(s.dir / "another.txt") << "x";
    CHECK(browser->refresh());
    CHECK(browser->entries().size() == 3);
}
} // namespace
