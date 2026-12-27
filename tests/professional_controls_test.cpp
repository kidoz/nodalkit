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
#include <nk/widgets/chart_view.h>
#include <nk/widgets/code_editor.h>
#include <nk/widgets/dock_manager.h>
#include <nk/widgets/file_browser.h>
#include <nk/widgets/label.h>
#include <nk/widgets/notification_center.h>
#include <nk/widgets/rich_text_editor.h>
#include <nk/widgets/tree_table.h>
#include <nk/widgets/wizard.h>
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

TEST_CASE("Notifications persist order, read state and arbitrary text") {
    Sandbox s;
    Settings store(s.dir / "history.ini");
    auto notices = NotificationCenter::create(2);
    notices->post("old", "drop");
    notices->post("item", "first\nline,2%");
    notices->post("today", "last");
    auto status = notices->children().front()->accessible();
    REQUIRE(status);
    CHECK(status->role() == AccessibleRole::Status);
    CHECK(status->name() == "2 unread");
    REQUIRE(notices->history().size() == 2);
    CHECK(notices->mark_read(0));
    CHECK(status->name() == "1 unread");
    CHECK_FALSE(notices->mark_read(0));
    notices->save_history(store, "events");
    REQUIRE(store.save());
    Settings loaded(store.path());
    REQUIRE(loaded.load());
    notices->clear();
    REQUIRE(notices->restore_history(loaded, "events"));
    REQUIRE(notices->history().size() == 2);
    CHECK(notices->history()[1].message == "first\nline,2%");
    CHECK(notices->unread_count() == 1);
    loaded.set_string_list("events", {"1", "invalid"});
    CHECK_FALSE(notices->restore_history(loaded, "events"));
    REQUIRE(notices->dismiss(0));
    notices->mark_all_read();
    CHECK(notices->unread_count() == 0);
}

TEST_CASE("Wizard gates forward navigation and emits one completion per run") {
    auto wizard = Wizard::create();
    CHECK_FALSE(wizard->next());
    bool valid = false;
    std::vector<int> seen;
    (void)wizard->on_step_changed().connect([&](int i) {
        seen.push_back(i);
        CHECK(wizard->error().empty());
        auto title = wizard->children().front()->accessible();
        REQUIRE(title);
        CHECK(title->role() == AccessibleRole::Status);
        CHECK(title->name().ends_with(i == 0 ? "Name" : "Review"));
    });
    wizard->add_step("Name", Label::create("Details"), [&] { return valid ? "" : "Required"; });
    wizard->add_step("Review", Label::create("Ready"));
    int done = 0;
    (void)wizard->on_finished().connect([&] { ++done; });
    CHECK_FALSE(wizard->next());
    CHECK(wizard->error() == "Required");
    wizard->set_finish_label("Create project");
    CHECK(wizard->error() == "Required");
    CHECK(wizard->children()[2]->accessible()->name() == "Required");
    CHECK_FALSE(wizard->back());
    wizard->clear_error();
    CHECK(wizard->error().empty());
    valid = true;
    REQUIRE(wizard->next());
    CHECK(wizard->children().back()->children().back()->accessible()->name() == "Create project");
    CHECK(wizard->current_step() == 1);
    CHECK(wizard->error().empty());
    CHECK(wizard->back());
    CHECK(wizard->next());
    CHECK(wizard->next());
    CHECK_FALSE(wizard->next());
    CHECK(wizard->finished());
    CHECK(done == 1);
    wizard->restart();
    CHECK(wizard->current_step() == 0);
    CHECK_FALSE(wizard->finished());
    CHECK(seen == std::vector<int>{0, 1, 0, 1, 0});
}

TEST_CASE("Restoring multiple tools preserves floating edges and rejects partial layouts") {
    Sandbox s;
    Settings settings(s.dir / "layout");
    auto manager = DockManager::create(Label::create("Main"));
    REQUIRE(manager->add_panel("left", "Files", Label::create("File"), DockPlacement::Left));
    REQUIRE(manager->add_panel("bottom", "Log", Label::create("Run"), DockPlacement::Bottom));
    CHECK_FALSE(manager->add_panel("left", "Duplicate", Label::create()));
    auto* a = manager->panel("left");
    auto* b = manager->panel("bottom");
    REQUIRE(a);
    REQUIRE(b);
    a->set_tool_fraction(.25F);
    b->set_placement(DockPlacement::Floating);
    manager->save_layout(settings, "layout");
    REQUIRE(settings.save());
    b->set_placement(DockPlacement::Top);
    a->set_placement(DockPlacement::Right);
    REQUIRE(settings.load());
    REQUIRE(manager->restore_layout(settings, "layout"));
    manager->allocate({0, 0, 700, 400});
    CHECK(a->placement() == DockPlacement::Left);
    CHECK(a->tool_fraction() == .25F);
    REQUIRE(b->floating_window());
    b->floating_window()->request_close();
    CHECK(b->placement() == DockPlacement::Bottom);
    settings.set_string_list("layout", {"1", "bottom", "0", "0", "0.5", "left", "1", "0", "nan"});
    CHECK_FALSE(manager->restore_layout(settings, "layout"));
    CHECK(b->placement() == DockPlacement::Bottom);
}

TEST_CASE("TreeTable sorts sibling groups and follows IDs through collapse") {
    auto model = std::make_shared<TreeModel>();
    auto b = model->add_root("B");
    auto sub = model->append_child(b, "Z");
    auto nested = model->append_child(sub, "X");
    auto a = model->add_root("A");
    auto leaf = model->append_child(a, "D");
    auto view = TreeTable::create(
        model, {{"Name"}, {"Rank", [](const auto&, auto id) { return std::to_string(id); }}});
    view->allocate({0, 0, 380, 220});
    view->sort_by_column(0, DataTableSortDirection::Ascending);
    CHECK(view->node_at(0) == a);
    CHECK(view->node_at(1) == leaf);
    CHECK(view->node_at(2) == b);
    view->sort_by_column(0, DataTableSortDirection::Descending);
    CHECK(view->node_at(0) == b);
    CHECK(view->node_at(1) == sub);
    CHECK(view->node_at(2) == nested);
    REQUIRE(view->handle_key_event(key(KeyCode::Home)));
    REQUIRE(view->handle_key_event(key(KeyCode::Right)));
    CHECK(view->current_node() == sub);
    REQUIRE(view->handle_key_event(key(KeyCode::Right)));
    CHECK(view->current_node() == nested);
    model->set_expanded(b, false);
    CHECK(view->current_node() == b);
    CHECK(view->node_at(1) == a);
    REQUIRE(view->handle_key_event(key(KeyCode::Return)));
    CHECK(model->is_expanded(b));
    view->sort_by_column(1, DataTableSortDirection::Ascending);
    CHECK(view->node_at(0) == b);
    model->clear();
    CHECK(view->current_node() == InvalidTreeNodeId);
    CHECK(view->node_at(0) == InvalidTreeNodeId);
}

TEST_CASE("Rich formatting respects graphemes and undo across text replacements") {
    auto editor = RichTextEditor::create();
    editor->allocate({0, 0, 360, 120});
    editor->set_text("e\xcc\x81lan");
    CHECK_FALSE(editor->toggle_format(0, 1, TextEmphasis::Bold));
    REQUIRE(editor->toggle_format(0, 3, TextEmphasis::Bold));
    REQUIRE(editor->toggle_format(3, 6, TextEmphasis::Italic));
    auto root = paint(*editor);
    auto* start = find(*root, "e\xcc\x81");
    auto* tail = find(*root, "lan");
    REQUIRE(start);
    REQUIRE(tail);
    CHECK(start->font().weight == FontWeight::Bold);
    CHECK(tail->font().style == FontStyle::Italic);
    editor->select_all();
    REQUIRE(editor->handle_key_event(key(KeyCode::U, Modifiers::Ctrl)));
    CHECK(editor->has_format(3, TextEmphasis::Underline));
    REQUIRE(editor->handle_text_input_event({.type = TextInputEvent::Type::Commit, .text = "New"}));
    CHECK(editor->text() == "New");
    REQUIRE(editor->handle_key_event(key(KeyCode::Z, Modifiers::Ctrl)));
    CHECK(editor->text() == "e\xcc\x81lan");
    CHECK(editor->has_format(4, TextEmphasis::Italic));
    REQUIRE(editor->handle_key_event(key(KeyCode::Z, Modifiers::Ctrl)));
    CHECK_FALSE(editor->has_format(4, TextEmphasis::Underline));
    editor->set_editable(false);
    CHECK_FALSE(editor->toggle_selection(TextEmphasis::Bold));
}

TEST_CASE("Code folds skip hidden lines without rewriting the document") {
    auto editor = CodeEditor::create();
    editor->allocate({0, 0, 380, 180});
    std::string source = "int main() {\n  // }\n  return 42;\n}\nend";
    editor->set_text(source);
    REQUIRE(editor->visible_line_count() == 5);
    auto full = paint(*editor);
    REQUIRE(find(*full, "return"));
    REQUIRE(find(*full, "42"));
    CHECK(find(*full, "return")->text_color() != find(*full, "42")->text_color());
    REQUIRE(editor->toggle_fold(0));
    CHECK(editor->folded(0));
    CHECK(editor->accessible()->value() == source);
    CHECK(editor->text() == source);
    CHECK(editor->visible_line_count() == 2);
    auto folded = paint(*editor);
    CHECK_FALSE(find(*folded, "return"));
    CHECK(find(*folded, "5"));
    editor->handle_key_event(key(KeyCode::Home, Modifiers::Ctrl));
    editor->handle_key_event(key(KeyCode::Down));
    CHECK(editor->cursor_position() == source.find("end"));
    editor->unfold_all();
    CHECK(editor->visible_line_count() == 5);
    CHECK_FALSE(editor->toggle_fold(1));
    editor->handle_key_event(key(KeyCode::Home, Modifiers::Ctrl));
    REQUIRE(editor->handle_key_event(key(KeyCode::F9)));
    REQUIRE(editor->handle_text_input_event({.type = TextInputEvent::Type::Commit, .text = "a"}));
    CHECK_FALSE(editor->folded(0));
}

TEST_CASE("All chart modes render at fractional scale with accessible value navigation") {
    auto chart = ChartView::create();
    chart->allocate({0, 0, 320, 180});
    REQUIRE(chart->set_points({{"A", 1}, {"B", 4}, {"C", 2}}));
    for (auto mode : {ChartType::Line, ChartType::Bar, ChartType::Area, ChartType::Pie}) {
        REQUIRE(chart->set_type(mode));
        REQUIRE(chart->handle_key_event(key(KeyCode::End)));
        CHECK(chart->accessible()->value().find("C") != std::string_view::npos);
        auto root = paint(*chart);
        for (float scale : {1.25F, 1.5F, 1.75F}) {
            CAPTURE(mode, scale);
            SoftwareRenderer renderer;
            renderer.begin_frame({320, 180}, scale);
            renderer.render(*root);
            renderer.end_frame();
            auto pixels = renderer.pixel_data();
            REQUIRE(pixels);
            int color = 0;
            for (int i = 0; i < static_cast<int>(320 * scale) * static_cast<int>(180 * scale);
                 ++i) {
                if (std::abs(int(pixels[i * 4]) - pixels[i * 4 + 2]) > 30) {
                    ++color;
                }
            }
            CHECK(color > 100);
            if (mode == ChartType::Area) {
                // A horizontal scan below the curve should have one fill color.
                auto pixel = [&](int x) {
                    return pixels +
                           4 * (static_cast<int>(130 * scale) * static_cast<int>(320 * scale) + x);
                };
                // Text node widths can be unknown. Sample just inside the endpoints
                // using the horizontal positions of their centered category labels.
                const auto* start = find(*root, "A");
                const auto* end = find(*root, "C");
                REQUIRE(start);
                REQUIRE(end);
                REQUIRE(find(*root, "4"));
                REQUIRE(find(*root, "0"));
                const int left = static_cast<int>((start->bounds().x + 10) * scale);
                const int right = static_cast<int>(end->bounds().x * scale);
                REQUIRE(right - left > 140 * scale);
                auto first = pixel(left);
                CHECK_FALSE(std::equal(first, first + 4, pixel(static_cast<int>(66 * scale))));
                for (int x = left; x < right; ++x) {
                    REQUIRE(std::equal(first, first + 4, pixel(x)));
                }
            }
        }
    }
    CHECK_FALSE(chart->set_points({{"negative", -1}}));
    CHECK_FALSE(chart->set_points({{"nan", std::numeric_limits<double>::quiet_NaN()}}));
    CHECK(chart->points().size() == 3);
    CHECK(chart->set_type(ChartType::Bar));
    CHECK(chart->set_points({{"debit", -2}, {"credit", 3}}));
    CHECK_FALSE(chart->set_type(ChartType::Pie));
    CHECK(chart->handle_mouse_event(
        {.type = MouseEvent::Type::Press, .x = 230, .y = 80, .button = 1}));
    CHECK(chart->selected_index() == 1);
}
} // namespace
