#include "../src/accessibility/accessibility_tree.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <nk/controllers/event_controller.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/widgets/box.h>
#include <nk/widgets/button.h>
#include <nk/widgets/clamp.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/overlay_split_view.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/text_field.h>
#include <stdexcept>

namespace {
class FixedWidget : public nk::Widget {
public:
    FixedWidget(float width, float height) : width_(width), height_(height) {}

    nk::SizeRequest measure(const nk::Constraints&) const override {
        return {width_, height_, width_, height_};
    }

private:
    float width_;
    float height_;
};
} // namespace

TEST_CASE("Box exposes ordered child management without subclassing", "[box]") {
    auto box = nk::Box::create();
    auto first = nk::Box::create();
    auto second = nk::Box::create();
    auto third = nk::Box::create();
    box->append(second);
    box->prepend(first);
    box->insert(99, third);
    REQUIRE(box->children().size() == 3);
    CHECK(box->children()[0] == first);
    CHECK(box->children()[1] == second);
    CHECK(box->children()[2] == third);
    CHECK(second->parent() == box.get());
    box->remove(*second);
    CHECK(second->parent() == nullptr);
    box->insert(1, second);
    CHECK(box->children()[1] == second);
    box->clear();
    CHECK(box->children().empty());
    CHECK(first->parent() == nullptr);
    CHECK(second->parent() == nullptr);
    box->append(first);
    box.reset();
    CHECK(first->parent() == nullptr);
}

TEST_CASE("Box rejects duplicate ownership and cycles without changing the tree",
          "[box][lifetime]") {
    auto box = nk::Box::create();
    auto child = nk::Box::create();
    box->append(child);
    CHECK_THROWS_AS(box->append(nullptr), std::invalid_argument);
    CHECK_THROWS_AS(box->append(box), std::invalid_argument);
    CHECK_THROWS_AS(box->append(child), std::invalid_argument);
    CHECK_THROWS_AS(child->append(box), std::invalid_argument);
    auto other = nk::Box::create();
    CHECK_THROWS_AS(other->insert(0, child), std::invalid_argument);
    CHECK(box->children().size() == 1);
    CHECK(other->children().empty());
    box->remove(*child);
    other->append(child);
    CHECK(child->parent() == other.get());
    nk::Window window;
    auto root = nk::Box::create();
    window.set_child(root);
    CHECK_THROWS_AS(box->append(root), std::invalid_argument);
    window.set_child(nullptr);
    box->append(root);
    CHECK(root->parent() == box.get());
}

TEST_CASE("Box measures and allocates rows and columns with padding", "[box][layout]") {
    auto box = nk::Box::create(nk::Orientation::Horizontal, 5);
    auto first = std::make_shared<FixedWidget>(10.0F, 20.0F);
    auto second = std::make_shared<FixedWidget>(30.0F, 40.0F);
    box->append(first);
    box->append(second);
    box->set_padding({.top = 2, .right = 3, .bottom = 4, .left = 6});
    const auto horizontal = box->measure(nk::Constraints::unbounded());
    CHECK(horizontal.natural_width == 54);
    CHECK(horizontal.natural_height == 46);
    box->allocate({10, 20, 54, 46});
    CHECK(first->allocation() == nk::Rect{16, 22, 10, 20});
    CHECK(second->allocation() == nk::Rect{31, 22, 30, 40});
    REQUIRE_FALSE(box->debug_pending_layout());
    box->set_orientation(nk::Orientation::Vertical);
    CHECK(box->debug_pending_layout());
    CHECK(box->orientation() == nk::Orientation::Vertical);
    const auto vertical = box->measure(nk::Constraints::unbounded());
    CHECK(vertical.natural_width == 39);
    CHECK(vertical.natural_height == 71);
    box->allocate({10, 20, 39, 71});
    CHECK(second->allocation() == nk::Rect{16, 47, 30, 40});
    box->set_homogeneous(true);
    REQUIRE(box->homogeneous());
    REQUIRE(box->debug_pending_layout());
    box->allocate({0, 0, 39, 91});
    CHECK(first->allocation().height == second->allocation().height);
    CHECK(first->allocation().height == Catch::Approx(40));
}

TEST_CASE("Box passes inner width to wrapping children", "[box][layout]") {
    class WrappedWidget : public nk::Widget {
    public:
        bool has_height_for_width() const override { return true; }

        float height_for_width(float width) const override { return width / 2; }
    };

    auto box = nk::Box::create();
    box->set_padding({.top = 3, .right = 10, .bottom = 4, .left = 10});
    box->append(std::make_shared<WrappedWidget>());
    REQUIRE(box->has_height_for_width());
    CHECK(box->height_for_width(120) == 57);
}

TEST_CASE("Box spacing changes relayout and reject invalid geometry", "[box][layout]") {
    auto box = nk::Box::create();
    box->allocate({0, 0, 100, 100});
    box->set_spacing(12);
    CHECK(box->spacing() == 12);
    CHECK(box->debug_pending_layout());
    CHECK_THROWS_AS(box->set_spacing(-1), std::invalid_argument);
    CHECK_THROWS_AS(box->set_spacing(std::numeric_limits<float>::infinity()),
                    std::invalid_argument);
    CHECK_THROWS_AS(box->set_spacing(std::numeric_limits<float>::quiet_NaN()),
                    std::invalid_argument);
    CHECK(box->spacing() == 12);
}

TEST_CASE("Box preserves descendant accessibility and keyboard order", "[box][accessibility]") {
    nk::Window window;
    auto box = nk::Box::create();
    auto first = nk::Button::create("First");
    auto second = nk::Button::create("Second");
    box->append(first);
    box->append(second);
    window.set_child(box);
    nk::detail::AccessibilityTree tree(window);
    const auto ids = tree.root_children();
    REQUIRE(ids.size() == 2);
    CHECK(tree.info(ids[0])->name == "First");
    CHECK(tree.info(ids[1])->name == "Second");
    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Tab});
    CHECK(tree.focused() == ids[0]);
    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Tab});
    CHECK(tree.focused() == ids[1]);
    box->clear();
    CHECK_FALSE(tree.focused().has_value());
    CHECK(tree.root_children().empty());
    CHECK_FALSE(tree.info(ids[0]).has_value());
}

TEST_CASE("Windows accept only detached roots and overlays", "[box][lifetime]") {
    nk::Window first;
    nk::Window second;
    auto root = nk::Box::create();
    auto child = nk::Dialog::create("Child");
    root->append(child);
    first.set_child(root);
    auto original = nk::Box::create();
    second.set_child(original);
    CHECK_THROWS_AS(second.set_child(child), std::invalid_argument);
    CHECK_THROWS_AS(second.set_child(root), std::invalid_argument);
    CHECK_THROWS_AS(child->present(second), std::invalid_argument);
    CHECK_FALSE(child->is_presented());
    CHECK(second.child() == original.get());
    CHECK(first.child() == root.get());
    CHECK(child->parent() == root.get());

    root->remove(*child);
    child->present(first);
    CHECK_THROWS_AS(second.set_child(child), std::invalid_argument);
    child->present(second);
    REQUIRE(child->is_presented());
    child->close();
    second.set_child(child);
    CHECK_THROWS_AS(child->present(second), std::invalid_argument);
    CHECK_FALSE(child->is_presented());
    CHECK(second.child() == child.get());

    second.set_child(nullptr);
    {
        nk::Window temporary;
        child->present(temporary);
    }
    first.set_child(child);
    CHECK_FALSE(child->is_presented());
    CHECK_THROWS_AS(child->present(first), std::invalid_argument);
}

TEST_CASE("Single-child replacements preserve ownership on rejection", "[box][lifetime]") {
    auto verify = [](auto container, auto set, auto get) {
        auto original = nk::Box::create();
        auto foreign = nk::Box::create();
        auto candidate = nk::Box::create();
        foreign->append(candidate);
        ((*container).*set)(original);
        const auto count = container->children().size();
        CHECK_THROWS_AS(((*container).*set)(candidate), std::invalid_argument);
        CHECK_THROWS_AS(((*container).*set)(container), std::invalid_argument);
        REQUIRE(((*container).*get)() == original.get());
        CHECK(container->children().size() == count);
        CHECK(original->parent() == container.get());
        CHECK(candidate->parent() == foreign.get());
        foreign->remove(*candidate);
        ((*container).*set)(candidate);
        CHECK(original->parent() == nullptr);
        CHECK(candidate->parent() == container.get());
        ((*container).*set)(nullptr);
        CHECK(candidate->parent() == nullptr);
    };
    verify(nk::ScrollArea::create(), &nk::ScrollArea::set_content, &nk::ScrollArea::content);
    verify(nk::Clamp::create(), &nk::Clamp::set_child, &nk::Clamp::child);
    verify(nk::OverlaySplitView::create(),
           &nk::OverlaySplitView::set_content,
           &nk::OverlaySplitView::content);
    verify(nk::OverlaySplitView::create(),
           &nk::OverlaySplitView::set_sidebar,
           &nk::OverlaySplitView::sidebar);
}

TEST_CASE("Focus listeners can adopt a proposed root or replace it again", "[box][lifetime]") {
    nk::Window window;
    auto first = nk::TextField::create();
    auto proposed = nk::Box::create();
    auto other = nk::Box::create();
    auto controller = std::make_shared<nk::FocusController>();
    first->add_controller(controller);
    window.set_child(first);
    first->grab_focus();

    SECTION("adoption by another parent wins") {
        nk::ScopedConnection blur(
            controller->on_focus_out().connect([&] { other->append(proposed); }));
        window.set_child(proposed);
        CHECK(window.child() == nullptr);
        CHECK(proposed->parent() == other.get());
        other->remove(*proposed);
        CHECK_NOTHROW(window.set_child(proposed));
    }
    SECTION("an explicit clear supersedes the pending replacement") {
        nk::ScopedConnection blur(
            controller->on_focus_out().connect([&] { window.set_child(nullptr); }));
        window.set_child(proposed);
        CHECK(window.child() == nullptr);
        CHECK_NOTHROW(other->append(proposed));
    }
    SECTION("a nested replacement can also clear the root") {
        nk::ScopedConnection blur(controller->on_focus_out().connect([&] {
            window.set_child(other);
            window.set_child(nullptr);
        }));
        window.set_child(proposed);
        CHECK(window.child() == nullptr);
        CHECK_NOTHROW(other->append(proposed));
    }
}

TEST_CASE("Child removal commits before focus callbacks edit siblings", "[box][lifetime]") {
    nk::Window window;
    auto box = nk::Box::create();
    auto first = nk::Button::create("first");
    auto sibling = nk::Button::create("sibling");
    auto added = nk::Button::create("new");
    box->append(sibling);
    box->append(first);
    window.set_child(box);
    auto controller = std::make_shared<nk::FocusController>();
    first->add_controller(controller);
    first->grab_focus();
    int calls = 0;
    nk::ScopedConnection blur(controller->on_focus_out().connect([&] {
        ++calls;
        CHECK(first->parent() == nullptr);
        box->remove(*first);
        box->remove(*sibling);
        box->prepend(added);
        added->grab_focus();
    }));
    SECTION("remove") {
        box->remove(*first);
    }
    SECTION("clear") {
        box->clear();
    }
    CHECK(calls == 1);
    REQUIRE(box->children().size() == 1);
    CHECK(box->children().front() == added);
    CHECK(nk::has_flag(added->state_flags(), nk::StateFlags::Focused));
    CHECK(sibling->parent() == nullptr);
}

TEST_CASE("A nested single-child setter wins during focus loss", "[box][lifetime]") {
    nk::Window window;
    auto scroll = nk::ScrollArea::create();
    auto old = nk::Button::create("old");
    auto outer = nk::Button::create("outer");
    auto inner = nk::Button::create("inner");
    auto controller = std::make_shared<nk::FocusController>();
    old->add_controller(controller);
    scroll->set_content(old);
    window.set_child(scroll);
    old->grab_focus();
    nk::ScopedConnection blur(
        controller->on_focus_out().connect([&] { scroll->set_content(inner); }));
    scroll->set_content(outer);
    REQUIRE(scroll->children().size() == 1);
    CHECK(scroll->children().front() == inner);
    CHECK(outer->parent() == nullptr);
    scroll->set_content(nullptr);
    CHECK(inner->parent() == nullptr);
}

TEST_CASE("Focus loss can present another dialog during dismissal", "[box][lifetime]") {
    nk::Window window;
    auto root = nk::Button::create("root");
    auto box = nk::Box::create();
    box->append(nk::Button::create("first in traversal"));
    box->append(root);
    window.set_child(box);
    root->grab_focus();
    auto first = nk::Dialog::create("first");
    auto second = nk::Dialog::create("second");
    auto editor = nk::TextField::create("first");
    auto next = nk::TextField::create("second");
    auto controller = std::make_shared<nk::FocusController>();
    editor->add_controller(controller);
    first->set_content(editor);
    second->set_content(next);
    first->present(window);
    REQUIRE(nk::has_flag(editor->state_flags(), nk::StateFlags::Focused));
    nk::ScopedConnection blur(controller->on_focus_out().connect([&] { second->present(window); }));
    first->close();
    CHECK_FALSE(first->is_presented());
    REQUIRE(second->is_presented());
    CHECK(nk::has_flag(next->state_flags(), nk::StateFlags::Focused));
    second->close();
    CHECK(nk::has_flag(root->state_flags(), nk::StateFlags::Focused));
}

TEST_CASE("Destroying a window from focus loss leaves the outgoing subtree reusable",
          "[box][lifetime]") {
    auto window = std::make_unique<nk::Window>();
    auto root = nk::Box::create();
    auto field = nk::TextField::create();
    root->append(field);
    window->set_child(root);
    field->grab_focus();
    auto controller = std::make_shared<nk::FocusController>();
    field->add_controller(controller);
    nk::ScopedConnection blur(controller->on_focus_out().connect([&] { window.reset(); }));
    window->set_child(nullptr);
    REQUIRE_FALSE(window);
    nk::Window next;
    next.set_child(root);
    field->grab_focus();
    CHECK(next.current_text_input_state().has_value());
}

TEST_CASE("A controller has a single attachment until its owner dies", "[box][controllers]") {
    auto controller = std::make_shared<nk::FocusController>();
    auto a = nk::Box::create();
    auto b = nk::Box::create();
    CHECK_THROWS_AS(a->add_controller(nullptr), std::invalid_argument);
    a->add_controller(controller);
    CHECK_THROWS_AS(a->add_controller(controller), std::invalid_argument);
    CHECK_THROWS_AS(b->add_controller(controller), std::invalid_argument);
    CHECK(controller->widget() == a.get());
    a.reset();
    REQUIRE(controller->widget() == nullptr);
    b->add_controller(controller);
    CHECK(controller->widget() == b.get());
}

TEST_CASE("Host callbacks may change the subtree during attachment", "[box][lifetime]") {
    struct Hook : nk::Widget {
        std::function<void()> attached;

        void on_host_window_changed(nk::Window* window) override {
            if (window && attached) {
                attached();
            }
        }
    };

    nk::Window window;
    auto root = nk::Box::create();
    auto first = std::make_shared<Hook>();
    auto sibling = std::make_shared<Hook>();
    auto added = std::make_shared<Hook>();
    int sibling_calls = 0;
    int added_calls = 0;
    root->append(first);
    root->append(sibling);
    first->attached = [&] {
        root->remove(*sibling);
        root->append(added);
    };
    sibling->attached = [&] { ++sibling_calls; };
    added->attached = [&] { ++added_calls; };
    window.set_child(root);
    CHECK(sibling_calls == 0);
    CHECK(added_calls == 1);
    CHECK(sibling->parent() == nullptr);
    CHECK(added->parent() == root.get());
}
