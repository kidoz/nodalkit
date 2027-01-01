/// @file widget_views_test.cpp
/// @brief Unit tests for navigation, container, and display widgets:
/// item/selection management, expand/split state, severity, and round-trip
/// properties. The motion tests attach a widget to a window; the rest do not.

#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <nk/accessibility/atspi_bridge.h>
#include <nk/foundation/types.h>
#include <nk/layout/breakpoint.h>
#include <nk/platform/application.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/platform/system_preferences.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/render/render_node.h>
#include <nk/render/snapshot_context.h>
#include <nk/runtime/event_loop.h>
#include <nk/style/theme.h>
#include <nk/style/theme_selection.h>
#include <nk/ui_core/state_flags.h>
#include <nk/widgets/avatar.h>
#include <nk/widgets/badge.h>
#include <nk/widgets/banner.h>
#include <nk/widgets/box.h>
#include <nk/widgets/breadcrumb.h>
#include <nk/widgets/busy_overlay.h>
#include <nk/widgets/button.h>
#include <nk/widgets/clamp.h>
#include <nk/widgets/context_menu.h>
#include <nk/widgets/expander.h>
#include <nk/widgets/headerbar.h>
#include <nk/widgets/info_bar.h>
#include <nk/widgets/label.h>
#include <nk/widgets/menu_button.h>
#include <nk/widgets/navigation_split_view.h>
#include <nk/widgets/navigation_stack.h>
#include <nk/widgets/overlay_split_view.h>
#include <nk/widgets/popover.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/progress_bar.h>
#include <nk/widgets/revealer.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/search_bar.h>
#include <nk/widgets/search_field.h>
#include <nk/widgets/segmented_control.h>
#include <nk/widgets/separator.h>
#include <nk/widgets/spinner.h>
#include <nk/widgets/split_view.h>
#include <nk/widgets/status_page.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/toast_overlay.h>
#include <nk/widgets/toolbar.h>
#include <nk/widgets/toolbar_view.h>
#include <nk/widgets/tooltip.h>
#include <nk/widgets/view_stack.h>
#include <nk/widgets/visual_effect_view.h>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

class FixedSizeWidget final : public nk::Widget {
public:
    [[nodiscard]] static std::shared_ptr<FixedSizeWidget> create(float width, float height) {
        return std::shared_ptr<FixedSizeWidget>(new FixedSizeWidget(width, height));
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*constraints*/) const override {
        return {width_, height_, width_, height_};
    }

private:
    FixedSizeWidget(float width, float height) : width_(width), height_(height) {}

    float width_ = 0.0F;
    float height_ = 0.0F;
};

nk::Widget* deepest_hit(nk::Widget& widget, nk::Point point) {
    if (!widget.is_visible() || !widget.hit_test(point)) {
        return nullptr;
    }
    const auto children = widget.children();
    for (auto iterator = children.rbegin(); iterator != children.rend(); ++iterator) {
        if (*iterator != nullptr) {
            if (auto* hit = deepest_hit(**iterator, point); hit != nullptr) {
                return hit;
            }
        }
    }
    return &widget;
}

bool dispatch_mouse_bubble(nk::Widget* target, const nk::MouseEvent& event) {
    for (auto* current = target; current != nullptr; current = current->parent()) {
        if (current->handle_mouse_event(event)) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("A retained overflow menu disconnects when its owner goes away", "[widgets][lifetime]") {
    std::shared_ptr<nk::Widget> owner;
    SECTION("Breadcrumb") {
        owner = nk::Breadcrumb::create();
    }
    SECTION("Tab bar") {
        owner = nk::TabBar::create();
    }
    REQUIRE_FALSE(owner->children().empty());
    auto menu = std::dynamic_pointer_cast<nk::ContextMenu>(owner->children().back());
    REQUIRE(menu);
    auto& activated = menu->on_item_activated();
    REQUIRE(activated.connection_count() == 1);
    int calls = 0;
    nk::ScopedConnection other(activated.connect([&](int) { ++calls; }));
    owner.reset();
    REQUIRE(menu->parent() == nullptr);
    REQUIRE(activated.connection_count() == 1);
    activated.emit(0);
    CHECK(calls == 1);
}

TEST_CASE("TabBar manages tabs and selection", "[widgets][tab_bar]") {
    auto bar = nk::TabBar::create();
    REQUIRE(bar->tab_count() == 0);
    REQUIRE(bar->selected_index() < 0);

    bar->append_tab("One");
    // The first appended tab becomes selected.
    REQUIRE(bar->tab_count() == 1);
    REQUIRE(bar->selected_index() == 0);

    bar->append_tab("Two");
    bar->append_tab("Three");
    REQUIRE(bar->tab_count() == 3);
    REQUIRE(bar->tab_label(2) == "Three");

    int changes = 0;
    int last = -1;
    auto conn = bar->on_selection_changed().connect([&](int index) {
        ++changes;
        last = index;
    });

    bar->set_selected_index(2);
    REQUIRE(bar->selected_index() == 2);
    REQUIRE(changes == 1);
    REQUIRE(last == 2);
    // Selecting the current tab does not re-emit.
    bar->set_selected_index(2);
    REQUIRE(changes == 1);

    bar->set_tab_label(0, "First");
    REQUIRE(bar->tab_label(0) == "First");

    bar->remove_tab(0);
    REQUIRE(bar->tab_count() == 2);

    bar->clear_tabs();
    REQUIRE(bar->tab_count() == 0);
    conn.disconnect();
}

std::string snapshot_text(nk::Widget& widget);

TEST_CASE("TabBar throws on out-of-range selection", "[widgets][tab_bar]") {
    auto bar = nk::TabBar::create();
    bar->append_tab("Only");
    REQUIRE_THROWS_AS(bar->set_selected_index(5), std::out_of_range);
    REQUIRE_THROWS_AS(bar->set_tab_icon(4, nk::SymbolicIcon::Add), std::out_of_range);
    REQUIRE_THROWS_AS(bar->set_tab_page(4, nk::Label::create("Missing")), std::out_of_range);
}

TEST_CASE("TabBar shows an icon, a page, a close button, and overflow", "[widgets][tab_bar]") {
    auto bar = nk::TabBar::create();
    bar->append_tab("One");
    bar->append_tab("Two");
    bar->append_tab("Six");
    const auto fitted = bar->measure(nk::Constraints::unbounded());
    const float each = fitted.natural_width / 3.0F;
    bar->allocate({0.0F, 0.0F, fitted.natural_width, fitted.natural_height});

    int changes = 0;
    int last = -1;
    auto connection = bar->on_selection_changed().connect([&](int index) {
        ++changes;
        last = index;
    });
    const auto click = [&](float x, float y) {
        bar->handle_mouse_event({.type = nk::MouseEvent::Type::Press, .x = x, .y = y, .button = 1});
        bar->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Release, .x = x, .y = y, .button = 1});
    };
    click(each * 1.5F, fitted.natural_height * 0.5F);
    CHECK(bar->selected_index() == 1);
    CHECK(changes == 1);
    CHECK(last == 1);

    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Home}));
    CHECK(bar->selected_index() == 0);
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::End}));
    CHECK(bar->selected_index() == 2);
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Left}));
    CHECK(bar->selected_index() == 1);

    CHECK(bar->tab_icon(0) == nk::SymbolicIcon::None);
    bar->set_tab_icon(0, nk::SymbolicIcon::Search);
    CHECK(bar->tab_icon(0) == nk::SymbolicIcon::Search);
    CHECK(bar->tab_label(0) == "One");

    auto alpha = nk::Label::create("Alpha");
    auto beta = nk::Label::create("Beta");
    bar->set_tab_page(0, alpha);
    bar->set_tab_page(1, beta);
    CHECK(bar->tab_page(0) == alpha.get());
    CHECK(alpha->parent() == bar.get());
    const auto with_pages = bar->measure(nk::Constraints::unbounded());
    bar->allocate({0.0F, 0.0F, with_pages.natural_width, with_pages.natural_height});
    CHECK_FALSE(alpha->is_visible());
    CHECK(beta->is_visible());
    CHECK(beta->allocation().y > 0.0F);
    CHECK(deepest_hit(*bar, {8.0F, beta->allocation().y + 4.0F}) == beta.get());
    CHECK_FALSE(bar->handle_mouse_event({.type = nk::MouseEvent::Type::Press,
                                         .x = 8.0F,
                                         .y = beta->allocation().y + 4.0F,
                                         .button = 1}));
    CHECK(bar->selected_index() == 1);
    CHECK(snapshot_text(*bar).find("Beta") != std::string::npos);
    CHECK(snapshot_text(*bar).find("One") != std::string::npos);
    CHECK(snapshot_text(*bar).find("Alpha") == std::string::npos);

    bar->set_selected_index(0);
    CHECK(alpha->is_visible());
    CHECK_FALSE(beta->is_visible());
    CHECK(snapshot_text(*bar).find("Alpha") != std::string::npos);

    bar->set_tab_page(0, nullptr);
    CHECK(bar->tab_page(0) == nullptr);
    CHECK(alpha->parent() == nullptr);
    bar->insert_tab(0, "Zero");
    CHECK(bar->tab_label(0) == "Zero");
    CHECK(bar->selected_index() == 1);
    connection.disconnect();

    auto closing = nk::TabBar::create();
    closing->append_tab("One");
    closing->append_tab("Two");
    closing->append_tab("Three");
    closing->set_tab_closable(0, true);
    closing->set_tab_closable(1, true);
    closing->set_tab_closable(2, true);
    const auto close_size = closing->measure(nk::Constraints::unbounded());
    closing->allocate({0.0F, 0.0F, close_size.natural_width + 20.0F, close_size.natural_height});
    int closed_last = 5;
    auto closed_connection =
        closing->on_selection_changed().connect([&](int index) { closed_last = index; });
    const float close_y = close_size.natural_height * 0.5F;
    const auto click_close = [&](float x) {
        closing->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Press, .x = x, .y = close_y, .button = 1});
        closing->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Release, .x = x, .y = close_y, .button = 1});
    };
    click_close(close_size.natural_width - 16.0F);
    CHECK(closing->tab_count() == 2);
    CHECK(closing->tab_label(1) == "Two");
    CHECK(closing->selected_index() == 0);
    CHECK(closed_last == 5);

    closing->set_selected_index(1);
    const auto two_tabs = closing->measure(nk::Constraints::unbounded());
    click_close(two_tabs.natural_width - 16.0F);
    CHECK(closing->tab_count() == 1);
    CHECK(closing->tab_label(0) == "One");
    CHECK(closing->selected_index() == 0);

    const auto one_tab = closing->measure(nk::Constraints::unbounded());
    click_close(one_tab.natural_width - 16.0F);
    CHECK(closing->tab_count() == 0);
    CHECK(closing->selected_index() < 0);
    CHECK(closed_last == -1);
    closed_connection.disconnect();

    auto overflow = nk::TabBar::create();
    overflow->append_tab("One");
    overflow->append_tab("Two");
    overflow->append_tab("Six");
    const float bar_height = overflow->measure(nk::Constraints::unbounded()).natural_height;
    overflow->allocate({10.0F, 20.0F, 1.0F, bar_height});
    int overflow_index = -1;
    auto overflow_connection =
        overflow->on_selection_changed().connect([&](int index) { overflow_index = index; });
    overflow->handle_mouse_event({.type = nk::MouseEvent::Type::Press,
                                  .x = 10.2F,
                                  .y = 20.0F + (bar_height * 0.5F),
                                  .button = 1});
    overflow->handle_mouse_event({.type = nk::MouseEvent::Type::Release,
                                  .x = 10.2F,
                                  .y = 20.0F + (bar_height * 0.5F),
                                  .button = 1});
    auto* menu = dynamic_cast<nk::ContextMenu*>(overflow->children().back().get());
    REQUIRE(menu != nullptr);
    CHECK(menu->is_open());
    CHECK(menu->item_count() == 3);
    CHECK(overflow->hit_test({10.5F, 20.0F + bar_height + 8.0F}));
    CHECK(menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK_FALSE(menu->is_open());
    CHECK(overflow->selected_index() == 1);
    CHECK(overflow_index == 1);
    overflow_connection.disconnect();
}

TEST_CASE("Expander toggles and emits on change only", "[widgets][expander]") {
    auto expander = nk::Expander::create("Details");
    REQUIRE(expander->title() == "Details");
    REQUIRE_FALSE(expander->is_expanded());

    int changes = 0;
    bool last = false;
    auto conn = expander->on_expanded_changed().connect([&](bool expanded) {
        ++changes;
        last = expanded;
    });

    expander->set_expanded(true);
    REQUIRE(expander->is_expanded());
    REQUIRE(changes == 1);
    REQUIRE(last);
    expander->set_expanded(true);
    REQUIRE(changes == 1);

    expander->set_child(nk::Label::create("Body"));
    expander->set_title("More");
    REQUIRE(expander->title() == "More");
    conn.disconnect();
}

TEST_CASE("Expander shows a subtitle and a suffix that does not toggle", "[widgets][expander]") {
    auto plain = nk::Expander::create("Storage");
    const auto plain_height = plain->measure(nk::Constraints::unbounded()).natural_height;
    CHECK(plain->subtitle().empty());
    CHECK(plain->suffix() == nullptr);

    auto expander = nk::Expander::create("Storage");
    expander->set_subtitle("12 GB available");
    CHECK(expander->subtitle() == "12 GB available");
    CHECK(expander->accessible() != nullptr);
    CHECK(expander->accessible()->description() == "12 GB available");
    CHECK(expander->measure(nk::Constraints::unbounded()).natural_height > plain_height);

    auto suffix = FixedSizeWidget::create(48.0F, 20.0F);
    expander->set_suffix(suffix);
    CHECK(expander->suffix() == suffix.get());
    CHECK(suffix->parent() == expander.get());

    auto body = nk::Label::create("Files");
    expander->set_child(body);
    expander->set_expanded(true);
    const auto fitted = expander->measure(nk::Constraints::unbounded());
    expander->allocate({0.0F, 0.0F, 320.0F, fitted.natural_height});
    CHECK(suffix->allocation().right() <= expander->allocation().right());
    CHECK(suffix->allocation().y < body->allocation().y);
    CHECK(body->is_visible());
    CHECK(body->allocation().y > suffix->allocation().bottom());

    const auto painted = snapshot_text(*expander);
    CHECK(painted.find("Storage") != std::string::npos);
    CHECK(painted.find("12 GB available") != std::string::npos);

    int changes = 0;
    auto connection = expander->on_expanded_changed().connect([&](bool) { ++changes; });
    expander->handle_mouse_event({.type = nk::MouseEvent::Type::Press,
                                  .x = suffix->allocation().x + 4.0F,
                                  .y = suffix->allocation().y + 4.0F,
                                  .button = 1});
    expander->handle_mouse_event({.type = nk::MouseEvent::Type::Release,
                                  .x = suffix->allocation().x + 4.0F,
                                  .y = suffix->allocation().y + 4.0F,
                                  .button = 1});
    CHECK(changes == 0);
    CHECK(expander->is_expanded());
    CHECK(deepest_hit(*expander, {suffix->allocation().x + 4.0F, suffix->allocation().y + 4.0F}) ==
          suffix.get());

    expander->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 48.0F, .y = 10.0F, .button = 1});
    expander->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 48.0F, .y = 10.0F, .button = 1});
    CHECK(changes == 1);
    CHECK_FALSE(expander->is_expanded());
    CHECK_FALSE(body->is_visible());

    CHECK(expander->handle_key_event(
        {.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(expander->is_expanded());
    expander->set_subtitle("");
    CHECK(expander->subtitle().empty());
    CHECK(expander->measure(nk::Constraints::unbounded()).minimum_height ==
          Catch::Approx(plain->measure(nk::Constraints::unbounded()).minimum_height));
    connection.disconnect();
}

TEST_CASE("SplitView clamps the divider position and emits on change", "[widgets][split_view]") {
    auto split = nk::SplitView::create(nk::Orientation::Vertical);
    REQUIRE(split->orientation() == nk::Orientation::Vertical);

    split->set_start_child(nk::Label::create("start"));
    split->set_end_child(nk::Label::create("end"));

    int changes = 0;
    auto conn = split->on_position_changed().connect([&](float) { ++changes; });

    split->set_position(0.25F);
    REQUIRE(split->position() == Catch::Approx(0.25F));
    REQUIRE(changes == 1);

    // Clamped into [0, 1].
    split->set_position(2.0F);
    REQUIRE(split->position() == Catch::Approx(1.0F));
    split->set_position(-1.0F);
    REQUIRE(split->position() == Catch::Approx(0.0F));
    conn.disconnect();
}

TEST_CASE("BreakpointBin publishes allocation-dependent state", "[layout][breakpoint]") {
    auto bin = nk::BreakpointBin::create();
    auto breakpoint = nk::Breakpoint::create({
        .min_width = std::nullopt,
        .max_width = 400.0F,
        .min_height = std::nullopt,
        .max_height = std::nullopt,
    });
    bin->set_child(nk::Label::create("Adaptive"));
    bin->add_breakpoint(breakpoint);

    std::vector<bool> changes;
    auto connection =
        breakpoint->on_active_changed().connect([&](bool active) { changes.push_back(active); });
    bin->allocate({0.0F, 0.0F, 600.0F, 400.0F});
    CHECK_FALSE(breakpoint->is_active());
    bin->allocate({0.0F, 0.0F, 360.0F, 400.0F});
    CHECK(breakpoint->is_active());
    bin->allocate({0.0F, 0.0F, 700.0F, 400.0F});
    CHECK_FALSE(breakpoint->is_active());
    CHECK(changes == std::vector<bool>{true, false});
    bin->remove_breakpoint(*breakpoint);
    CHECK(bin->breakpoints().empty());
    connection.disconnect();
}

TEST_CASE("Clamp centers content within its maximum size", "[widgets][clamp]") {
    auto clamp = nk::Clamp::create();
    auto content = nk::Label::create("Readable content");
    clamp->set_child(content);
    clamp->set_maximum_size(600.0F);
    clamp->set_tightening_threshold(400.0F);
    clamp->set_scales_with_text(false);
    clamp->allocate({0.0F, 0.0F, 1000.0F, 300.0F});

    CHECK(clamp->child() == content.get());
    CHECK(clamp->maximum_size() == Catch::Approx(600.0F));
    CHECK(content->allocation().width == Catch::Approx(600.0F));
    CHECK(content->allocation().x == Catch::Approx(200.0F));
}

TEST_CASE("NavigationSplitView switches between sidebar and content",
          "[widgets][navigation_split_view]") {
    auto split = nk::NavigationSplitView::create();
    auto sidebar = nk::Label::create("Sidebar");
    auto content = nk::Label::create("Content");
    split->set_sidebar(sidebar);
    split->set_content(content);
    split->set_min_sidebar_width(200.0F);
    split->set_max_sidebar_width(300.0F);
    split->set_sidebar_width_fraction(0.4F);
    split->allocate({0.0F, 0.0F, 800.0F, 500.0F});
    CHECK(sidebar->is_visible());
    CHECK(content->is_visible());
    CHECK(sidebar->allocation().width == Catch::Approx(300.0F));

    split->set_collapsed(true);
    split->set_show_content(false);
    split->allocate({0.0F, 0.0F, 360.0F, 500.0F});
    CHECK(sidebar->is_visible());
    CHECK_FALSE(content->is_visible());
    split->set_show_content(true);
    split->allocate({0.0F, 0.0F, 360.0F, 500.0F});
    CHECK_FALSE(sidebar->is_visible());
    CHECK(content->is_visible());
    CHECK(content->allocation().width == Catch::Approx(360.0F));
}

TEST_CASE("NavigationSplitView drives the bound headerbar back button",
          "[widgets][navigation_split_view]") {
    auto split = nk::NavigationSplitView::create();
    auto bar = nk::Headerbar::create("Mail");
    bar->set_show_back_button(true);
    split->bind_headerbar(*bar);
    CHECK_FALSE(bar->shows_back_button());

    split->set_collapsed(true);
    CHECK_FALSE(bar->shows_back_button());
    split->set_show_content(true);
    CHECK(bar->shows_back_button());

    bar->on_back_requested().emit();
    CHECK_FALSE(split->shows_content());
    CHECK_FALSE(bar->shows_back_button());

    split->set_show_content(true);
    CHECK(bar->shows_back_button());
    split->set_collapsed(false);
    CHECK_FALSE(bar->shows_back_button());

    auto other = nk::Headerbar::create("Other");
    split->bind_headerbar(*other);
    CHECK(bar->shows_back_button());
    CHECK_FALSE(other->shows_back_button());
    split->unbind_headerbar();
    CHECK_FALSE(other->shows_back_button());
}

TEST_CASE("NavigationSplitView hides the sidebar in the expanded layout",
          "[widgets][navigation_split_view]") {
    auto split = nk::NavigationSplitView::create();
    auto sidebar = nk::Label::create("Sidebar");
    auto content = nk::Label::create("Content");
    split->set_sidebar(sidebar);
    split->set_content(content);
    split->set_min_sidebar_width(200.0F);
    split->set_max_sidebar_width(300.0F);
    split->set_sidebar_width_fraction(0.4F);
    CHECK(split->shows_sidebar());

    int sidebar_changes = 0;
    auto connection = split->on_show_sidebar_changed().connect(
        [&](bool shown) { sidebar_changes += shown ? 1 : -1; });

    split->set_show_sidebar(false);
    split->allocate({0.0F, 0.0F, 800.0F, 500.0F});
    CHECK_FALSE(split->shows_sidebar());
    CHECK(sidebar_changes == -1);
    CHECK_FALSE(sidebar->is_visible());
    CHECK(content->is_visible());
    CHECK(content->allocation().x == Catch::Approx(0.0F));
    CHECK(content->allocation().width == Catch::Approx(800.0F));

    split->set_show_sidebar(true);
    split->allocate({0.0F, 0.0F, 800.0F, 500.0F});
    CHECK(sidebar->is_visible());
    CHECK(sidebar->allocation().width == Catch::Approx(300.0F));
    CHECK(sidebar_changes == 0);

    // Compact navigation still presents the sidebar, independent of the
    // expanded-layout preference.
    split->set_show_sidebar(false);
    split->set_collapsed(true);
    split->set_show_content(false);
    split->allocate({0.0F, 0.0F, 360.0F, 500.0F});
    CHECK(sidebar->is_visible());
    CHECK_FALSE(content->is_visible());
    connection.disconnect();
}

TEST_CASE("OverlaySplitView overlays and dismisses its sidebar", "[widgets][overlay_split_view]") {
    auto split = nk::OverlaySplitView::create();
    auto sidebar = nk::Label::create("Tools");
    auto content = nk::Label::create("Document");
    split->set_sidebar(sidebar);
    split->set_content(content);
    split->set_sidebar_width(260.0F);
    split->set_collapsed(true);
    split->allocate({0.0F, 0.0F, 420.0F, 500.0F});
    CHECK(sidebar->is_visible());
    CHECK(sidebar->allocation().width == Catch::Approx(260.0F));
    CHECK(content->allocation().width == Catch::Approx(420.0F));

    split->set_show_sidebar(false);
    split->allocate({0.0F, 0.0F, 420.0F, 500.0F});
    CHECK_FALSE(sidebar->is_visible());
    CHECK_FALSE(split->shows_sidebar());
}

TEST_CASE("Toolbar overflows items that do not fit and moves focus with arrows",
          "[widgets][toolbar]") {
    auto bar = nk::Toolbar::create();
    CHECK(bar->is_focusable());
    auto first = nk::Button::create("One");
    auto second = nk::Button::create("Two");
    auto third = nk::Button::create("Three");
    CHECK(first->is_focusable());
    bar->add_item(first);
    bar->add_separator();
    bar->add_item(second);
    bar->add_item(third);
    CHECK_FALSE(first->is_focusable());

    int first_clicks = 0;
    int second_clicks = 0;
    int third_clicks = 0;
    auto first_connection = first->on_clicked().connect([&] { ++first_clicks; });
    auto second_connection = second->on_clicked().connect([&] { ++second_clicks; });
    auto third_connection = third->on_clicked().connect([&] { ++third_clicks; });

    const auto fitted = bar->measure(nk::Constraints::unbounded());
    bar->allocate({0.0F, 0.0F, fitted.natural_width + 40.0F, fitted.natural_height});
    CHECK(first->parent() == bar.get());
    CHECK(second->parent() == bar.get());
    CHECK(third->parent() == bar.get());

    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Right}));
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(first_clicks == 1);
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Right}));
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(second_clicks == 1);
    CHECK(first_clicks == 1);
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::End}));
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Space}));
    CHECK(third_clicks == 1);
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Home}));
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(first_clicks == 2);

    bar->allocate({10.0F, 20.0F, 48.0F, fitted.natural_height});
    CHECK(first->parent() != bar.get());
    CHECK(second->parent() == first->parent());
    CHECK(third->parent() == first->parent());
    CHECK(first->is_focusable());
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::End}));
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    nk::Popover* popover = nullptr;
    for (const auto& child : bar->children()) {
        popover = dynamic_cast<nk::Popover*>(child.get());
        if (popover != nullptr) {
            break;
        }
    }
    REQUIRE(popover != nullptr);
    CHECK(popover->is_open());
    CHECK(bar->hit_test({0.0F, 400.0F}));
    CHECK(
        second->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(second_clicks == 2);
    CHECK(bar->children().size() >= 1);

    bool opened_from_pointer = false;
    popover->dismiss();
    const float mid_y = 20.0F + (fitted.natural_height * 0.5F);
    for (float x = 10.0F; x < 58.0F && !popover->is_open(); x += 4.0F) {
        bar->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Press, .x = x, .y = mid_y, .button = 1});
        bar->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Release, .x = x, .y = mid_y, .button = 1});
        opened_from_pointer = popover->is_open();
    }
    CHECK(opened_from_pointer);

    bar->allocate({0.0F, 0.0F, fitted.natural_width + 40.0F, fitted.natural_height});
    CHECK_FALSE(popover->is_open());
    CHECK(first->parent() == bar.get());
    CHECK_FALSE(first->is_focusable());

    bar->clear_items();
    CHECK(first->parent() == nullptr);
    CHECK(first->is_focusable());
    CHECK_FALSE(
        bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Right}));
    first_connection.disconnect();
    second_connection.disconnect();
    third_connection.disconnect();
}

TEST_CASE("ToolbarView coordinates page bars and edge extension", "[widgets][toolbar_view]") {
    auto view = nk::ToolbarView::create();
    auto top = nk::Label::create("Top");
    auto bottom = nk::Label::create("Bottom");
    auto content = nk::Label::create("Content");
    view->set_content(content);
    view->add_top_bar(top);
    view->add_bottom_bar(bottom);
    view->set_top_bar_style(nk::ToolbarStyle::Raised);
    view->set_bottom_bar_style(nk::ToolbarStyle::RaisedBorder);
    view->allocate({0.0F, 0.0F, 600.0F, 400.0F});

    CHECK(view->content() == content.get());
    CHECK(view->top_bars().size() == 1);
    CHECK(view->bottom_bars().size() == 1);
    CHECK(view->top_bar_height() > 0.0F);
    CHECK(view->bottom_bar_height() > 0.0F);
    CHECK(content->allocation().y == Catch::Approx(view->top_bar_height()));

    view->set_extend_content_to_top_edge(true);
    view->set_extend_content_to_bottom_edge(true);
    view->allocate({0.0F, 0.0F, 600.0F, 400.0F});
    CHECK(content->allocation().y == Catch::Approx(0.0F));
    CHECK(content->allocation().height == Catch::Approx(400.0F));
}

TEST_CASE("ToolbarView paint layers do not block content input", "[widgets][toolbar_view][input]") {
    SECTION("button clicks reach content") {
        auto view = nk::ToolbarView::create();
        auto top = nk::Label::create("Top");
        auto button = nk::Button::create("Activate");
        bool activated = false;
        auto connection = button->on_clicked().connect([&] { activated = true; });
        view->set_content(button);
        view->add_top_bar(top);
        view->allocate({0.0F, 0.0F, 320.0F, 240.0F});

        const nk::Point point{120.0F, 120.0F};
        auto* target = deepest_hit(*view, point);
        REQUIRE(target == button.get());
        REQUIRE(dispatch_mouse_bubble(
            target,
            {.type = nk::MouseEvent::Type::Press, .x = point.x, .y = point.y, .button = 1}));
        REQUIRE(dispatch_mouse_bubble(
            target,
            {.type = nk::MouseEvent::Type::Release, .x = point.x, .y = point.y, .button = 1}));
        CHECK(activated);
        connection.disconnect();
    }

    SECTION("scroll events reach content") {
        auto view = nk::ToolbarView::create();
        auto scroll = nk::ScrollArea::create();
        scroll->set_content(FixedSizeWidget::create(300.0F, 800.0F));
        view->set_content(scroll);
        view->add_top_bar(nk::Label::create("Top"));
        view->allocate({0.0F, 0.0F, 320.0F, 240.0F});

        const nk::Point point{120.0F, 120.0F};
        auto* target = deepest_hit(*view, point);
        REQUIRE(target != nullptr);
        REQUIRE(dispatch_mouse_bubble(target,
                                      {.type = nk::MouseEvent::Type::Scroll,
                                       .x = point.x,
                                       .y = point.y,
                                       .scroll_dy = -1.0F}));
        CHECK(scroll->v_offset() > 0.0F);
    }
}

TEST_CASE("Preferences compose accessible rows, groups, and clamped pages",
          "[widgets][preferences][accessibility]") {
    auto row = nk::PreferencesRow::create("Dark Style", "Follow the system appearance");
    auto suffix = nk::Label::create("System");
    row->set_suffix(suffix);
    row->set_activatable(true);
    bool activated = false;
    auto connection = row->on_activated().connect([&] { activated = true; });
    REQUIRE(row->accessible() != nullptr);
    CHECK(row->accessible()->role() == nk::AccessibleRole::Button);
    REQUIRE(row->accessible()->perform_action(nk::AccessibleAction::Activate));
    CHECK(activated);

    auto group = nk::PreferencesGroup::create("Appearance");
    group->add(row);
    auto page = nk::PreferencesPage::create("Preferences", "Configure the application");
    page->add(group);
    page->allocate({0.0F, 0.0F, 1000.0F, 700.0F});
    CHECK(page->groups().size() == 1);
    CHECK(group->rows().size() == 1);
    CHECK(group->allocation().width == Catch::Approx(720.0F));
    CHECK(row->suffix() == suffix.get());
    connection.disconnect();
}

TEST_CASE("Banner, status page, and toast overlay expose GNOME feedback patterns",
          "[widgets][feedback]") {
    auto banner = nk::Banner::create("Network connection lost");
    banner->set_button_label("Retry");
    bool retried = false;
    auto banner_connection = banner->on_button_clicked().connect([&] { retried = true; });
    REQUIRE(banner->accessible() != nullptr);
    REQUIRE(banner->accessible()->perform_action(nk::AccessibleAction::Activate));
    CHECK(retried);
    banner->set_revealed(false);
    CHECK_FALSE(banner->is_visible());
    CHECK_FALSE(banner->is_revealed());

    auto status = nk::StatusPage::create("No Documents", "Open a document to get started");
    auto icon = FixedSizeWidget::create(48.0F, 48.0F);
    auto action = nk::Label::create("Open…");
    status->set_icon(icon);
    status->set_action(action);
    status->allocate({0.0F, 0.0F, 800.0F, 600.0F});
    CHECK(status->icon() == icon.get());
    CHECK(status->action() == action.get());
    CHECK(icon->allocation().bottom() < action->allocation().y);
    CHECK(action->allocation().width > 0.0F);

    auto form = FixedSizeWidget::create(180.0F, 36.0F);
    const auto before_content = status->measure(nk::Constraints::unbounded()).natural_height;
    status->set_content(form);
    CHECK(status->content() == form.get());
    CHECK(form->parent() == status.get());
    CHECK(status->measure(nk::Constraints::unbounded()).natural_height > before_content);
    status->allocate({0.0F, 0.0F, 800.0F, 600.0F});
    CHECK(form->allocation().y >= action->allocation().bottom());
    CHECK(form->allocation().width > action->allocation().width);
    CHECK(deepest_hit(*status, {form->allocation().x + 8.0F, form->allocation().y + 8.0F}) ==
          form.get());
    status->set_content(nullptr);
    CHECK(status->content() == nullptr);
    CHECK(form->parent() == nullptr);
    CHECK(status->measure(nk::Constraints::unbounded()).natural_height ==
          Catch::Approx(before_content));

    auto overlay = nk::ToastOverlay::create();
    auto content = nk::Label::create("Document");
    overlay->set_child(content);
    overlay->add_toast(
        {.title = "Saved", .action_label = {}, .priority = nk::ToastPriority::Normal});
    overlay->add_toast(
        {.title = "Connection Lost", .action_label = "Retry", .priority = nk::ToastPriority::High});
    REQUIRE(overlay->current_toast() != nullptr);
    CHECK(overlay->current_toast()->title == "Connection Lost");
    CHECK(overlay->toast_count() == 2);
    std::string action_title;
    auto action_connection = overlay->on_action().connect([&](std::string_view title) {
        action_title = std::string(title);
        overlay->dismiss_current();
    });
    REQUIRE(overlay->accessible() != nullptr);
    REQUIRE(
        overlay->children().back()->accessible()->perform_action(nk::AccessibleAction::Activate));
    CHECK(action_title == "Connection Lost");
    REQUIRE(overlay->current_toast() != nullptr);
    CHECK(overlay->current_toast()->title == "Saved");
    CHECK(overlay->toast_count() == 1);
    overlay->dismiss_all();
    CHECK(overlay->current_toast() == nullptr);
    CHECK(overlay->child() == content.get());
    banner_connection.disconnect();
}

TEST_CASE("ToastOverlay automatically dismisses transient feedback", "[widgets][feedback]") {
    nk::EventLoop event_loop;
    auto overlay = nk::ToastOverlay::create();
    overlay->add_toast({
        .title = "Saved",
        .action_label = {},
        .priority = nk::ToastPriority::Normal,
        .timeout = std::chrono::milliseconds::zero(),
    });

    CHECK(overlay->toast_count() == 1);
    REQUIRE(event_loop.poll());
    CHECK(overlay->toast_count() == 0);
}

TEST_CASE("ToastOverlay identifies the action and pauses while hovered", "[widgets][feedback]") {
    nk::EventLoop event_loop;
    auto overlay = nk::ToastOverlay::create();
    overlay->allocate({0.0F, 0.0F, 640.0F, 480.0F});
    std::string acted;
    [[maybe_unused]] auto connection = overlay->on_action().connect(
        [&acted](std::string_view title) { acted = std::string(title); });

    overlay->add_toast({.title = "Saved", .action_label = {}});
    CHECK_FALSE(
        overlay->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(overlay->toast_count() == 1);
    CHECK(
        overlay->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape}));
    CHECK(overlay->toast_count() == 0);
    CHECK(acted.empty());

    overlay->add_toast({.title = "Saved", .action_label = {}});
    overlay->add_toast(
        {.title = "Connection Lost", .action_label = "Retry", .priority = nk::ToastPriority::High});
    CHECK(
        overlay->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Space}));
    CHECK(acted == "Connection Lost");
    REQUIRE(overlay->current_toast() != nullptr);
    CHECK(overlay->current_toast()->title == "Saved");

    overlay->dismiss_all();
    overlay->add_toast({
        .title = "Syncing",
        .action_label = {},
        .timeout = std::chrono::milliseconds{80},
    });
    auto* surface = overlay->children().back().get();
    REQUIRE(surface != nullptr);
    surface->handle_mouse_event({.type = nk::MouseEvent::Type::Enter, .x = 320.0F, .y = 430.0F});
    std::this_thread::sleep_for(std::chrono::milliseconds{120});
    event_loop.poll();
    CHECK(overlay->toast_count() == 1);
    surface->handle_mouse_event({.type = nk::MouseEvent::Type::Leave, .x = 0.0F, .y = 0.0F});
    std::this_thread::sleep_for(std::chrono::milliseconds{120});
    REQUIRE(event_loop.poll());
    CHECK(overlay->toast_count() == 0);
}

TEST_CASE("InfoBar round-trips message, severity, and closable", "[widgets][info_bar]") {
    auto bar = nk::InfoBar::create("Saved", nk::InfoBarSeverity::Success);
    REQUIRE(bar->message() == "Saved");
    REQUIRE(bar->severity() == nk::InfoBarSeverity::Success);
    REQUIRE(bar->is_closable());
    REQUIRE(bar->accessible() != nullptr);
    CHECK(bar->accessible()->role() == nk::AccessibleRole::Status);
    CHECK(bar->accessible()->name() == "Saved");
    CHECK(bar->accessible()->description() == "Success");

    bar->set_message("Failed");
    bar->set_severity(nk::InfoBarSeverity::Error);
    bar->set_closable(false);
    REQUIRE(bar->message() == "Failed");
    REQUIRE(bar->severity() == nk::InfoBarSeverity::Error);
    REQUIRE_FALSE(bar->is_closable());
    CHECK(bar->accessible()->name() == "Failed");
    CHECK(bar->accessible()->description() == "Error");

    auto info = nk::InfoBar::create();
    CHECK(info->accessible()->description() == "Info");
    info->set_severity(nk::InfoBarSeverity::Warning);
    CHECK(info->accessible()->description() == "Warning");
}

TEST_CASE("Breadcrumb builds, extends, and truncates its path", "[widgets][breadcrumb]") {
    auto crumb = nk::Breadcrumb::create();
    crumb->set_path({"Home", "Projects", "NodalKit"});
    REQUIRE(crumb->depth() == 3);
    REQUIRE(crumb->segment(0) == "Home");
    REQUIRE(crumb->segment(2) == "NodalKit");

    crumb->push("src");
    REQUIRE(crumb->depth() == 4);
    REQUIRE(crumb->segment(3) == "src");

    crumb->pop_to(2);
    REQUIRE(crumb->depth() == 2);
    REQUIRE(crumb->segment(1) == "Projects");
}

TEST_CASE("Breadcrumb activates from the keyboard and overflows a long path",
          "[widgets][breadcrumb]") {
    auto crumb = nk::Breadcrumb::create();
    REQUIRE(crumb->accessible() != nullptr);
    CHECK(crumb->accessible()->role() == nk::AccessibleRole::Navigation);
    CHECK(crumb->accessible()->name() == "Breadcrumb");
    CHECK(nk::atspi_role_name("navigation") == "landmark");

    crumb->set_path({"Home"});
    CHECK_FALSE(
        crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Right}));
    CHECK_FALSE(
        crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));

    crumb->set_path({"Home", "Projects", "NodalKit"});
    int index = -1;
    int calls = 0;
    auto connection = crumb->on_navigate().connect([&](std::size_t segment) {
        index = static_cast<int>(segment);
        ++calls;
    });
    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Right}));
    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(index == 0);
    CHECK(calls == 1);
    CHECK(crumb->depth() == 3);
    CHECK(crumb->segment(2) == "NodalKit");

    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::End}));
    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Space}));
    CHECK(index == 1);
    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Home}));
    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Right}));
    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Left}));
    CHECK(crumb->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(index == 0);
    CHECK(crumb->depth() == 3);

    const auto fitted = crumb->measure(nk::Constraints::unbounded());
    crumb->allocate({0.0F, 0.0F, fitted.natural_width + 40.0F, fitted.natural_height});
    index = -1;
    const float click_y = fitted.natural_height * 0.5F;
    for (float x = 1.0F; x < fitted.natural_width && index < 0; x += 4.0F) {
        crumb->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Press, .x = x, .y = click_y, .button = 1});
        crumb->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Release, .x = x, .y = click_y, .button = 1});
    }
    CHECK(index == 0);
    CHECK(crumb->depth() == 3);
    connection.disconnect();

    auto overflow = nk::Breadcrumb::create();
    overflow->set_path({"Alpha", "Beta", "Gamma"});
    const float bar_height = overflow->measure(nk::Constraints::unbounded()).natural_height;
    overflow->allocate({10.0F, 20.0F, 40.0F, bar_height});
    int picked = -1;
    auto overflow_connection = overflow->on_navigate().connect(
        [&](std::size_t segment) { picked = static_cast<int>(segment); });
    auto* menu = dynamic_cast<nk::ContextMenu*>(overflow->children().back().get());
    REQUIRE(menu != nullptr);
    const float mid_y = 20.0F + (bar_height * 0.5F);
    bool opened = false;
    for (float x = 11.0F; x < 49.0F; x += 4.0F) {
        overflow->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Press, .x = x, .y = mid_y, .button = 1});
        overflow->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Release, .x = x, .y = mid_y, .button = 1});
        if (menu->is_open()) {
            opened = true;
            break;
        }
    }
    CHECK(opened);
    CHECK(menu->item_count() == 2);
    bool menu_hit = false;
    for (float y = 20.0F + bar_height + 4.0F; y < 20.0F + bar_height + 80.0F && !menu_hit;
         y += 8.0F) {
        for (float x = 10.0F; x < 180.0F; x += 12.0F) {
            const nk::Point point{x, y};
            if (!overflow->allocation().contains(point) && overflow->hit_test(point)) {
                menu_hit = true;
                break;
            }
        }
    }
    CHECK(menu_hit);
    CHECK(menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK_FALSE(menu->is_open());
    CHECK(picked == 1);
    CHECK(overflow->depth() == 3);
    CHECK(overflow->segment(0) == "Alpha");
    CHECK(overflow->segment(2) == "Gamma");
    overflow_connection.disconnect();
}

TEST_CASE("ContextMenu returns focus to the widget that was active", "[widgets][context_menu]") {
    nk::Window window({.title = "Context menu focus", .width = 320, .height = 240});
    auto root = nk::Box::create(nk::Orientation::Vertical, 0.0F);
    auto button = nk::Button::create("Edit");
    auto menu = nk::ContextMenu::create();
    menu->add_item("Cut");
    root->append(button);
    root->append(menu);
    window.set_child(root);

    button->grab_focus();
    REQUIRE(nk::has_flag(button->state_flags(), nk::StateFlags::Focused));

    menu->show_at({12.0F, 12.0F});
    CHECK(menu->is_open());
    CHECK(nk::has_flag(menu->state_flags(), nk::StateFlags::Focused));
    CHECK_FALSE(nk::has_flag(button->state_flags(), nk::StateFlags::Focused));

    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape});
    CHECK_FALSE(menu->is_open());
    CHECK(nk::has_flag(button->state_flags(), nk::StateFlags::Focused));
    CHECK_FALSE(nk::has_flag(menu->state_flags(), nk::StateFlags::Focused));
}

TEST_CASE("MenuButton closes when focus moves away", "[widgets][menu_button]") {
    nk::Application app(0, nullptr);
    nk::Window window({.title = "Menu button", .width = 320, .height = 240});
    auto root = nk::Box::create(nk::Orientation::Vertical, 8.0F);
    auto menu_button = nk::MenuButton::create("File");
    menu_button->set_items({nk::NativeMenuItem::action("Quit", "app.quit")});
    auto other = nk::Button::create("Other");
    root->append(menu_button);
    root->append(other);
    window.set_child(root);
    menu_button->allocate({8.0F, 8.0F, 140.0F, 36.0F});

    menu_button->grab_focus();
    REQUIRE(menu_button->handle_key_event(
        {.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(menu_button->is_open());
    CHECK(nk::has_flag(menu_button->state_flags(), nk::StateFlags::Focused) == false);

    other->grab_focus();
    REQUIRE(app.event_loop().poll());
    CHECK_FALSE(menu_button->is_open());
    CHECK(nk::has_flag(other->state_flags(), nk::StateFlags::Focused));
}

TEST_CASE("ContextMenu manages items and starts closed", "[widgets][context_menu]") {
    auto menu = nk::ContextMenu::create();
    REQUIRE(menu->item_count() == 0);
    REQUIRE_FALSE(menu->is_open());

    menu->add_item("Cut");
    menu->add_item("Copy");
    menu->add_separator();
    menu->add_item("Paste");
    REQUIRE(menu->item_count() == 4);

    menu->dismiss();
    REQUIRE_FALSE(menu->is_open());

    menu->clear();
    REQUIRE(menu->item_count() == 0);
}

TEST_CASE("Popover starts closed and accepts content", "[widgets][popover]") {
    auto popover = nk::Popover::create();
    REQUIRE_FALSE(popover->is_open());
    popover->set_child(nk::Label::create("content"));
    popover->dismiss();
    REQUIRE_FALSE(popover->is_open());
}

TEST_CASE("Popover flips inside the window and activates its content", "[widgets][popover]") {
    nk::Application app(0, nullptr);
    nk::Window window({.title = "Popover", .width = 320, .height = 240});
    auto anchor = nk::Button::create("Anchor");
    auto action = nk::Button::create("Do it");
    auto popover = nk::Popover::create();
    popover->set_child(action);
    auto root = nk::Box::create(nk::Orientation::Vertical, 0.0F);
    root->append(anchor);
    root->append(popover);
    window.set_child(root);
    window.present();
    REQUIRE(app.event_loop().poll());

    anchor->grab_focus();
    popover->set_anchor(*anchor);
    popover->show();
    CHECK(popover->is_open());
    CHECK(action->allocation().y >= anchor->allocation().bottom());
    CHECK(nk::has_flag(action->state_flags(), nk::StateFlags::Focused));

    int clicks = 0;
    [[maybe_unused]] auto connection = action->on_clicked().connect([&clicks] { ++clicks; });
    const auto action_center = nk::Point{
        action->allocation().x + (action->allocation().width * 0.5F),
        action->allocation().y + (action->allocation().height * 0.5F),
    };
    CHECK(popover->handle_mouse_event({.type = nk::MouseEvent::Type::Press,
                                       .x = action_center.x,
                                       .y = action_center.y,
                                       .button = 1}));
    CHECK(popover->handle_mouse_event({.type = nk::MouseEvent::Type::Release,
                                       .x = action_center.x,
                                       .y = action_center.y,
                                       .button = 1}));
    CHECK(clicks == 1);

    CHECK(
        popover->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape}));
    CHECK_FALSE(popover->is_open());
    CHECK(nk::has_flag(anchor->state_flags(), nk::StateFlags::Focused));

    popover->show_at({160.0F, 220.0F});
    CHECK(action->allocation().bottom() < 220.0F);
    popover->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 8.0F, .y = 8.0F, .button = 1});
    CHECK_FALSE(popover->is_open());
}

namespace {

struct PaintedShape {
    nk::Rect bounds{};
    nk::Color color{};

    bool operator==(const PaintedShape&) const = default;
};

void collect_rounded_rects(const nk::RenderNode& node, std::vector<PaintedShape>& out) {
    if (node.kind() == nk::RenderNodeKind::RoundedRect) {
        const auto& rounded = static_cast<const nk::RoundedRectNode&>(node);
        out.push_back({node.bounds(), rounded.color()});
    }
    for (const auto& child : node.children()) {
        if (child) {
            collect_rounded_rects(*child, out);
        }
    }
}

std::vector<PaintedShape> paint_rounded_rects(nk::Widget& widget, nk::Rect allocation) {
    widget.allocate(allocation);
    nk::SnapshotContext snapshot;
    widget.snapshot(snapshot);
    auto root = snapshot.take_root();
    std::vector<PaintedShape> shapes;
    if (root) {
        collect_rounded_rects(*root, shapes);
    }
    return shapes;
}

void pump(nk::EventLoop& loop, std::chrono::milliseconds duration) {
    const auto deadline = std::chrono::steady_clock::now() + duration;
    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
        loop.poll();
    }
}

int timer_count(const nk::EventLoop& loop, std::string_view label) {
    int count = 0;
    for (const auto& event : loop.debug_trace_events()) {
        if (event.source_label == label) {
            ++count;
        }
    }
    return count;
}

bool pump_until(nk::EventLoop& loop,
                std::chrono::milliseconds budget,
                const std::function<bool()>& done) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (std::chrono::steady_clock::now() < deadline) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
        loop.poll();
    }
    return done();
}

} // namespace

TEST_CASE("ProgressBar round-trips fraction including indeterminate", "[widgets][progress_bar]") {
    auto bar = nk::ProgressBar::create();
    bar->set_fraction(0.5F);
    REQUIRE(bar->fraction() == Catch::Approx(0.5F));

    // A negative fraction marks the bar indeterminate.
    bar->set_fraction(-1.0F);
    REQUIRE(bar->fraction() < 0.0F);

    // pulse() advances the indeterminate animation without crashing.
    bar->pulse();
}

TEST_CASE("Spinner round-trips spinning state and diameter", "[widgets][spinner]") {
    auto spinner = nk::Spinner::create();
    spinner->set_spinning(true);
    REQUIRE(spinner->is_spinning());
    spinner->set_spinning(false);
    REQUIRE_FALSE(spinner->is_spinning());

    spinner->set_diameter(48.0F);
    REQUIRE(spinner->diameter() == Catch::Approx(48.0F));
}

TEST_CASE("Spinner snapshot does not advance the indicator", "[widgets][spinner][motion]") {
    auto spinner = nk::Spinner::create();
    const nk::Rect allocation{0.0F, 0.0F, 32.0F, 32.0F};
    const auto first = paint_rounded_rects(*spinner, allocation);
    const auto second = paint_rounded_rects(*spinner, allocation);
    REQUIRE_FALSE(first.empty());
    REQUIRE(first == second);
}

TEST_CASE("Spinner clock stops for hide, detach, and a hidden window",
          "[widgets][spinner][motion]") {
    nk::Application app(0, nullptr);
    app.set_system_preferences_observation_enabled(false);
    nk::ThemeSelection motion;
    motion.motion_policy = nk::MotionPolicy::Normal;
    app.set_theme_selection(motion);
    nk::Window window({.title = "Spinner motion", .width = 320, .height = 240});
    auto spinner = nk::Spinner::create();
    window.set_child(spinner);
    window.present();
    // Drain first-frame renderer setup before timing the animation.
    app.event_loop().poll();

    const nk::Rect allocation{0.0F, 0.0F, 32.0F, 32.0F};
    const auto initial = paint_rounded_rects(*spinner, allocation);
    REQUIRE(pump_until(app.event_loop(), std::chrono::milliseconds{300}, [&] {
        return paint_rounded_rects(*spinner, allocation) != initial;
    }));
    const auto moving = paint_rounded_rects(*spinner, allocation);
    REQUIRE(paint_rounded_rects(*spinner, allocation) == moving);

    spinner->set_visible(false);
    app.event_loop().clear_debug_trace_events();
    pump(app.event_loop(), std::chrono::milliseconds{80});
    REQUIRE(timer_count(app.event_loop(), "spinner-motion") == 0);

    spinner->set_visible(true);
    const auto held = paint_rounded_rects(*spinner, allocation);
    REQUIRE(paint_rounded_rects(*spinner, allocation) == held);
    REQUIRE(pump_until(app.event_loop(), std::chrono::milliseconds{300}, [&] {
        return paint_rounded_rects(*spinner, allocation) != held;
    }));

    nk::ThemeSelection reduced;
    reduced.motion_policy = nk::MotionPolicy::Reduced;
    app.set_theme_selection(reduced);
    app.event_loop().clear_debug_trace_events();
    pump(app.event_loop(), std::chrono::milliseconds{80});
    REQUIRE(timer_count(app.event_loop(), "spinner-motion") == 0);
    const auto parked = paint_rounded_rects(*spinner, allocation);
    REQUIRE(paint_rounded_rects(*spinner, allocation) == parked);

    app.set_theme_selection(motion);
    REQUIRE(pump_until(app.event_loop(), std::chrono::milliseconds{300}, [&] {
        return paint_rounded_rects(*spinner, allocation) != parked;
    }));

    window.hide();
    app.event_loop().clear_debug_trace_events();
    pump(app.event_loop(), std::chrono::milliseconds{80});
    REQUIRE(timer_count(app.event_loop(), "spinner-motion") == 0);

    window.present();
    app.event_loop().poll();
    const auto hidden = paint_rounded_rects(*spinner, allocation);
    REQUIRE(pump_until(app.event_loop(), std::chrono::milliseconds{300}, [&] {
        return paint_rounded_rects(*spinner, allocation) != hidden;
    }));

    window.set_child(nullptr);
    app.event_loop().clear_debug_trace_events();
    pump(app.event_loop(), std::chrono::milliseconds{80});
    REQUIRE(timer_count(app.event_loop(), "spinner-motion") == 0);
}

TEST_CASE("ProgressBar clock follows time, keeps pulse, and honors reduced motion",
          "[widgets][progress_bar][motion]") {
    nk::Application app(0, nullptr);
    app.set_system_preferences_observation_enabled(false);
    nk::ThemeSelection motion;
    motion.motion_policy = nk::MotionPolicy::Normal;
    app.set_theme_selection(motion);
    nk::Window window({.title = "Progress motion", .width = 320, .height = 240});
    auto bar = nk::ProgressBar::create();
    bar->set_fraction(-1.0F);
    window.set_child(bar);
    window.present();
    app.event_loop().poll();

    const nk::Rect allocation{0.0F, 0.0F, 200.0F, 8.0F};
    const auto initial = paint_rounded_rects(*bar, allocation);
    REQUIRE(pump_until(app.event_loop(), std::chrono::milliseconds{300}, [&] {
        return paint_rounded_rects(*bar, allocation) != initial;
    }));
    const auto moving = paint_rounded_rects(*bar, allocation);
    REQUIRE(paint_rounded_rects(*bar, allocation) == moving);

    bar->set_fraction(0.4F);
    app.event_loop().clear_debug_trace_events();
    pump(app.event_loop(), std::chrono::milliseconds{80});
    REQUIRE(timer_count(app.event_loop(), "progress-motion") == 0);
    const auto determinate = paint_rounded_rects(*bar, allocation);
    REQUIRE(paint_rounded_rects(*bar, allocation) == determinate);

    nk::ThemeSelection reduced;
    reduced.motion_policy = nk::MotionPolicy::Reduced;
    app.set_theme_selection(reduced);
    bar->set_fraction(-1.0F);
    const auto parked = paint_rounded_rects(*bar, allocation);
    app.event_loop().clear_debug_trace_events();
    pump(app.event_loop(), std::chrono::milliseconds{80});
    REQUIRE(timer_count(app.event_loop(), "progress-motion") == 0);
    REQUIRE(paint_rounded_rects(*bar, allocation) == parked);

    bar->pulse();
    const auto stepped = paint_rounded_rects(*bar, allocation);
    REQUIRE(stepped != parked);
    bar->pulse();
    REQUIRE(paint_rounded_rects(*bar, allocation) != stepped);
}

TEST_CASE("NavigationStack pushes pages and drives the header bar back button",
          "[widgets][navigation]") {
    auto stack = nk::NavigationStack::create();
    auto root = nk::Label::create("Inbox");
    auto message = nk::Label::create("Hello");
    std::vector<std::size_t> depths;
    [[maybe_unused]] auto connection = stack->on_depth_changed().connect(
        [&depths](std::size_t depth) { depths.push_back(depth); });

    CHECK_THROWS_AS(stack->push(nullptr, "Missing"), std::invalid_argument);

    stack->set_root(root, "Inbox");
    CHECK(stack->depth() == 1);
    CHECK(stack->title() == "Inbox");
    CHECK(stack->current() == root.get());
    CHECK(root->is_visible());

    stack->push(message, "Message");
    CHECK(stack->depth() == 2);
    CHECK(stack->title() == "Message");
    CHECK(stack->current() == message.get());
    CHECK(message->is_visible());
    CHECK_FALSE(root->is_visible());

    stack->pop();
    CHECK(stack->depth() == 1);
    CHECK(stack->title() == "Inbox");
    CHECK(root->is_visible());
    CHECK(root->parent() == stack.get());
    CHECK(message->parent() == nullptr);

    stack->pop();
    CHECK(stack->depth() == 1);
    CHECK(depths == std::vector<std::size_t>{1, 2, 1});

    stack->push(message, "Message");
    stack->push(nk::Label::create("Thread"), "Thread");
    stack->pop_to(1);
    CHECK(stack->depth() == 1);
    CHECK(stack->current() == root.get());

    auto bar = nk::Headerbar::create("Window");
    stack->bind_headerbar(*bar);
    CHECK(bar->title() == "Inbox");
    CHECK_FALSE(bar->shows_back_button());

    stack->push(message, "Message");
    CHECK(bar->title() == "Message");
    CHECK(bar->shows_back_button());
    bar->on_back_requested().emit();
    CHECK(stack->depth() == 1);
    CHECK(bar->title() == "Inbox");
    CHECK_FALSE(bar->shows_back_button());

    stack->unbind_headerbar();
    stack->push(message, "Message");
    CHECK(bar->title() == "Inbox");
    CHECK_FALSE(bar->shows_back_button());
}

TEST_CASE("Rejected ownership changes leave containers and foreign pages intact", "[widgets]") {
    auto owner = nk::Box::create();
    auto foreign = nk::Label::create("Foreign");
    owner->append(foreign);
    auto root = nk::Button::create("Root");
    auto stack = nk::NavigationStack::create();
    stack->set_root(root, "Root");
    nk::Window window;
    window.set_child(stack);
    root->grab_focus();
    CHECK_THROWS_AS(stack->push(foreign, "Foreign"), std::invalid_argument);
    CHECK_THROWS_AS(stack->set_root(foreign, "Foreign"), std::invalid_argument);
    CHECK(stack->depth() == 1);
    CHECK(stack->current() == root.get());
    CHECK(root->is_visible());
    CHECK(nk::has_flag(root->state_flags(), nk::StateFlags::Focused));
    stack->pop();

    auto views = nk::ViewStack::create();
    owner->append(views);
    CHECK_THROWS_AS(views->append(foreign, "Foreign"), std::invalid_argument);
    CHECK_THROWS_AS(views->append(owner, "Ancestor"), std::invalid_argument);
    CHECK_THROWS_AS(views->append(stack, "Window root"), std::invalid_argument);
    CHECK(views->page_count() == 0);
    CHECK(views->children().empty());
    auto tabs = nk::TabBar::create();
    tabs->append_tab("Original");
    auto original = nk::Label::create("Original");
    tabs->set_tab_page(0, original);
    CHECK_THROWS_AS(tabs->set_tab_page(0, foreign), std::invalid_argument);
    CHECK(tabs->tab_page(0) == original.get());
    CHECK(original->parent() == tabs.get());
    CHECK(original->is_visible());

    auto header = nk::Headerbar::create();
    CHECK_THROWS_AS(header->add_leading(foreign), std::invalid_argument);
    CHECK_THROWS_AS(header->add_trailing(foreign), std::invalid_argument);
    auto bars = nk::ToolbarView::create();
    CHECK_THROWS_AS(bars->add_top_bar(foreign), std::invalid_argument);
    CHECK_THROWS_AS(bars->add_bottom_bar(foreign), std::invalid_argument);
    CHECK(bars->top_bars().empty());
    CHECK(bars->bottom_bars().empty());
    CHECK(foreign->parent() == owner.get());
    CHECK(foreign->is_visible());

    auto group = nk::PreferencesGroup::create();
    auto page = nk::PreferencesPage::create();
    auto row = nk::PreferencesRow::create("Row");
    owner->append(row);
    owner->append(group);
    CHECK_THROWS_AS(group->add(row), std::invalid_argument);
    CHECK_THROWS_AS(page->add(group), std::invalid_argument);
    CHECK(group->rows().empty());
    CHECK(page->groups().empty());
}

TEST_CASE("ViewStack shows one page and follows a segmented control", "[widgets][view_stack]") {
    auto stack = nk::ViewStack::create();
    auto inbox = nk::Label::create("Inbox");
    auto archive = nk::Label::create("Archive");
    std::vector<int> selections;
    [[maybe_unused]] auto connection = stack->on_selection_changed().connect(
        [&selections](int index) { selections.push_back(index); });

    CHECK_THROWS_AS(stack->append(nullptr, "Missing"), std::invalid_argument);
    CHECK_THROWS_AS(stack->set_selected_index(0), std::out_of_range);

    stack->append(inbox, "Inbox");
    stack->append(archive, "Archive");
    CHECK(stack->page_count() == 2);
    CHECK(stack->title(1) == "Archive");
    CHECK(stack->selected_index() == 0);
    CHECK(stack->current() == inbox.get());
    CHECK(inbox->is_visible());
    CHECK_FALSE(archive->is_visible());

    stack->set_selected_index(1);
    CHECK(stack->current() == archive.get());
    CHECK_FALSE(inbox->is_visible());
    CHECK(archive->is_visible());

    auto control = nk::SegmentedControl::create();
    stack->bind_switcher(*control);
    CHECK(control->segment_count() == 2);
    CHECK(control->segment(0) == "Inbox");
    CHECK(control->selected_index() == 1);

    control->set_selected_index(0);
    CHECK(stack->selected_index() == 0);
    CHECK(inbox->is_visible());
    CHECK(control->selected_index() == 0);

    stack->set_selected_index(1);
    CHECK(control->selected_index() == 1);

    stack->unbind_switcher();
    stack->set_selected_index(0);
    CHECK(control->selected_index() == 1);

    const auto previous_count = selections.size();
    stack->remove(*inbox);
    REQUIRE(selections.size() == previous_count + 1);
    CHECK(stack->page_count() == 1);
    CHECK(stack->current() == archive.get());
    CHECK(archive->is_visible());
    CHECK(inbox->parent() == nullptr);
    CHECK(selections.front() == 0);
    CHECK(selections.back() == 0);
}

nk::SearchField* search_field_in(nk::SearchBar& bar) {
    for (const auto& child : bar.children()) {
        if (auto* field = dynamic_cast<nk::SearchField*>(child.get())) {
            return field;
        }
    }
    return nullptr;
}

TEST_CASE("SearchBar reveals a field, fills a narrow bar, and keeps a wide field fixed",
          "[widgets][search_bar]") {
    nk::Application app(0, nullptr);
    app.set_system_preferences_observation_enabled(false);
    nk::ThemeSelection reduced;
    reduced.motion_policy = nk::MotionPolicy::Reduced;
    app.set_theme_selection(reduced);

    nk::Window window({.title = "Search", .width = 480, .height = 200});
    auto bar = nk::SearchBar::create();
    window.set_child(bar);
    bar->set_placeholder("Find");
    CHECK(bar->placeholder() == "Find");
    CHECK_FALSE(bar->is_revealed());

    bar->allocate({0.0F, 0.0F, 400.0F, 36.0F});
    CHECK_FALSE(bar->hit_test({8.0F, 18.0F}));
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(bar->is_revealed());
    auto* field = search_field_in(*bar);
    REQUIRE(field != nullptr);
    CHECK(nk::has_flag(field->state_flags(), nk::StateFlags::Focused));
    CHECK(field->allocation().width == Catch::Approx(172.0F));
    CHECK(field->allocation().x == Catch::Approx(200.0F));

    std::string typed;
    std::string searched;
    [[maybe_unused]] auto text_connection = bar->on_text_changed().connect(
        [&typed](std::string_view text) { typed = std::string(text); });
    [[maybe_unused]] auto search_connection = bar->on_search().connect(
        [&searched](std::string_view text) { searched = std::string(text); });
    bar->set_text("cat");
    CHECK(bar->text() == "cat");
    CHECK(typed == "cat");
    CHECK(field->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(searched == "cat");

    CHECK(bar->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 384.0F, .y = 18.0F, .button = 1}));
    CHECK(bar->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 384.0F, .y = 18.0F, .button = 1}));
    CHECK_FALSE(bar->is_revealed());
    CHECK(nk::has_flag(bar->state_flags(), nk::StateFlags::Focused));

    bar->allocate({0.0F, 0.0F, 160.0F, 36.0F});
    bar->set_revealed(true);
    CHECK(field->allocation().x == Catch::Approx(0.0F));
    CHECK(field->allocation().width == Catch::Approx(132.0F));
    CHECK(bar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape}));
    CHECK_FALSE(bar->is_revealed());
}

TEST_CASE("SearchBar slides open when motion is allowed", "[widgets][search_bar]") {
    nk::Application app(0, nullptr);
    app.set_system_preferences_observation_enabled(false);
    nk::ThemeSelection motion;
    motion.motion_policy = nk::MotionPolicy::Normal;
    app.set_theme_selection(motion);

    nk::Window window({.title = "Search motion", .width = 480, .height = 200});
    auto bar = nk::SearchBar::create();
    window.set_child(bar);
    bar->allocate({0.0F, 0.0F, 400.0F, 36.0F});
    bar->set_revealed(true);
    auto* field = search_field_in(*bar);
    REQUIRE(field != nullptr);
    CHECK(field->allocation().width < 80.0F);

    std::this_thread::sleep_for(std::chrono::milliseconds{250});
    REQUIRE(app.event_loop().poll());
    CHECK(field->allocation().width > 150.0F);
}

TEST_CASE("Revealer collapses height and jumps when reduced motion is on", "[widgets][revealer]") {
    auto revealer = nk::Revealer::create();
    auto child = FixedSizeWidget::create(100.0F, 40.0F);
    auto below = FixedSizeWidget::create(100.0F, 20.0F);
    revealer->set_child(child);
    auto box = nk::Box::create(nk::Orientation::Vertical, 0.0F);
    box->append(revealer);
    box->append(below);
    box->allocate({0.0F, 0.0F, 100.0F, 200.0F});
    CHECK(revealer->is_revealed());
    CHECK(child->is_visible());
    CHECK(below->allocation().y == Catch::Approx(40.0F));
    CHECK(deepest_hit(*box, {10.0F, 10.0F}) == child.get());

    revealer->set_revealed(false);
    CHECK(revealer->reveal_fraction() == Catch::Approx(0.0F));
    CHECK_FALSE(child->is_visible());
    box->allocate({0.0F, 0.0F, 100.0F, 200.0F});
    CHECK(below->allocation().y == Catch::Approx(0.0F));
    CHECK(deepest_hit(*box, {10.0F, 10.0F}) != child.get());

    revealer->set_revealed(true);
    CHECK(revealer->reveal_fraction() == Catch::Approx(1.0F));
    CHECK(child->is_visible());
    box->allocate({0.0F, 0.0F, 100.0F, 200.0F});
    CHECK(below->allocation().y == Catch::Approx(40.0F));
    CHECK(child->allocation().height == Catch::Approx(40.0F));
}

TEST_CASE("Revealer slides its height when motion is allowed", "[widgets][revealer]") {
    nk::Application app(0, nullptr);
    app.set_system_preferences_observation_enabled(false);
    nk::ThemeSelection motion;
    motion.motion_policy = nk::MotionPolicy::Normal;
    app.set_theme_selection(motion);

    auto revealer = nk::Revealer::create();
    auto child = FixedSizeWidget::create(80.0F, 40.0F);
    revealer->set_child(child);
    revealer->allocate({0.0F, 0.0F, 80.0F, 40.0F});
    revealer->set_revealed(false);
    CHECK(revealer->reveal_fraction() == Catch::Approx(1.0F));
    CHECK(child->is_visible());

    std::this_thread::sleep_for(std::chrono::milliseconds{250});
    REQUIRE(app.event_loop().poll());
    CHECK(revealer->reveal_fraction() == Catch::Approx(0.0F));
    CHECK_FALSE(child->is_visible());
    const auto collapsed = revealer->measure({});
    CHECK(collapsed.natural_height == Catch::Approx(0.0F));
}

void append_snapshot_text(const nk::RenderNode& node, std::string& out) {
    if (node.kind() == nk::RenderNodeKind::Text) {
        out += static_cast<const nk::TextNode&>(node).text();
        out += '\n';
    }
    for (const auto& child : node.children()) {
        if (child) {
            append_snapshot_text(*child, out);
        }
    }
}

std::string snapshot_text(nk::Widget& widget) {
    nk::Widget& surface = widget;
    nk::SnapshotContext snapshot;
    surface.snapshot(snapshot);
    const auto root = snapshot.take_root();
    std::string text;
    if (root) {
        append_snapshot_text(*root, text);
    }
    return text;
}

nk::Spinner* find_spinner(nk::Widget& widget) {
    if (auto* spinner = dynamic_cast<nk::Spinner*>(&widget)) {
        return spinner;
    }
    for (const auto& child : widget.children()) {
        if (child != nullptr) {
            if (auto* spinner = find_spinner(*child)) {
                return spinner;
            }
        }
    }
    return nullptr;
}

TEST_CASE("BusyOverlay blocks one page without becoming a dialog", "[widgets][busy_overlay]") {
    nk::Application app(0, nullptr);
    nk::Window window({.title = "Busy page", .width = 400, .height = 300});
    auto page = nk::Button::create("Save");
    auto overlay = nk::BusyOverlay::create();
    overlay->set_child(page);
    overlay->set_message("Saving");
    window.set_child(overlay);
    overlay->allocate({0.0F, 0.0F, 400.0F, 300.0F});

    int clicks = 0;
    [[maybe_unused]] auto connection = page->on_clicked().connect([&clicks] { ++clicks; });
    page->grab_focus();
    window.dispatch_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 40.0F, .y = 20.0F, .button = 1});
    window.dispatch_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 40.0F, .y = 20.0F, .button = 1});
    CHECK(clicks == 1);

    overlay->set_busy(true);
    CHECK(overlay->is_busy());
    auto* spinner = find_spinner(*overlay);
    REQUIRE(spinner != nullptr);
    CHECK(spinner->is_spinning());
    CHECK(snapshot_text(*overlay).find("Saving") != std::string::npos);
    window.dispatch_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 40.0F, .y = 20.0F, .button = 1});
    window.dispatch_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 40.0F, .y = 20.0F, .button = 1});
    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return});
    CHECK(clicks == 1);

    overlay->set_message("");
    CHECK(overlay->message().empty());
    CHECK(snapshot_text(*overlay).find("Saving") == std::string::npos);
    CHECK(spinner->is_spinning());

    overlay->set_busy(false);
    CHECK_FALSE(overlay->is_busy());
    CHECK_FALSE(spinner->is_spinning());
    CHECK(nk::has_flag(page->state_flags(), nk::StateFlags::Focused));
    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return});
    CHECK(clicks == 2);
}

TEST_CASE("Badge and Tooltip round-trip their text", "[widgets][badge][tooltip]") {
    auto badge = nk::Badge::create("3");
    REQUIRE(badge->text() == "3");
    badge->set_text("99+");
    REQUIRE(badge->text() == "99+");

    auto count = nk::Badge::create(100);
    CHECK(count->text() == "99+");
    CHECK(count->count() == 100);
    CHECK(count->accessible() != nullptr);
    CHECK(count->accessible()->role() == nk::AccessibleRole::Label);
    CHECK(count->accessible()->name() == "99+");
    count->set_count(0);
    CHECK(count->text() == "0");
    count->set_count(-4);
    CHECK(count->text() == "0");
    count->set_count_cap(9);
    count->set_count(9);
    CHECK(count->text() == "9");
    count->set_count(12);
    CHECK(count->text() == "9+");
    count->allocate(
        {0.0F, 0.0F, count->measure(nk::Constraints::unbounded()).natural_width, 20.0F});
    CHECK(snapshot_text(*count).find("9+") != std::string::npos);
    count->set_dot(true);
    CHECK(count->is_dot());
    CHECK(count->accessible()->name() == "9+");
    const auto dot = count->measure(nk::Constraints::unbounded());
    CHECK(dot.natural_width == Catch::Approx(dot.natural_height));
    CHECK(dot.natural_width < 20.0F);
    count->allocate({0.0F, 0.0F, dot.natural_width, dot.natural_height});
    CHECK(snapshot_text(*count).find("9+") == std::string::npos);
    count->set_conveys_status(true);
    CHECK(count->conveys_status());
    CHECK(count->accessible()->role() == nk::AccessibleRole::Status);
    count->set_conveys_status(false);
    CHECK(count->accessible()->role() == nk::AccessibleRole::Label);
    count->set_text("New");
    CHECK(count->text() == "New");
    CHECK(count->is_dot());
    CHECK(count->accessible()->name() == "New");

    auto tooltip = nk::Tooltip::create("Hint");
    REQUIRE(tooltip->text() == "Hint");
    tooltip->set_text("Updated hint");
    REQUIRE(tooltip->text() == "Updated hint");
}

namespace {

void append_snapshot_detail(const nk::FrameDiagnostics::RenderSnapshotNode& node,
                            std::string& out) {
    out += node.detail;
    out += '\n';
    for (const auto& child : node.children) {
        append_snapshot_detail(child, out);
    }
}

bool frame_contains(const nk::Window& window, std::string_view text) {
    std::string detail;
    append_snapshot_detail(window.inspector().last_frame_diagnostics().render_snapshot, detail);
    return detail.find(text) != std::string::npos;
}

} // namespace

TEST_CASE("Widget tooltip describes the control and follows hover and keyboard focus",
          "[widgets][tooltip]") {
    nk::Application app(0, nullptr);
    nk::Window window({.title = "Tooltip", .width = 320, .height = 240});
    auto button = nk::Button::create("Save");
    button->set_tooltip("Save document");
    CHECK(button->tooltip() == "Save document");
    CHECK(button->ensure_accessible().description() == "Save document");
    auto root = nk::Box::create(nk::Orientation::Vertical, 8.0F);
    root->append(button);
    auto other = nk::Button::create("Other");
    root->append(other);
    window.set_child(root);
    window.present();
    REQUIRE(app.event_loop().poll());
    // Native activation may already focus the first control. Start traversal
    // from Other explicitly so the first Tab always reaches Save.
    other->grab_focus();
    REQUIRE(app.event_loop().poll());
    CHECK_FALSE(frame_contains(window, "Save document"));

    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Tab});
    REQUIRE(app.event_loop().poll());
    CHECK(frame_contains(window, "Save document"));

    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Tab});
    REQUIRE(app.event_loop().poll());
    CHECK_FALSE(frame_contains(window, "Save document"));

    const auto target = button->allocation().origin();
    window.dispatch_mouse_event(
        {.type = nk::MouseEvent::Type::Move, .x = target.x + 8.0F, .y = target.y + 8.0F});
    REQUIRE(app.event_loop().poll());
    CHECK_FALSE(frame_contains(window, "Save document"));

    std::this_thread::sleep_for(std::chrono::milliseconds{450});
    REQUIRE(app.event_loop().poll());
    REQUIRE(app.event_loop().poll());
    CHECK(frame_contains(window, "Save document"));

    window.dispatch_mouse_event({.type = nk::MouseEvent::Type::Move, .x = -20.0F, .y = -20.0F});
    REQUIRE(app.event_loop().poll());
    CHECK_FALSE(frame_contains(window, "Save document"));

    button->set_tooltip("");
    CHECK(button->tooltip().empty());
    CHECK(button->ensure_accessible().description().empty());
}

TEST_CASE("Avatar round-trips initials, diameter, and image", "[widgets][avatar]") {
    auto avatar = nk::Avatar::create("AB");
    REQUIRE(avatar->initials() == "AB");
    avatar->set_initials("CD");
    REQUIRE(avatar->initials() == "CD");

    avatar->set_diameter(64.0F);
    REQUIRE(avatar->diameter() == Catch::Approx(64.0F));

    // A small ARGB8888 image is accepted and can be cleared without crashing.
    const std::array<std::uint32_t, 4> pixels{0xFFFFFFFFU, 0xFF000000U, 0xFFFF0000U, 0xFF00FF00U};
    avatar->set_image(pixels.data(), 2, 2);
    avatar->clear_image();
    CHECK(avatar->status() == nk::AvatarStatus::None);
}

namespace {

int count_rounded_rects(const nk::RenderNode& node) {
    int count = node.kind() == nk::RenderNodeKind::RoundedRect ? 1 : 0;
    for (const auto& child : node.children()) {
        if (child != nullptr) {
            count += count_rounded_rects(*child);
        }
    }
    return count;
}

bool snapshot_has_color(const nk::RenderNode& node, nk::Color expected) {
    if (node.kind() == nk::RenderNodeKind::RoundedRect) {
        const auto color = static_cast<const nk::RoundedRectNode&>(node).color();
        if (color.r == Catch::Approx(expected.r).margin(0.02F) &&
            color.g == Catch::Approx(expected.g).margin(0.02F) &&
            color.b == Catch::Approx(expected.b).margin(0.02F)) {
            return true;
        }
    }
    for (const auto& child : node.children()) {
        if (child != nullptr && snapshot_has_color(*child, expected)) {
            return true;
        }
    }
    return false;
}

int avatar_rounds(nk::Widget& widget) {
    nk::SnapshotContext snapshot;
    widget.snapshot(snapshot);
    const auto root = snapshot.take_root();
    return root == nullptr ? 0 : count_rounded_rects(*root);
}

} // namespace

TEST_CASE("Avatar draws a person and a status mark", "[widgets][avatar]") {
    auto avatar = nk::Avatar::create();
    avatar->allocate({0.0F, 0.0F, 40.0F, 40.0F});
    CHECK(avatar->accessible() != nullptr);
    CHECK(avatar->accessible()->name() == "Avatar");
    CHECK(avatar->accessible()->description().empty());
    CHECK(snapshot_text(*avatar).empty());
    const int person_rounds = avatar_rounds(*avatar);
    CHECK(person_rounds >= 3);

    avatar->set_initials("AB");
    CHECK(avatar->accessible()->name() == "AB");
    CHECK(snapshot_text(*avatar).find("AB") != std::string::npos);
    CHECK(avatar_rounds(*avatar) < person_rounds);

    avatar->set_initials("");
    const std::array<std::uint32_t, 1> pixel{0xFF2266CCU};
    avatar->set_image(pixel.data(), 1, 1);
    CHECK(snapshot_text(*avatar).empty());
    CHECK(avatar->accessible()->name() == "Avatar");
    avatar->clear_image();

    avatar->set_status(nk::AvatarStatus::Online);
    CHECK(avatar->status() == nk::AvatarStatus::Online);
    CHECK(avatar->accessible()->description() == "Online");
    CHECK(avatar->accessible()->name() == "Avatar");
    nk::SnapshotContext snapshot;
    nk::Widget& surface = *avatar;
    surface.snapshot(snapshot);
    const auto root = snapshot.take_root();
    REQUIRE(root != nullptr);
    CHECK(snapshot_has_color(*root, nk::Color{0.18F, 0.72F, 0.35F, 1.0F}));

    avatar->set_status(nk::AvatarStatus::None);
    CHECK(avatar->accessible()->description().empty());
    CHECK(avatar_rounds(*avatar) == person_rounds);
}

TEST_CASE("Separator reports its orientation", "[widgets][separator]") {
    auto horizontal = nk::Separator::create();
    REQUIRE(horizontal->orientation() == nk::Orientation::Horizontal);
    auto vertical = nk::Separator::create(nk::Orientation::Vertical);
    REQUIRE(vertical->orientation() == nk::Orientation::Vertical);
}

TEST_CASE("VisualEffectView round-trips material, radius, and child",
          "[widgets][visual_effect_view]") {
    auto effect = nk::VisualEffectView::create();
    REQUIRE(effect->material() == nk::VisualEffectMaterial::Sidebar);

    effect->set_material(nk::VisualEffectMaterial::Menu);
    REQUIRE(effect->material() == nk::VisualEffectMaterial::Menu);

    effect->set_corner_radius(8.0F);
    REQUIRE(effect->corner_radius() == Catch::Approx(8.0F));

    auto child = nk::Label::create("inner");
    effect->set_child(child);
    REQUIRE(effect->child() == child.get());

    effect->set_fallback_tint(nk::Color{0.1F, 0.2F, 0.3F, 1.0F});
    effect->clear_fallback_tint();
}

namespace {

const nk::ColorRectNode* first_color_rect(const nk::RenderNode& node) {
    if (node.kind() == nk::RenderNodeKind::ColorRect) {
        return static_cast<const nk::ColorRectNode*>(&node);
    }
    for (const auto& child : node.children()) {
        if (child == nullptr) {
            continue;
        }
        if (const auto* found = first_color_rect(*child)) {
            return found;
        }
    }
    return nullptr;
}

nk::Color backdrop_color(nk::VisualEffectView& effect) {
    effect.allocate({0.0F, 0.0F, 120.0F, 48.0F});
    nk::SnapshotContext snapshot;
    nk::Widget& surface = effect;
    surface.snapshot(snapshot);
    const auto root = snapshot.take_root();
    REQUIRE(root != nullptr);
    const auto* fill = first_color_rect(*root);
    REQUIRE(fill != nullptr);
    return fill->color();
}

} // namespace

TEST_CASE("VisualEffectView turns translucent materials opaque when transparency is reduced",
          "[widgets][visual_effect_view]") {
    const auto previous_theme = nk::Theme::active();

    struct RestoreTheme {
        std::shared_ptr<nk::Theme> theme;

        ~RestoreTheme() { nk::Theme::set_active(std::move(theme)); }
    } restore{previous_theme};

    auto tooltip = nk::VisualEffectView::create(nk::VisualEffectMaterial::Tooltip);
    const auto themeless = backdrop_color(*tooltip);
    CHECK(themeless.a == Catch::Approx(0.95F));

    nk::SystemPreferences preferences;
    nk::ThemeSelection allowed_selection;
    allowed_selection.transparency_policy = nk::TransparencyPolicy::Allowed;
    nk::Theme::set_active(
        nk::make_theme(nk::resolve_theme_selection(allowed_selection, preferences), preferences));
    const auto allowed = backdrop_color(*tooltip);
    CHECK(allowed.a == Catch::Approx(0.95F));

    nk::ThemeSelection reduced_selection;
    reduced_selection.transparency_policy = nk::TransparencyPolicy::Reduced;
    nk::Theme::set_active(
        nk::make_theme(nk::resolve_theme_selection(reduced_selection, preferences), preferences));
    const auto reduced = backdrop_color(*tooltip);
    CHECK(reduced.r == Catch::Approx(allowed.r));
    CHECK(reduced.g == Catch::Approx(allowed.g));
    CHECK(reduced.b == Catch::Approx(allowed.b));
    CHECK(reduced.a == Catch::Approx(1.0F));

    tooltip->set_fallback_tint(nk::Color{0.2F, 0.3F, 0.4F, 0.4F});
    const auto tinted = backdrop_color(*tooltip);
    CHECK(tinted.r == Catch::Approx(0.2F));
    CHECK(tinted.a == Catch::Approx(1.0F));

    nk::Theme::set_active(
        nk::make_theme(nk::resolve_theme_selection(allowed_selection, preferences), preferences));
    const auto translucent_tint = backdrop_color(*tooltip);
    CHECK(translucent_tint.a == Catch::Approx(0.4F));
}
