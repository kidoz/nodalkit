/// @file widget_controls_test.cpp
/// @brief Headless unit tests for interactive form-control widgets: state
/// round-trips, change-signal emission, idempotence, range clamping, and
/// radio-group exclusivity. No Window/event loop required.

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <nk/accessibility/atspi_bridge.h>
#include <nk/actions/action.h>
#include <nk/foundation/types.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/platform/native_menu.h>
#include <nk/render/render_node.h>
#include <nk/render/renderer.h>
#include <nk/render/snapshot_context.h>
#include <nk/style/theme.h>
#include <nk/text/text_shaper.h>
#include <nk/widgets/about_dialog.h>
#include <nk/widgets/button.h>
#include <nk/widgets/button_content.h>
#include <nk/widgets/calendar.h>
#include <nk/widgets/check_box.h>
#include <nk/widgets/color_well.h>
#include <nk/widgets/context_menu.h>
#include <nk/widgets/headerbar.h>
#include <nk/widgets/image_view.h>
#include <nk/widgets/label.h>
#include <nk/widgets/level_bar.h>
#include <nk/widgets/link_button.h>
#include <nk/widgets/menu_bar.h>
#include <nk/widgets/menu_button.h>
#include <nk/widgets/popover.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/radio_button.h>
#include <nk/widgets/search_field.h>
#include <nk/widgets/segmented_control.h>
#include <nk/widgets/shortcut_label.h>
#include <nk/widgets/slider.h>
#include <nk/widgets/spin_button.h>
#include <nk/widgets/split_button.h>
#include <nk/widgets/switch_widget.h>
#include <nk/widgets/text_area.h>
#include <nk/widgets/text_field.h>
#include <nk/widgets/window_title.h>
#include <string>
#include <vector>

TEST_CASE("CheckBox toggles state and emits on change only", "[widgets][check_box]") {
    auto check = nk::CheckBox::create("Enable");
    REQUIRE(check->label() == "Enable");
    REQUIRE_FALSE(check->is_checked());

    int toggles = 0;
    bool last = false;
    auto conn = check->on_toggled().connect([&](bool checked) {
        ++toggles;
        last = checked;
    });

    check->set_checked(true);
    REQUIRE(check->is_checked());
    REQUIRE(toggles == 1);
    REQUIRE(last);

    // Setting the same value is a no-op: no re-emit.
    check->set_checked(true);
    REQUIRE(toggles == 1);

    check->set_checked(false);
    REQUIRE_FALSE(check->is_checked());
    REQUIRE(toggles == 2);
    REQUIRE_FALSE(last);

    check->set_label("Renamed");
    REQUIRE(check->label() == "Renamed");
    conn.disconnect();
}

TEST_CASE("Switch toggles active state and emits on change only", "[widgets][switch]") {
    auto sw = nk::Switch::create();
    REQUIRE_FALSE(sw->is_active());

    int toggles = 0;
    auto conn = sw->on_toggled().connect([&](bool) { ++toggles; });

    sw->set_active(true);
    REQUIRE(sw->is_active());
    REQUIRE(toggles == 1);
    sw->set_active(true);
    REQUIRE(toggles == 1);
    sw->set_active(false);
    REQUIRE(toggles == 2);
    conn.disconnect();
}

TEST_CASE("RadioGroup enforces single selection", "[widgets][radio_button]") {
    auto group = nk::RadioGroup::create();
    auto a = nk::RadioButton::create("A");
    auto b = nk::RadioButton::create("B");
    a->set_group(group);
    b->set_group(group);

    int a_selected = 0;
    int b_selected = 0;
    auto ca = a->on_selected().connect([&] { ++a_selected; });
    auto cb = b->on_selected().connect([&] { ++b_selected; });

    group->select(a.get());
    REQUIRE(a->is_selected());
    REQUIRE_FALSE(b->is_selected());
    REQUIRE(a_selected == 1);

    group->select(b.get());
    REQUIRE(b->is_selected());
    REQUIRE_FALSE(a->is_selected());
    REQUIRE(b_selected == 1);

    // Re-selecting the already-selected button does not re-emit.
    group->select(b.get());
    REQUIRE(b_selected == 1);
    ca.disconnect();
    cb.disconnect();
}

TEST_CASE("Slider clamps to range, snaps to step, and emits on change", "[widgets][slider]") {
    auto slider = nk::Slider::create();
    REQUIRE(slider->orientation() == nk::Orientation::Horizontal);
    REQUIRE(slider->minimum() == Catch::Approx(0.0));
    REQUIRE(slider->maximum() == Catch::Approx(1.0));
    REQUIRE(slider->value() == Catch::Approx(0.0));

    slider->set_range(0.0, 10.0);
    int changes = 0;
    double last = -1.0;
    auto conn = slider->on_value_changed().connect([&](double v) {
        ++changes;
        last = v;
    });

    slider->set_value(4.0);
    REQUIRE(slider->value() == Catch::Approx(4.0));
    REQUIRE(changes == 1);
    REQUIRE(last == Catch::Approx(4.0));

    // No re-emit on identical value.
    slider->set_value(4.0);
    REQUIRE(changes == 1);

    // Clamp above the maximum and below the minimum.
    slider->set_value(99.0);
    REQUIRE(slider->value() == Catch::Approx(10.0));
    slider->set_value(-5.0);
    REQUIRE(slider->value() == Catch::Approx(0.0));

    // Step snapping: a value lands on the nearest multiple of the step.
    slider->set_step(2.0);
    slider->set_value(4.0);
    REQUIRE(slider->value() == Catch::Approx(4.0));
    conn.disconnect();
}

TEST_CASE("SpinButton clamps to range and reports precision", "[widgets][spin_button]") {
    auto spin = nk::SpinButton::create();
    spin->set_range(0.0, 10.0);
    spin->set_precision(2);
    REQUIRE(spin->precision() == 2);

    int changes = 0;
    auto conn = spin->on_value_changed().connect([&](double) { ++changes; });

    spin->set_value(5.0);
    REQUIRE(spin->value() == Catch::Approx(5.0));
    REQUIRE(changes == 1);

    spin->set_value(20.0);
    REQUIRE(spin->value() == Catch::Approx(10.0));
    spin->set_value(-1.0);
    REQUIRE(spin->value() == Catch::Approx(0.0));
    conn.disconnect();
}

TEST_CASE("SearchField round-trips text and emits on programmatic change",
          "[widgets][search_field]") {
    auto field = nk::SearchField::create("Search files");
    REQUIRE(field->placeholder() == "Search files");
    REQUIRE(field->text().empty());

    int changes = 0;
    std::string last;
    auto conn = field->on_text_changed().connect([&](std::string_view text) {
        ++changes;
        last = std::string(text);
    });

    field->set_text("query");
    REQUIRE(field->text() == "query");
    REQUIRE(changes == 1);
    REQUIRE(last == "query");
    field->set_text("query");
    REQUIRE(changes == 1);

    field->set_placeholder("Find");
    REQUIRE(field->placeholder() == "Find");
    conn.disconnect();
}

TEST_CASE("TextArea round-trips text and editable/visible-rows state", "[widgets][text_area]") {
    auto area = nk::TextArea::create();
    REQUIRE(area->text().empty());
    REQUIRE(area->is_editable());

    int changes = 0;
    auto conn = area->on_text_changed().connect([&] { ++changes; });

    area->set_text("line one\nline two");
    REQUIRE(area->text() == "line one\nline two");
    REQUIRE(changes == 1);
    area->set_text("line one\nline two");
    REQUIRE(changes == 1);

    area->set_editable(false);
    REQUIRE_FALSE(area->is_editable());
    area->set_visible_rows(5);
    REQUIRE(area->visible_rows() == 5);
    area->set_placeholder("Notes");
    REQUIRE(area->placeholder() == "Notes");
    conn.disconnect();
}

TEST_CASE("TextArea moves and deletes complete character clusters", "[widgets][text_area][text]") {
    for (const std::string cluster : {"\u00E9",
                                      "\u0416",
                                      "\u754C",
                                      "e\u0301",
                                      "\U0001F44D\U0001F3FD",
                                      "\U0001F469\u200D\U0001F4BB",
                                      "\U0001F1FA\U0001F1F8"}) {
        INFO("cluster: " << cluster);
        auto area = nk::TextArea::create();
        auto key = [&](nk::KeyCode code) {
            REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = code}));
        };
        auto insert_marker = [&] {
            REQUIRE(area->handle_text_input_event(
                {.type = nk::TextInputEvent::Type::Commit, .text = "|"}));
        };

        area->set_text(cluster);
        key(nk::KeyCode::Backspace);
        CHECK(area->text().empty());

        area->set_text(cluster);
        key(nk::KeyCode::Home);
        key(nk::KeyCode::Delete);
        CHECK(area->text().empty());

        area->set_text(cluster);
        key(nk::KeyCode::Left);
        insert_marker();
        CHECK(area->text() == "|" + cluster);

        area->set_text(cluster);
        key(nk::KeyCode::Home);
        key(nk::KeyCode::Right);
        insert_marker();
        CHECK(area->text() == cluster + "|");
    }
}

TEST_CASE("TextArea vertical navigation lands on complete character clusters",
          "[widgets][text_area][text]") {
    auto area = nk::TextArea::create();
    auto key = [&](nk::KeyCode code) {
        REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = code}));
    };
    auto insert_marker = [&] {
        REQUIRE(
            area->handle_text_input_event({.type = nk::TextInputEvent::Type::Commit, .text = "|"}));
    };

    area->set_text("\u00E9x\n\u00E9");
    key(nk::KeyCode::Up);
    insert_marker();
    CHECK(area->text() == "\u00E9|x\n\u00E9");

    area->set_text("e\u0301\ne\u0301x");
    REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press,
                                    .key = nk::KeyCode::Home,
                                    .modifiers = nk::Modifiers::Ctrl}));
    key(nk::KeyCode::Right);
    key(nk::KeyCode::Down);
    insert_marker();
    CHECK(area->text() == "e\u0301\ne\u0301|x");

    area->set_text("\u754C\n");
    key(nk::KeyCode::Up);
    key(nk::KeyCode::Down);
    key(nk::KeyCode::Down);
    insert_marker();
    CHECK(area->text() == "\u754C\n|");
}

TEST_CASE("TextArea keeps newline edits separate from adjacent combining marks",
          "[widgets][text_area][text]") {
    auto area = nk::TextArea::create();
    area->set_text("x\n\u0301");
    REQUIRE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Backspace}));
    CHECK(area->text() == "x\n");
    REQUIRE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Backspace}));
    CHECK(area->text() == "x");
}

TEST_CASE("TextArea places the caret on the clicked line", "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->allocate({30, 40, 220, 100});
    area->set_text("first\nsecond\nthird");
    REQUIRE(area->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 38, .y = 69, .button = 1}));
    REQUIRE(area->handle_text_input_event({.type = nk::TextInputEvent::Type::Commit, .text = "|"}));
    CHECK(area->text() == "first\n|second\nthird");
}

TEST_CASE("TextArea keeps a preferred horizontal position across short lines",
          "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->allocate({0, 0, 240, 100});
    area->set_text("abcdef\nx\nabcdef");
    for (int i = 0; i < 2; ++i) {
        REQUIRE(
            area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Up}));
    }
    REQUIRE(area->handle_text_input_event({.type = nk::TextInputEvent::Type::Commit, .text = "|"}));
    CHECK(area->text() == "abcdef|\nx\nabcdef");
}

TEST_CASE(
    "TextArea allows navigation while read-only and keeps line and document commands distinct",
    "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->set_text("first\nlast");
    area->set_editable(false);
    REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Home}));
    CHECK_FALSE(area->handle_text_input_event(
        {.type = nk::TextInputEvent::Type::Commit, .text = "blocked"}));
    CHECK_FALSE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Backspace}));
    area->set_editable(true);
    REQUIRE(area->handle_text_input_event({.type = nk::TextInputEvent::Type::Commit, .text = "|"}));
    CHECK(area->text() == "first\n|last");
    REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press,
                                    .key = nk::KeyCode::Home,
                                    .modifiers = nk::Modifiers::Ctrl}));
    REQUIRE(area->handle_text_input_event({.type = nk::TextInputEvent::Type::Commit, .text = "|"}));
    CHECK(area->text() == "|first\n|last");
}

TEST_CASE("TextArea scrolls overflowing content and yields at its edge",
          "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->allocate({0, 0, 160, 56});
    area->set_text("zero\none\ntwo\nthree\nfour\nfive");
    const nk::MouseEvent scroll_up{
        .type = nk::MouseEvent::Type::Scroll, .x = 40, .y = 20, .scroll_dy = 100};
    REQUIRE(area->handle_mouse_event(scroll_up));
    CHECK_FALSE(area->handle_mouse_event(scroll_up));
    REQUIRE(area->handle_mouse_event({.type = nk::MouseEvent::Type::Scroll,
                                      .x = 40,
                                      .y = 20,
                                      .scroll_dy = -20,
                                      .precise_scrolling = true}));
    REQUIRE(area->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 8, .y = 9, .button = 1}));
    REQUIRE(area->handle_text_input_event({.type = nk::TextInputEvent::Type::Commit, .text = "|"}));
    CHECK(area->text() == "zero\n|one\ntwo\nthree\nfour\nfive");
}

TEST_CASE("TextArea reveals its caret after edits and viewport resizing",
          "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->allocate({30, 40, 160, 56});
    area->set_text(std::string(100, 'w') + "\n\n\n" + std::string(100, 'w'));
    const auto check_visible = [&] {
        const auto caret = area->text_input_caret_rect();
        const auto a = area->allocation();
        CHECK(caret.x >= a.x + 8);
        CHECK(caret.right() <= a.right() - 8 + 0.001F);
        CHECK(caret.y >= a.y + 8);
        CHECK(caret.bottom() <= a.bottom() - 8 + 0.001F);
    };
    check_visible();
    REQUIRE(area->cursor_position() == area->text().size());
    area->allocate({30, 40, 100, 40});
    check_visible();
    REQUIRE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    check_visible();
    REQUIRE(
        area->handle_text_input_event({.type = nk::TextInputEvent::Type::Commit, .text = "end"}));
    check_visible();
    REQUIRE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Backspace}));
    check_visible();
    area->allocate({30, 40, 1200, 200});
    check_visible();
    area->set_text("");
    const auto empty = area->text_input_caret_rect();
    CHECK(empty.x == 38);
    CHECK(empty.y == 48);
    CHECK(area->cursor_position() == 0);
}

TEST_CASE("TextArea pages through lines without losing the preferred x position",
          "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->allocate({0, 0, 200, 56});
    area->set_text("abcdef\nx\nabcdef\nx\nabcdef");
    int changes = 0;
    auto connection = area->on_text_changed().connect([&] { ++changes; });
    area->set_editable(false);
    REQUIRE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::PageUp}));
    CHECK(area->cursor_position() == 15);
    REQUIRE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::PageUp}));
    CHECK(area->cursor_position() == 6);
    REQUIRE(
        area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::PageDown}));
    CHECK(area->cursor_position() == 15);
    REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Home}));
    CHECK(area->cursor_position() == 9);
    REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(area->cursor_position() == 16);
    REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press,
                                    .key = nk::KeyCode::End,
                                    .modifiers = nk::Modifiers::Super}));
    CHECK(area->cursor_position() == area->text().size());
    CHECK(changes == 0);
    CHECK(connection.connected());
}

TEST_CASE("TextArea hit testing only chooses UTF-8 cluster boundaries",
          "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->allocate({0, 0, 400, 56});
    for (const std::string cluster :
         {"\u00E9", "\u754C", "e\u0301", "\U0001F469\u200D\U0001F4BB"}) {
        area->set_text(cluster + "x");
        for (int x = 1; x < 150; ++x) {
            REQUIRE(area->handle_mouse_event({.type = nk::MouseEvent::Type::Press,
                                              .x = static_cast<float>(x),
                                              .y = 10,
                                              .button = 1}));
            const auto position = area->cursor_position();
            CHECK((position == 0 || position == cluster.size() || position == cluster.size() + 1));
        }
    }
}

TEST_CASE("TextArea horizontal scrolling works in read-only mode and clamps invalid input",
          "[widgets][text_area][viewport]") {
    auto area = nk::TextArea::create();
    area->allocate({0, 0, 160, 56});
    area->set_text(std::string(100, 'w'));
    area->set_editable(false);
    REQUIRE(area->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Home}));
    const auto before = area->text_input_caret_rect();
    REQUIRE(area->handle_mouse_event({.type = nk::MouseEvent::Type::Scroll,
                                      .x = 40,
                                      .y = 20,
                                      .scroll_dy = -20,
                                      .precise_scrolling = true,
                                      .modifiers = nk::Modifiers::Shift}));
    CHECK(area->text_input_caret_rect().x == before.x - 20);
    CHECK_FALSE(area->handle_mouse_event({.type = nk::MouseEvent::Type::Scroll,
                                          .x = 40,
                                          .y = 20,
                                          .scroll_dx = std::numeric_limits<float>::quiet_NaN()}));
    CHECK(area->text_input_caret_rect().x == before.x - 20);
    REQUIRE(area->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Scroll, .x = 40, .y = 20, .scroll_dx = 1000}));
    CHECK(area->text_input_caret_rect().x == before.x);
    CHECK_FALSE(area->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Scroll, .x = 40, .y = 20, .scroll_dx = 1000}));
    CHECK(area->cursor_position() == 0);
}

TEST_CASE("TextArea clips scrolled text to its viewport and paints an empty caret",
          "[widgets][text_area][render]") {
    auto area = nk::TextArea::create();
    area->allocate({0, 0, 160, 56});
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);
    const auto pixels = [&] {
        nk::SnapshotContext context;
        static_cast<nk::Widget&>(*area).snapshot(context);
        const auto root = context.take_root();
        nk::SoftwareRenderer renderer;
        renderer.set_text_shaper(shaper.get());
        renderer.begin_frame({160, 56}, 1.0F);
        renderer.render(*root);
        renderer.end_frame();
        return std::vector<uint8_t>(renderer.pixel_data(), renderer.pixel_data() + 160 * 56 * 4);
    };
    const auto empty = pixels();
    area->set_text(std::string(100, 'W') + "\n" + std::string(100, 'W') + "\nlast");
    REQUIRE(area->handle_mouse_event({.type = nk::MouseEvent::Type::Scroll,
                                      .x = 40,
                                      .y = 20,
                                      .scroll_dx = -20,
                                      .scroll_dy = 5,
                                      .precise_scrolling = true}));
    const auto scrolled = pixels();
    bool changed_inside = false;
    for (int y = 0; y < 56; ++y) {
        for (int x = 0; x < 160; ++x) {
            const auto i = static_cast<std::size_t>((y * 160 + x) * 4);
            const bool same =
                std::equal(empty.data() + i, empty.data() + i + 4, scrolled.data() + i);
            if (x < 8 || x >= 152 || y < 8 || y >= 48) {
                REQUIRE(same);
            } else {
                changed_inside = changed_inside || !same;
            }
        }
    }
    CHECK(changed_inside);
    area->set_text("");
    area->set_placeholder("Write something");
    const auto placeholder = pixels();
    area->on_focus_changed(true);
    const auto focused = pixels();
    CHECK(placeholder != focused);
    area->allocate({0, 0, 0, 0});
    nk::SnapshotContext context;
    static_cast<nk::Widget&>(*area).snapshot(context);
    CHECK(context.take_root() != nullptr);
}

TEST_CASE("ColorWell round-trips its color", "[widgets][color_well]") {
    auto well = nk::ColorWell::create();
    const nk::Color red{1.0F, 0.0F, 0.0F, 1.0F};
    well->set_color(red);
    REQUIRE(well->color() == red);
}

TEST_CASE("Calendar validates dates and navigates Gregorian boundaries", "[widgets][calendar]") {
    auto calendar = nk::Calendar::create();
    calendar->set_selected_date({2000, 2, 29});
    calendar->set_selected_date({1900, 2, 29});
    calendar->set_selected_date({2025, 2, 29});
    calendar->set_selected_date({2026, 257, 1});
    CHECK(calendar->selected_date() == nk::Date{2000, 2, 29});
    calendar->set_displayed_month(2024, 2);
    calendar->set_displayed_month(2024, 13);
    CHECK(calendar->displayed_month() == 2);

    std::vector<nk::Date> selected;
    auto connection =
        calendar->on_date_selected().connect([&](nk::Date d) { selected.push_back(d); });
    const auto press = [&](nk::KeyCode key) {
        REQUIRE(calendar->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = key}));
    };
    press(nk::KeyCode::Right);
    CHECK(calendar->selected_date() == nk::Date{2000, 3, 1});
    press(nk::KeyCode::Left);
    CHECK(calendar->selected_date() == nk::Date{2000, 2, 29});
    calendar->set_selected_date({2024, 1, 3});
    press(nk::KeyCode::Up);
    CHECK(calendar->selected_date() == nk::Date{2023, 12, 27});
    CHECK(calendar->displayed_year() == 2023);
    CHECK(calendar->displayed_month() == 12);
    press(nk::KeyCode::Down);
    CHECK(calendar->selected_date() == nk::Date{2024, 1, 3});
    calendar->set_selected_date({1, 1, 1});
    press(nk::KeyCode::Left);
    CHECK(calendar->selected_date() == nk::Date{1, 1, 1});
    calendar->set_selected_date({9999, 12, 31});
    press(nk::KeyCode::Right);
    CHECK(calendar->selected_date() == nk::Date{9999, 12, 31});
    calendar->set_displayed_month(9999, 12);
    calendar->go_next_month();
    CHECK(calendar->displayed_month() == 12);
    CHECK(selected.size() == 4);
}

TEST_CASE("Calendar pages clamp to leap days and cross year boundaries", "[widgets][calendar]") {
    auto cal = nk::Calendar::create();
    cal->set_selected_date({2024, 1, 31});
    cal->set_displayed_month(2024, 1);
    REQUIRE(
        cal->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::PageDown}));
    CHECK(cal->selected_date() == nk::Date{2024, 2, 29});
    CHECK(cal->accessible()->value() == "2024-02-29");
    for (int i = 0; i < 2; ++i) {
        REQUIRE(
            cal->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::PageUp}));
    }
    CHECK(cal->selected_date() == nk::Date{2023, 12, 29});
}

TEST_CASE("Calendar selects dates and navigates months with wraparound", "[widgets][calendar]") {
    auto cal = nk::Calendar::create();

    const nk::Date date{2026, 6, 15};
    cal->set_selected_date(date);
    REQUIRE(cal->selected_date() == date);

    cal->set_displayed_month(2026, 12);
    REQUIRE(cal->displayed_year() == 2026);
    REQUIRE(cal->displayed_month() == 12);

    cal->go_next_month();
    REQUIRE(cal->displayed_year() == 2027);
    REQUIRE(cal->displayed_month() == 1);

    cal->set_displayed_month(2026, 1);
    cal->go_previous_month();
    REQUIRE(cal->displayed_year() == 2025);
    REQUIRE(cal->displayed_month() == 12);
}

namespace {

class SnapshotButton : public nk::Button {
public:
    static std::shared_ptr<SnapshotButton> create(std::string label) {
        return std::shared_ptr<SnapshotButton>(new SnapshotButton(std::move(label)));
    }

    void snapshot_for_test(nk::SnapshotContext& ctx) const { snapshot(ctx); }

private:
    explicit SnapshotButton(std::string label) : nk::Button(std::move(label)) {}
};

class SnapshotSwitchRow : public nk::SwitchRow {
public:
    static std::shared_ptr<SnapshotSwitchRow> create(std::string title, std::string subtitle) {
        return std::shared_ptr<SnapshotSwitchRow>(
            new SnapshotSwitchRow(std::move(title), std::move(subtitle)));
    }

    void snapshot_for_test(nk::SnapshotContext& ctx) const { snapshot(ctx); }

private:
    SnapshotSwitchRow(std::string title, std::string subtitle)
        : nk::SwitchRow(std::move(title), std::move(subtitle)) {}
};

class SnapshotHeaderbar : public nk::Headerbar {
public:
    static std::shared_ptr<SnapshotHeaderbar> create(std::string title) {
        return std::shared_ptr<SnapshotHeaderbar>(new SnapshotHeaderbar(std::move(title)));
    }

    void snapshot_for_test(nk::SnapshotContext& ctx) const { snapshot(ctx); }

private:
    explicit SnapshotHeaderbar(std::string title) : nk::Headerbar(std::move(title)) {}
};

class FixedWidget final : public nk::Widget {
public:
    static std::shared_ptr<FixedWidget> create(float width) {
        return std::shared_ptr<FixedWidget>(new FixedWidget(width));
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*constraints*/) const override {
        return {width_, 30.0F, width_, 30.0F};
    }

private:
    explicit FixedWidget(float width) : width_(width) {}

    float width_ = 0.0F;
};

const nk::TextNode* find_text_node(const nk::RenderNode& node) {
    if (node.kind() == nk::RenderNodeKind::Text) {
        return static_cast<const nk::TextNode*>(&node);
    }
    for (const auto& child : node.children()) {
        if (child) {
            if (const auto* found = find_text_node(*child)) {
                return found;
            }
        }
    }
    return nullptr;
}

const nk::TextNode* find_text_node(const nk::RenderNode& node, std::string_view text) {
    if (node.kind() == nk::RenderNodeKind::Text) {
        const auto* text_node = static_cast<const nk::TextNode*>(&node);
        if (text_node->text() == text) {
            return text_node;
        }
    }
    for (const auto& child : node.children()) {
        if (child) {
            if (const auto* found = find_text_node(*child, text)) {
                return found;
            }
        }
    }
    return nullptr;
}

bool contains_node_kind(const nk::RenderNode& node, nk::RenderNodeKind kind) {
    if (node.kind() == kind) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (child != nullptr && contains_node_kind(*child, kind)) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("Button labels elide instead of painting past the body", "[widgets][button]") {
    const std::string label = "Show Preferences Sheet";

    SECTION("an under-allocated button truncates with an ellipsis") {
        auto button = SnapshotButton::create(label);
        button->allocate({0.0F, 0.0F, 80.0F, 36.0F});
        nk::SnapshotContext ctx;
        button->snapshot_for_test(ctx);

        const auto root = ctx.take_root();
        REQUIRE(root != nullptr);
        const auto* text = find_text_node(*root);
        REQUIRE(text != nullptr);
        REQUIRE(text->text() != label);
        REQUIRE(text->text().ends_with("…"));
    }

    SECTION("a naturally sized button keeps its full label") {
        auto button = SnapshotButton::create(label);
        button->allocate({0.0F, 0.0F, 400.0F, 36.0F});
        nk::SnapshotContext ctx;
        button->snapshot_for_test(ctx);

        const auto root = ctx.take_root();
        REQUIRE(root != nullptr);
        const auto* text = find_text_node(*root);
        REQUIRE(text != nullptr);
        REQUIRE(text->text() == label);
    }
}

TEST_CASE("WindowTitle centers its subtitle and Headerbar can center that widget",
          "[widgets][window_title][headerbar]") {
    auto heading = nk::WindowTitle::create("Notes");
    heading->allocate({0.0F, 0.0F, 200.0F, 46.0F});
    nk::Widget& heading_widget = *heading;
    nk::SnapshotContext alone;
    heading_widget.snapshot(alone);
    const auto alone_root = alone.take_root();
    REQUIRE(alone_root != nullptr);
    const auto* title_only = find_text_node(*alone_root, "Notes");
    REQUIRE(title_only != nullptr);
    const float single_line_y = title_only->bounds().y;

    heading->set_subtitle("Today");
    heading->allocate({0.0F, 0.0F, 200.0F, 46.0F});
    nk::SnapshotContext stacked;
    heading_widget.snapshot(stacked);
    const auto stacked_root = stacked.take_root();
    REQUIRE(stacked_root != nullptr);
    const auto* title = find_text_node(*stacked_root, "Notes");
    const auto* subtitle = find_text_node(*stacked_root, "Today");
    REQUIRE(title != nullptr);
    REQUIRE(subtitle != nullptr);
    CHECK(title->bounds().y < single_line_y);
    CHECK(subtitle->bounds().y >= title->bounds().bottom());

    auto bar = SnapshotHeaderbar::create("Document title");
    auto leading = FixedWidget::create(64.0F);
    auto trailing = FixedWidget::create(72.0F);
    bar->add_leading(leading);
    bar->add_trailing(trailing);
    bar->set_title_widget(heading);
    bar->allocate({0.0F, 0.0F, 520.0F, 46.0F});
    CHECK(bar->title_widget() == heading.get());
    CHECK(heading->allocation().x >= leading->allocation().right());
    CHECK(heading->allocation().right() <= trailing->allocation().x);

    nk::SnapshotContext with_widget;
    bar->snapshot_for_test(with_widget);
    const auto widget_root = with_widget.take_root();
    REQUIRE(widget_root != nullptr);
    CHECK(find_text_node(*widget_root, "Notes") != nullptr);
    CHECK(find_text_node(*widget_root, "Today") != nullptr);
    CHECK(find_text_node(*widget_root, "Document title") == nullptr);

    auto switcher = nk::SegmentedControl::create();
    switcher->set_segments({"Inbox", "Archive"});
    bar->set_title_widget(switcher);
    bar->allocate({0.0F, 0.0F, 520.0F, 46.0F});
    CHECK(switcher->allocation().x >= leading->allocation().right());
    CHECK(switcher->allocation().right() <= trailing->allocation().x);

    bar->set_title_widget(nullptr);
    CHECK(bar->title_widget() == nullptr);
    bar->allocate({0.0F, 0.0F, 520.0F, 46.0F});
    nk::SnapshotContext restored;
    bar->snapshot_for_test(restored);
    const auto restored_root = restored.take_root();
    REQUIRE(restored_root != nullptr);
    CHECK(find_text_node(*restored_root, "Document title") != nullptr);
}

TEST_CASE("Headerbar keeps actions clear of its title and exposes window controls",
          "[widgets][headerbar][accessibility]") {
    auto headerbar = SnapshotHeaderbar::create("Document title");
    auto leading = FixedWidget::create(64.0F);
    auto trailing = FixedWidget::create(72.0F);
    headerbar->add_leading(leading);
    headerbar->add_trailing(trailing);
    headerbar->allocate({0.0F, 0.0F, 520.0F, 46.0F});

    nk::SnapshotContext context;
    headerbar->snapshot_for_test(context);
    const auto root = context.take_root();
    REQUIRE(root != nullptr);
    const auto* title = find_text_node(*root, "Document title");
    REQUIRE(title != nullptr);
    CHECK(find_text_node(*root, "×") != nullptr);
    CHECK_FALSE(contains_node_kind(*root, nk::RenderNodeKind::Line));
    CHECK(title->bounds().x >= leading->allocation().right());
    CHECK(title->bounds().right() <= trailing->allocation().x);

    std::vector<std::string> accessible_controls;
    for (const auto& child : headerbar->children()) {
        if (const auto* accessible = child->accessible();
            accessible != nullptr && accessible->role() == nk::AccessibleRole::Button &&
            child->is_visible()) {
            accessible_controls.emplace_back(accessible->name());
            CHECK(accessible->supports_action(nk::AccessibleAction::Activate));
        }
    }
    CHECK(accessible_controls == std::vector<std::string>{"Minimize", "Maximize", "Close"});
    REQUIRE(headerbar->accessible() != nullptr);
    CHECK(headerbar->accessible()->role() == nk::AccessibleRole::Group);
    CHECK(nk::atspi_role_name("group") == "panel");
    CHECK(headerbar->centering_policy() == nk::HeaderbarCenteringPolicy::Strict);
}

TEST_CASE("Headerbar moves trailing actions that do not fit into an overflow popover",
          "[widgets][headerbar]") {
    auto wide = SnapshotHeaderbar::create("Title");
    auto first = nk::Button::create("More");
    auto second = FixedWidget::create(80.0F);
    wide->add_trailing(first);
    wide->add_trailing(second);
    const auto fitted = wide->measure({0.0F, 0.0F, 1200.0F, 46.0F});
    wide->allocate({0.0F, 0.0F, fitted.natural_width + 80.0F, 46.0F});
    CHECK(first->parent() == wide.get());
    CHECK(second->parent() == wide.get());
    CHECK(second->allocation().width == Catch::Approx(80.0F));

    auto bar = SnapshotHeaderbar::create("Title");
    bar->set_window_controls_enabled(false);
    auto overflowed = nk::Button::create("More");
    auto kept = FixedWidget::create(80.0F);
    auto leading = FixedWidget::create(40.0F);
    bar->add_leading(leading);
    bar->add_trailing(overflowed);
    bar->add_trailing(kept);
    bar->allocate({0.0F, 0.0F, 250.0F, 46.0F});

    CHECK(leading->parent() == bar.get());
    CHECK(kept->parent() == bar.get());
    CHECK(kept->allocation().width == Catch::Approx(80.0F));
    CHECK(overflowed->parent() != bar.get());
    CHECK(overflowed->parent() != nullptr);

    nk::SnapshotContext context;
    bar->snapshot_for_test(context);
    const auto root = context.take_root();
    REQUIRE(root != nullptr);
    CHECK(find_text_node(*root, "Title") != nullptr);
    CHECK(find_text_node(*root, "…") != nullptr);

    bool opened = false;
    nk::Popover* popover = nullptr;
    for (const auto& child : bar->children()) {
        if (auto* candidate = dynamic_cast<nk::Popover*>(child.get())) {
            popover = candidate;
        }
    }
    REQUIRE(popover != nullptr);
    CHECK_FALSE(popover->is_open());
    for (float x = 0.0F; x < 250.0F && !popover->is_open(); x += 4.0F) {
        bar->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Press, .x = x, .y = 20.0F, .button = 1});
        bar->handle_mouse_event(
            {.type = nk::MouseEvent::Type::Release, .x = x, .y = 20.0F, .button = 1});
        opened = popover->is_open();
    }
    CHECK(opened);
    CHECK(bar->hit_test({8.0F, 200.0F}));

    int clicks = 0;
    auto connection = overflowed->on_clicked().connect([&] { ++clicks; });
    CHECK(overflowed->handle_key_event(
        {.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(clicks == 1);
    connection.disconnect();

    bar->allocate({0.0F, 0.0F, fitted.natural_width + 80.0F, 46.0F});
    CHECK_FALSE(popover->is_open());
    CHECK(overflowed->parent() == bar.get());
    CHECK(kept->parent() == bar.get());
}

TEST_CASE("Headerbar centers titles, follows decoration layout, and exposes back navigation",
          "[widgets][headerbar][accessibility]") {
    auto headerbar = SnapshotHeaderbar::create("Centered");
    headerbar->set_decoration_layout("close:");
    headerbar->set_show_back_button(true);
    headerbar->allocate({0.0F, 0.0F, 800.0F, 46.0F});

    nk::SnapshotContext context;
    headerbar->snapshot_for_test(context);
    const auto root = context.take_root();
    REQUIRE(root != nullptr);
    const auto* title = find_text_node(*root, "Centered");
    REQUIRE(title != nullptr);
    constexpr float estimated_title_width = 8.0F * 14.0F * 0.55F;
    CHECK(title->bounds().x == Catch::Approx((800.0F - estimated_title_width) * 0.5F));
    CHECK(headerbar->decoration_layout() == "close:");
    CHECK(headerbar->shows_back_button());

    bool back_requested = false;
    auto connection = headerbar->on_back_requested().connect([&] { back_requested = true; });
    bool saw_back = false;
    bool saw_visible_close_at_start = false;
    for (const auto& child : headerbar->children()) {
        const auto* accessible = child->accessible();
        if (accessible == nullptr || accessible->role() != nk::AccessibleRole::Button) {
            continue;
        }
        CHECK(accessible->description() == accessible->name());
        if (accessible->name() == "Back") {
            saw_back = child->is_visible();
            REQUIRE(accessible->perform_action(nk::AccessibleAction::Activate));
        } else if (accessible->name() == "Close") {
            saw_visible_close_at_start = child->is_visible() && child->allocation().x < 100.0F;
        } else {
            CHECK_FALSE(child->is_visible());
        }
    }
    CHECK(saw_back);
    CHECK(saw_visible_close_at_start);
    CHECK(back_requested);
    connection.disconnect();
}

TEST_CASE("Boxed-list rows wrap their control and keep focus on it",
          "[widgets][preferences][gnome]") {
    SECTION("SwitchRow round-trips and reports toggles") {
        auto row = nk::SwitchRow::create("Show Sidebar", "Keep the sidebar visible");
        REQUIRE(row->suffix() != nullptr);
        CHECK_FALSE(row->is_active());

        bool observed = false;
        auto connection = row->on_toggled().connect([&](bool active) { observed = active; });
        row->set_active(true);
        CHECK(row->is_active());
        CHECK(observed);
        connection.disconnect();
    }

    SECTION("Activating a SwitchRow's background toggles the control") {
        // The HIG rule: a click on the row background activates its control.
        auto row = nk::SwitchRow::create("Show Sidebar");
        REQUIRE_FALSE(row->is_active());
        row->on_activated().emit();
        CHECK(row->is_active());
        row->on_activated().emit();
        CHECK_FALSE(row->is_active());
    }

    SECTION("The row itself stays out of the focus order") {
        // Controls are focusable, rows are not, so users tab between controls
        // rather than through inert rows.
        auto row = nk::SwitchRow::create("Show Sidebar");
        CHECK(row->is_activatable());
        CHECK_FALSE(row->is_focusable());
    }

    SECTION("ComboRow round-trips its selection") {
        auto row = nk::ComboRow::create("Accent", "Follows the system accent");
        row->set_items({"Blue", "Teal", "Green"});
        int selected = -1;
        auto connection = row->on_selection_changed().connect([&](int index) { selected = index; });
        row->set_selected_index(2);
        CHECK(row->selected_index() == 2);
        CHECK(selected == 2);
        connection.disconnect();
    }

    SECTION("EntryRow round-trips its text") {
        auto row = nk::EntryRow::create("Display Name");
        row->set_placeholder("Your name");
        std::string observed;
        auto connection =
            row->on_text_changed().connect([&](std::string_view text) { observed = text; });
        row->set_text("NodalKit");
        CHECK(row->text() == "NodalKit");
        CHECK(observed == "NodalKit");
        connection.disconnect();
    }

    SECTION("PasswordRow masks text and stays out of the focus order") {
        auto row = nk::PasswordRow::create("Password", "At least 8 characters");
        CHECK_FALSE(row->is_focusable());
        auto* field = dynamic_cast<nk::TextField*>(row->suffix());
        REQUIRE(field != nullptr);
        CHECK(field->is_focusable());
        CHECK(field->is_secure_text_entry());
        row->set_placeholder("Secret");
        std::string observed;
        auto connection = row->on_text_changed().connect(
            [&](std::string_view text) { observed = std::string(text); });
        row->set_text("hunter2");
        CHECK(row->text() == "hunter2");
        CHECK(observed == "hunter2");
        auto group = nk::PreferencesGroup::create("Security");
        group->add(row);
        CHECK(group->rows().size() == 1);
        connection.disconnect();
    }

    SECTION("SpinRow edits a number and stays out of the focus order") {
        auto row = nk::SpinRow::create("Volume", "Output level");
        CHECK_FALSE(row->is_focusable());
        auto* spin = dynamic_cast<nk::SpinButton*>(row->suffix());
        REQUIRE(spin != nullptr);
        CHECK(spin->is_focusable());
        row->set_range(0.0, 10.0);
        row->set_step(0.5);
        row->set_precision(1);
        double observed = -1.0;
        auto connection = row->on_value_changed().connect([&](double value) { observed = value; });
        row->set_value(3.5);
        CHECK(row->value() == Catch::Approx(3.5));
        CHECK(observed == Catch::Approx(3.5));
        row->set_value(50.0);
        CHECK(row->value() == Catch::Approx(10.0));
        CHECK(observed == Catch::Approx(10.0));
        auto group = nk::PreferencesGroup::create("Sound");
        group->add(row);
        CHECK(group->rows().size() == 1);
        connection.disconnect();
    }

    SECTION("A switch row paints its title, subtitle, and control") {
        // Colors resolve during snapshot, so only rendering exercises that path.
        auto row = SnapshotSwitchRow::create("Show Sidebar", "Keep the sidebar visible");
        row->allocate({0.0F, 0.0F, 420.0F, 66.0F});
        nk::SnapshotContext ctx;
        row->snapshot_for_test(ctx);

        const auto root = ctx.take_root();
        REQUIRE(root != nullptr);
        CHECK(find_text_node(*root, "Show Sidebar") != nullptr);
        CHECK(find_text_node(*root, "Keep the sidebar visible") != nullptr);
    }

    SECTION("Every row type carries the shared preferences-row style class") {
        // The subclasses add no colors of their own; they inherit the
        // preferences-row rule, so losing that class would silently unstyle them.
        for (const std::shared_ptr<nk::PreferencesRow>& row :
             {std::static_pointer_cast<nk::PreferencesRow>(nk::SwitchRow::create("a")),
              std::static_pointer_cast<nk::PreferencesRow>(nk::ComboRow::create("b")),
              std::static_pointer_cast<nk::PreferencesRow>(nk::EntryRow::create("c")),
              std::static_pointer_cast<nk::PreferencesRow>(nk::PasswordRow::create("d")),
              std::static_pointer_cast<nk::PreferencesRow>(nk::SpinRow::create("e"))}) {
            CHECK(row->has_style_class("preferences-row"));
        }
    }
}

TEST_CASE("PreferencesRow caps a wide suffix so the title keeps its text",
          "[widgets][preferences]") {
    auto row = nk::PreferencesRow::create("Deadzone response");
    row->set_suffix(FixedWidget::create(450.0F));
    row->allocate({0.0F, 0.0F, 499.0F, 50.0F});

    // A 450 px control in a 499 px row is capped at 60 % of the row width
    // instead of squeezing the title into an ellipsis, and stays glued to the
    // row's trailing padding.
    const auto* suffix = row->suffix();
    REQUIRE(suffix != nullptr);
    CHECK(suffix->allocation().width == Catch::Approx(499.0F * 0.6F).margin(0.5F));
    CHECK(suffix->allocation().right() == Catch::Approx(499.0F - 16.0F).margin(0.5F));

    // A suffix narrower than the cap keeps its natural width.
    auto short_row = nk::PreferencesRow::create("Preferred device");
    short_row->set_suffix(FixedWidget::create(120.0F));
    short_row->allocate({0.0F, 0.0F, 499.0F, 50.0F});
    CHECK(short_row->suffix()->allocation().width == Catch::Approx(120.0F).margin(0.5F));

    SECTION("A capped suffix leaves the full title in the paint output") {
        auto painted = SnapshotSwitchRow::create("Deadzone response", "Fallback curve");
        painted->set_suffix(FixedWidget::create(450.0F));
        painted->allocate({0.0F, 0.0F, 499.0F, 66.0F});
        nk::SnapshotContext ctx;
        painted->snapshot_for_test(ctx);
        const auto root = ctx.take_root();
        REQUIRE(root != nullptr);
        CHECK(find_text_node(*root, "Deadzone response") != nullptr);
    }
}

TEST_CASE("Headerbar stacks a subtitle under the title", "[widgets][headerbar][gnome]") {
    auto headerbar = SnapshotHeaderbar::create("Workspace");
    CHECK(headerbar->subtitle().empty());

    const nk::Constraints constraints{0.0F, 0.0F, 800.0F, 46.0F};
    const float title_only_width = headerbar->measure(constraints).natural_width;

    // A subtitle wider than the title must widen the heading block, otherwise
    // centering would squeeze it and elide text that had room.
    headerbar->set_subtitle("A considerably longer secondary line of text");
    CHECK(headerbar->subtitle() == "A considerably longer secondary line of text");
    CHECK(headerbar->measure(constraints).natural_width > title_only_width);

    // A subtitle narrower than the title leaves the heading width to the title.
    headerbar->set_subtitle("ok");
    CHECK(headerbar->measure(constraints).natural_width == Catch::Approx(title_only_width));

    // The subtitle reaches assistive technology as the row's description.
    REQUIRE(headerbar->accessible() != nullptr);
    CHECK(headerbar->accessible()->description() == "ok");

    SECTION("both lines actually paint") {
        // Measuring is not enough: the subtitle's color is resolved during
        // snapshot, so only rendering exercises that path.
        headerbar->set_subtitle("Settings");
        headerbar->allocate({0.0F, 0.0F, 800.0F, 46.0F});
        nk::SnapshotContext ctx;
        headerbar->snapshot_for_test(ctx);

        const auto root = ctx.take_root();
        REQUIRE(root != nullptr);
        CHECK(find_text_node(*root, "Workspace") != nullptr);
        CHECK(find_text_node(*root, "Settings") != nullptr);
    }
}

TEST_CASE("AboutDialog omits empty fields and reports link activation", "[widgets][about][gnome]") {
    nk::AboutInfo info;
    info.application_name = "NodalKit Showcase";
    info.version = "0.1.0";
    info.comments = "A C++20 desktop GUI toolkit";
    info.website = "https://example.invalid/nodalkit";

    auto about = nk::AboutDialog::create(info);
    REQUIRE(about != nullptr);

    // Activating a link row reports the URL rather than opening it: choosing a
    // browser is the application's decision, not the toolkit's.
    std::string activated;
    auto connection =
        about->on_link_activated().connect([&](std::string_view url) { activated = url; });

    std::size_t activatable_rows = 0;
    const std::function<void(const nk::Widget&)> visit = [&](const nk::Widget& widget) {
        for (const auto& child : widget.children()) {
            if (const auto* row = dynamic_cast<const nk::PreferencesRow*>(child.get());
                row != nullptr && row->is_activatable()) {
                ++activatable_rows;
                const_cast<nk::PreferencesRow*>(row)->on_activated().emit();
            }
            visit(*child);
        }
    };
    visit(about->dialog());

    // Only the website was supplied, so "Report an Issue" must not appear.
    CHECK(activatable_rows == 1);
    CHECK(activated == "https://example.invalid/nodalkit");
    connection.disconnect();

    REQUIRE(!about->dialog().children().empty());
    const auto content = about->dialog().children().front();
    REQUIRE(!content->children().empty());
    const auto* first = dynamic_cast<const nk::Label*>(content->children().front().get());
    REQUIRE(first != nullptr);
    CHECK(first->text() == info.application_name);
}

TEST_CASE("AboutDialog centers a logo above the application name", "[widgets][about][gnome]") {
    auto logo = nk::ImageView::create();
    const std::uint32_t pixel = 0xFF2266CCU;
    logo->update_pixel_buffer(&pixel, 1, 1);

    nk::AboutInfo info;
    info.application_name = "NodalKit Showcase";
    info.version = "0.1.0";
    info.logo = logo;
    info.website = "https://example.invalid/nodalkit";

    auto about = nk::AboutDialog::create(info);
    const auto fitted = about->dialog().measure(nk::Constraints::unbounded());
    about->dialog().allocate(
        {0.0F, 0.0F, std::max(480.0F, fitted.natural_width), fitted.natural_height});

    const nk::Label* name = nullptr;
    const std::function<void(const nk::Widget&)> visit = [&](const nk::Widget& widget) {
        for (const auto& child : widget.children()) {
            if (const auto* label = dynamic_cast<const nk::Label*>(child.get());
                label != nullptr && label->text() == info.application_name) {
                name = label;
            }
            visit(*child);
        }
    };
    visit(about->dialog());
    REQUIRE(name != nullptr);
    CHECK(logo->allocation().height > 0.0F);
    CHECK(logo->allocation().bottom() <= name->allocation().y);
    const auto* column = name->parent();
    REQUIRE(column != nullptr);
    const float logo_center = logo->allocation().x + (logo->allocation().width * 0.5F);
    const float column_center = column->allocation().x + (column->allocation().width * 0.5F);
    CHECK(logo_center == Catch::Approx(column_center).margin(1.0F));

    std::string activated;
    auto connection = about->on_link_activated().connect(
        [&](std::string_view url) { activated = std::string(url); });
    const std::function<void(nk::Widget&)> activate = [&](nk::Widget& widget) {
        for (const auto& child : widget.children()) {
            if (auto* row = dynamic_cast<nk::PreferencesRow*>(child.get());
                row != nullptr && row->is_activatable()) {
                row->on_activated().emit();
            }
            activate(*child);
        }
    };
    activate(about->dialog());
    CHECK(activated == info.website);
    connection.disconnect();
}

TEST_CASE("ContextMenu maps only while open and separates dismissal from activation",
          "[widgets][context_menu]") {
    auto menu = nk::ContextMenu::create();
    menu->add_item("Cut");
    menu->add_item("Copy");
    CHECK_FALSE(menu->is_open());
    CHECK_FALSE(menu->is_visible());

    int dismissals = 0;
    int activated = -1;
    [[maybe_unused]] auto dismissed_connection =
        menu->on_dismissed().connect([&dismissals] { ++dismissals; });
    [[maybe_unused]] auto activated_connection =
        menu->on_item_activated().connect([&activated](int index) { activated = index; });

    // Escape dismisses, unmaps, and fires on_dismissed without activating.
    menu->show_at({40.0F, 40.0F});
    REQUIRE(menu->is_open());
    REQUIRE(menu->is_visible());
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape});
    CHECK_FALSE(menu->is_open());
    CHECK_FALSE(menu->is_visible());
    CHECK(dismissals == 1);
    CHECK(activated == -1);

    // Activating an item unmaps the menu but fires only on_item_activated.
    menu->show_at({40.0F, 40.0F});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return});
    CHECK_FALSE(menu->is_open());
    CHECK_FALSE(menu->is_visible());
    CHECK(activated == 0);
    CHECK(dismissals == 1);

    // Dismissing an already closed menu is a no-op: no second signal.
    menu->dismiss();
    CHECK(dismissals == 1);
}

namespace {

void collect_text(const nk::RenderNode& node, std::string& out) {
    if (node.kind() == nk::RenderNodeKind::Text) {
        out += static_cast<const nk::TextNode&>(node).text();
        out += '\n';
    }
    for (const auto& child : node.children()) {
        if (child) {
            collect_text(*child, out);
        }
    }
}

std::string painted_text(nk::Widget& widget) {
    nk::SnapshotContext snapshot;
    widget.snapshot(snapshot);
    auto root = snapshot.take_root();
    std::string text;
    if (root) {
        collect_text(*root, text);
    }
    return text;
}

} // namespace

TEST_CASE("ContextMenu uses the shared menu model", "[widgets][context_menu]") {
    auto menu = nk::ContextMenu::create();
    menu->set_items({
        nk::NativeMenuItem::action(
            "Save",
            "file.save",
            nk::NativeMenuShortcut{nk::KeyCode::S, nk::NativeMenuModifier::Ctrl}),
        nk::NativeMenuItem::make_separator(),
        nk::NativeMenuItem::action("Disabled", "file.disabled"),
        nk::NativeMenuItem::submenu("Share", {nk::NativeMenuItem::action("Export", "file.export")}),
    });

    auto actions = std::make_shared<nk::ActionGroup>();
    auto save = std::make_shared<nk::Action>("file.save");
    save->set_checkable(true);
    save->set_checked(true);
    auto disabled = std::make_shared<nk::Action>("file.disabled");
    disabled->set_enabled(false);
    auto exported = std::make_shared<nk::Action>("file.export");
    actions->add(save);
    actions->add(disabled);
    actions->add(exported);
    menu->set_action_group(actions);

    int saves = 0;
    int exports = 0;
    [[maybe_unused]] auto save_connection = save->on_activated().connect([&saves] { ++saves; });
    [[maybe_unused]] auto export_connection =
        exported->on_activated().connect([&exports] { ++exports; });
    std::string reported;
    int index = -1;
    [[maybe_unused]] auto action_connection = menu->on_action().connect(
        [&reported](std::string_view name) { reported = std::string(name); });
    [[maybe_unused]] auto index_connection =
        menu->on_item_activated().connect([&index](int value) { index = value; });

    menu->show_at({20.0F, 20.0F});
    const auto painted = painted_text(*menu);
    CHECK(painted.find("Ctrl+S") != std::string::npos);
    CHECK(painted.find("\u2713 Save") != std::string::npos);

    menu->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 40.0F, .y = 30.0F, .button = 1});
    menu->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 40.0F, .y = 90.0F, .button = 1});
    CHECK(menu->is_open());
    CHECK(saves == 0);

    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return});
    CHECK_FALSE(menu->is_open());
    CHECK(saves == 1);
    CHECK(index == 0);
    CHECK(reported.empty());

    index = -1;
    menu->show_at({20.0F, 20.0F});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Right});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return});
    CHECK(exports == 1);
    CHECK(index == -1);
    CHECK_FALSE(menu->is_open());

    menu->set_action_group(nullptr);
    menu->set_items({nk::NativeMenuItem::action("Quit", "app.quit")});
    menu->show_at({20.0F, 20.0F});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down});
    menu->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return});
    CHECK(reported == "app.quit");
    CHECK(index == 0);
}

void collect_rounded_colors(const nk::RenderNode& node, std::vector<nk::Color>& colors) {
    if (node.kind() == nk::RenderNodeKind::RoundedRect) {
        colors.push_back(static_cast<const nk::RoundedRectNode&>(node).color());
    }
    for (const auto& child : node.children()) {
        if (child) {
            collect_rounded_colors(*child, colors);
        }
    }
}

TEST_CASE("ExpanderRow reveals an indented child and lets the next row move up",
          "[widgets][preferences]") {
    auto expander = nk::ExpanderRow::create("Details", "Optional notes");
    auto body = nk::Label::create("Body text");
    expander->set_child(body);
    CHECK_FALSE(expander->is_expanded());
    CHECK_FALSE(body->is_visible());
    REQUIRE(expander->accessible() != nullptr);
    CHECK(expander->accessible()->role() == nk::AccessibleRole::ToggleButton);
    CHECK(expander->accessible()->name() == "Details");
    CHECK_FALSE(nk::has_flag(expander->state_flags(), nk::StateFlags::Checked));

    auto next = nk::ActionRow::create("Next");
    auto group = nk::PreferencesGroup::create();
    group->add(expander);
    group->add(next);
    group->allocate({0.0F, 0.0F, 420.0F, 400.0F});
    const float collapsed_next_y = next->allocation().y;

    int changes = 0;
    [[maybe_unused]] auto connection =
        expander->on_expanded_changed().connect([&changes](bool) { ++changes; });
    CHECK(
        expander->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Space}));
    CHECK(expander->is_expanded());
    CHECK(nk::has_flag(expander->state_flags(), nk::StateFlags::Checked));
    CHECK(changes == 1);

    group->allocate({0.0F, 0.0F, 420.0F, 400.0F});
    CHECK(body->is_visible());
    CHECK(body->allocation().x >= expander->allocation().x + 24.0F);
    CHECK(next->allocation().y > collapsed_next_y);

    const float body_y = body->allocation().y + 1.0F;
    CHECK_FALSE(expander->handle_mouse_event({.type = nk::MouseEvent::Type::Release,
                                              .x = body->allocation().x + 4.0F,
                                              .y = body_y,
                                              .button = 1}));
    CHECK(expander->is_expanded());

    expander->set_expanded(false);
    group->allocate({0.0F, 0.0F, 420.0F, 400.0F});
    CHECK_FALSE(body->is_visible());
    CHECK(next->allocation().y == Catch::Approx(collapsed_next_y));
    CHECK(changes == 2);
}

TEST_CASE("ActionRow activates and shows a trailing chevron", "[widgets][preferences]") {
    auto row = nk::ActionRow::create("Keyboard Shortcuts", "View and change shortcuts");
    CHECK(row->is_activatable());
    REQUIRE(row->accessible() != nullptr);
    CHECK(row->accessible()->role() == nk::AccessibleRole::Button);
    CHECK(row->accessible()->name() == "Keyboard Shortcuts");
    REQUIRE(row->suffix() != nullptr);
    CHECK_FALSE(row->suffix()->is_focusable());

    int activations = 0;
    [[maybe_unused]] auto connection =
        row->on_activated().connect([&activations] { ++activations; });
    row->allocate({0.0F, 0.0F, 420.0F, 66.0F});
    CHECK(row->suffix()->allocation().x > row->allocation().x + 200.0F);
    CHECK(row->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(row->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 24.0F, .y = 20.0F, .button = 1}));
    CHECK(row->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 24.0F, .y = 20.0F, .button = 1}));
    CHECK(activations == 2);

    nk::Widget& painted = *row;
    nk::SnapshotContext snapshot;
    painted.snapshot(snapshot);
    const auto root = snapshot.take_root();
    REQUIRE(root != nullptr);
    const auto* title = find_text_node(*root, "Keyboard Shortcuts");
    REQUIRE(title != nullptr);
    CHECK(title->bounds().right() <= row->suffix()->allocation().x);
    CHECK(contains_node_kind(*root, nk::RenderNodeKind::Line));

    auto group = nk::PreferencesGroup::create("Input");
    group->add(row);
    CHECK(group->rows().size() == 1);
}

TEST_CASE("LinkButton reports its target and stays as wide as its label",
          "[widgets][link_button]") {
    auto link = nk::LinkButton::create("Docs", "https://example.invalid/docs");
    REQUIRE(link->accessible() != nullptr);
    CHECK(link->accessible()->role() == nk::AccessibleRole::Link);
    CHECK(link->accessible()->name() == "Docs");
    CHECK(nk::atspi_role_name("link") == "link");
    const auto size = link->measure({});
    CHECK(size.natural_width > 0.0F);
    CHECK(size.natural_width < 80.0F);
    link->allocate({0.0F, 0.0F, size.natural_width, std::max(size.natural_height, 1.0F)});

    std::string activated;
    [[maybe_unused]] auto connection = link->on_activated().connect(
        [&activated](std::string_view value) { activated = std::string(value); });
    CHECK(link->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(activated == "https://example.invalid/docs");

    link->set_target("");
    CHECK(link->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Space}));
    CHECK(activated == "Docs");

    activated.clear();
    link->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 1.0F, .y = 1.0F, .button = 1});
    link->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 1.0F, .y = 1.0F, .button = 1});
    CHECK(activated == "Docs");
    CHECK(link->cursor_shape() == nk::CursorShape::PointingHand);
}

TEST_CASE("LevelBar fills discrete blocks and does not animate", "[widgets][level_bar]") {
    auto bar = nk::LevelBar::create();
    CHECK(bar->maximum() == 4);
    CHECK(bar->value() == 0);
    REQUIRE(bar->accessible() != nullptr);
    CHECK(bar->accessible()->role() == nk::AccessibleRole::Meter);
    CHECK(nk::atspi_role_name("meter") == "level bar");
    CHECK(bar->accessible()->value() == "0 of 4");

    bar->set_value(9);
    CHECK(bar->value() == 4);
    bar->set_value(-3);
    CHECK(bar->value() == 0);
    bar->set_value(2);
    CHECK(bar->accessible()->value() == "2 of 4");

    bar->set_maximum(0);
    CHECK(bar->maximum() == 1);
    CHECK(bar->value() == 1);
    CHECK(bar->accessible()->value() == "1 of 1");
    bar->set_maximum(4);
    bar->set_value(2);

    bar->allocate({0.0F, 0.0F, 96.0F, 16.0F});
    nk::Widget& widget = *bar;
    nk::SnapshotContext first;
    widget.snapshot(first);
    const auto first_root = first.take_root();
    REQUIRE(first_root != nullptr);
    std::vector<nk::Color> first_colors;
    collect_rounded_colors(*first_root, first_colors);
    REQUIRE(first_colors.size() == 4);
    CHECK(first_colors[0] == first_colors[1]);
    CHECK(first_colors[2] == first_colors[3]);
    CHECK(first_colors[0] != first_colors[2]);

    nk::SnapshotContext second;
    widget.snapshot(second);
    const auto second_root = second.take_root();
    REQUIRE(second_root != nullptr);
    std::vector<nk::Color> second_colors;
    collect_rounded_colors(*second_root, second_colors);
    CHECK(second_colors == first_colors);
}

TEST_CASE("ButtonContent shares icon, label, and chevron measurement",
          "[widgets][button_content]") {
    auto empty = nk::ButtonContent::create();
    empty->set_shows_indicator(true);
    CHECK(empty->measure({}).natural_width == Catch::Approx(0.0F));
    CHECK(painted_text(*empty).empty());

    auto label_only = nk::ButtonContent::create("Save");
    auto with_icon = nk::ButtonContent::create("Save", nk::SymbolicIcon::Add);
    with_icon->set_shows_indicator(true);
    CHECK(with_icon->measure({}).natural_width > label_only->measure({}).natural_width);

    nk::Widget& content_widget = *with_icon;
    with_icon->allocate({0.0F, 0.0F, 180.0F, 36.0F});
    nk::SnapshotContext short_snapshot;
    content_widget.snapshot(short_snapshot);
    const auto short_root = short_snapshot.take_root();
    REQUIRE(short_root != nullptr);
    const auto* short_text = find_text_node(*short_root, "Save");
    REQUIRE(short_text != nullptr);

    with_icon->allocate({0.0F, 0.0F, 180.0F, 60.0F});
    nk::SnapshotContext tall_snapshot;
    content_widget.snapshot(tall_snapshot);
    const auto tall_root = tall_snapshot.take_root();
    REQUIRE(tall_root != nullptr);
    const auto* tall_text = find_text_node(*tall_root, "Save");
    REQUIRE(tall_text != nullptr);
    CHECK(tall_text->bounds().y > short_text->bounds().y);

    auto menu = nk::MenuButton::create("File");
    menu->allocate({0.0F, 0.0F, 140.0F, 36.0F});
    CHECK(painted_text(*menu).find("File") != std::string::npos);

    auto split = nk::SplitButton::create("Save");
    split->allocate({0.0F, 0.0F, 160.0F, 36.0F});
    CHECK(painted_text(*split).find("Save") != std::string::npos);

    auto bar = SnapshotHeaderbar::create("Title");
    auto slot = nk::ButtonContent::create("New", nk::SymbolicIcon::Add);
    bar->add_leading(slot);
    bar->allocate({0.0F, 0.0F, 520.0F, 46.0F});
    CHECK(slot->allocation().width > 0.0F);
    CHECK(slot->allocation().x < 160.0F);
    CHECK(painted_text(*bar).find("New") != std::string::npos);
}

TEST_CASE("ShortcutLabel formats modifiers in a fixed order and menus draw it",
          "[widgets][shortcut_label]") {
    const auto modifiers = nk::NativeMenuModifier::Shift | nk::NativeMenuModifier::Ctrl |
                           nk::NativeMenuModifier::Super | nk::NativeMenuModifier::Alt;
    const nk::NativeMenuShortcut shortcut{nk::KeyCode::S, modifiers};
    CHECK(nk::ShortcutLabel::format(shortcut) == "Ctrl+Alt+Shift+Super+S");
    CHECK(nk::ShortcutLabel::format({}).empty());
    CHECK(nk::ShortcutLabel::format({nk::KeyCode::PrintScreen, nk::NativeMenuModifier::Ctrl})
              .empty());

    auto label = nk::ShortcutLabel::create({});
    const auto empty = label->measure({});
    CHECK(empty.natural_width == Catch::Approx(0.0F));
    CHECK(painted_text(*label).empty());
    label->set_shortcut({nk::KeyCode::S, nk::NativeMenuModifier::Ctrl});
    label->allocate({0.0F, 0.0F, 80.0F, 16.0F});
    CHECK(label->measure({}).natural_width > 0.0F);
    CHECK(painted_text(*label).find("Ctrl+S") != std::string::npos);

    auto bar = nk::MenuBar::create();
    bar->allocate({0.0F, 0.0F, 320.0F, 32.0F});
    bar->add_menu({"File",
                   {nk::NativeMenuItem::action(
                       "Save", "file.save", nk::NativeMenuShortcut{nk::KeyCode::S, modifiers})}});
    CHECK(bar->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 24.0F, .y = 16.0F, .button = 1}));
    CHECK(bar->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 24.0F, .y = 16.0F, .button = 1}));
    CHECK(painted_text(*bar).find("Ctrl+Alt+Shift+Super+S") != std::string::npos);
}

TEST_CASE("SplitButton runs the primary action and opens its menu", "[widgets][split_button]") {
    auto button = nk::SplitButton::create("Save");
    button->allocate({0.0F, 0.0F, 160.0F, 36.0F});
    button->set_items({nk::NativeMenuItem::action("Save As", "file.save-as")});

    int clicks = 0;
    std::string reported;
    [[maybe_unused]] auto clicked = button->on_clicked().connect([&clicks] { ++clicks; });
    [[maybe_unused]] auto action = button->on_action().connect(
        [&reported](std::string_view name) { reported = std::string(name); });

    CHECK(
        button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(clicks == 1);
    CHECK_FALSE(button->is_open());

    CHECK(button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(button->is_open());
    CHECK(button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(
        button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK(reported == "file.save-as");
    CHECK(clicks == 1);
    CHECK_FALSE(button->is_open());

    button->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 20.0F, .y = 18.0F, .button = 1});
    button->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 20.0F, .y = 18.0F, .button = 1});
    CHECK(clicks == 2);

    button->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 148.0F, .y = 18.0F, .button = 1});
    button->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 148.0F, .y = 18.0F, .button = 1});
    CHECK(button->is_open());
    CHECK(clicks == 2);
    button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape});
    CHECK_FALSE(button->is_open());

    auto save = std::make_shared<nk::Action>("file.save");
    int saves = 0;
    [[maybe_unused]] auto saved = save->on_activated().connect([&saves] { ++saves; });
    button->set_action(save);
    CHECK(button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Space}));
    CHECK(saves == 1);
    CHECK(clicks == 2);

    save->set_enabled(false);
    CHECK_FALSE(button->is_sensitive());
    CHECK_FALSE(
        button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK_FALSE(button->is_open());
}

TEST_CASE("MenuButton opens its menu and runs the selected action", "[widgets][menu_button]") {
    auto empty = nk::MenuButton::create("Empty");
    empty->allocate({0.0F, 0.0F, 120.0F, 36.0F});
    CHECK_FALSE(
        empty->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK_FALSE(empty->is_open());

    auto button = nk::MenuButton::create("File");
    button->allocate({10.0F, 10.0F, 140.0F, 36.0F});
    CHECK(button->label() == "File");
    button->set_label("Document");
    CHECK(button->label() == "Document");
    button->set_items({nk::NativeMenuItem::action("Quit", "app.quit")});

    std::string reported;
    int index = -1;
    int dismissals = 0;
    [[maybe_unused]] auto action_connection = button->on_action().connect(
        [&reported](std::string_view name) { reported = std::string(name); });
    [[maybe_unused]] auto index_connection =
        button->on_item_activated().connect([&index](int value) { index = value; });
    [[maybe_unused]] auto dismissed_connection =
        button->on_dismissed().connect([&dismissals] { ++dismissals; });

    CHECK(button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(button->is_open());
    CHECK(button->hit_test({20.0F, 60.0F}));
    CHECK(button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Down}));
    CHECK(
        button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    CHECK_FALSE(button->is_open());
    CHECK(reported == "app.quit");
    CHECK(index == 0);
    CHECK(dismissals == 0);

    button->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Press, .x = 40.0F, .y = 24.0F, .button = 1});
    button->handle_mouse_event(
        {.type = nk::MouseEvent::Type::Release, .x = 40.0F, .y = 24.0F, .button = 1});
    CHECK(button->is_open());
    button->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape});
    CHECK_FALSE(button->is_open());
    CHECK(dismissals == 1);
}

TEST_CASE("Text scaling agrees between measurement and snapshots and does not compound",
          "[widgets][text-scale]") {
    const auto previous_theme = nk::Theme::active();

    struct RestoreTheme {
        std::shared_ptr<nk::Theme> theme;

        ~RestoreTheme() { nk::Theme::set_active(theme); }
    } restore{previous_theme};

    nk::SystemPreferences preferences;
    nk::ThemeSelection selection;
    preferences.text_scale_factor = 1.0F;
    nk::Theme::set_active(
        nk::make_theme(nk::resolve_theme_selection(selection, preferences), preferences));
    auto label = nk::Label::create("A long instruction that must grow and wrap");
    label->set_wrapping(true);
    const float normal_height = label->height_for_width(120);
    auto preferences_row = nk::SwitchRow::create("Audio output", "Use the selected device");
    const auto normal_row = preferences_row->measure(nk::Constraints::unbounded());

    auto button = SnapshotButton::create("Save");
    const auto normal = button->measure(nk::Constraints::unbounded());
    preferences.text_scale_factor = 2.0F;
    nk::Theme::set_active(
        nk::make_theme(nk::resolve_theme_selection(selection, preferences), preferences));
    CHECK(label->height_for_width(120) > normal_height);
    CHECK(preferences_row->measure(nk::Constraints::unbounded()).natural_height >
          normal_row.natural_height);

    const auto large = button->measure(nk::Constraints::unbounded());
    CHECK(large.natural_width > normal.natural_width);
    button->allocate({0, 0, large.natural_width, large.natural_height});
    nk::SnapshotContext snapshot;
    button->snapshot_for_test(snapshot);
    auto root = snapshot.take_root();
    const auto* text = find_text_node(*root, "Save");
    REQUIRE(text != nullptr);
    CHECK(text->font().size == Catch::Approx(27.0F));
    auto field = nk::TextField::create();
    CHECK(field->measure(nk::Constraints::unbounded()).natural_height == Catch::Approx(72.0F));
}

TEST_CASE("SpinButton edits exact numeric values through platform text input",
          "[widgets][spin_button]") {
    auto spin = nk::SpinButton::create();
    spin->set_range(1, 1000000);
    spin->set_value(10);
    spin->grab_focus();
    auto type = [&](std::string text) {
        return spin->handle_text_input_event(
            {.type = nk::TextInputEvent::Type::Commit, .text = std::move(text)});
    };
    REQUIRE(type("2"));
    REQUIRE(type("5"));
    CHECK(spin->value() == 25);
    REQUIRE(spin->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Up}));
    CHECK(spin->value() == 26);
    spin->set_precision(2);
    spin->select_all();
    REQUIRE(type("123.45"));
    CHECK(spin->value() == Catch::Approx(123.45));
    spin->on_focus_changed(false);
    CHECK(spin->text() == "123.45");
    spin->grab_focus();
    REQUIRE(type("100000"));
    REQUIRE(type("1"));
    REQUIRE(spin->value() == Catch::Approx(123.45));
    spin->on_focus_changed(false);
    CHECK(spin->text() == "123.45");
    spin->grab_focus();
    REQUIRE(type("7.5"));
    REQUIRE(
        spin->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape}));
    CHECK(spin->value() == Catch::Approx(123.45));
}
