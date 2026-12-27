#include <array>
#include <chrono>
#include <filesystem>
#include <nk/model/selection_model.h>
#include <nk/model/settings.h>
#include <nk/model/undo_stack.h>
#include <nk/platform/application.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/widgets/breadcrumb_bar.h>
#include <nk/widgets/button.h>
#include <nk/widgets/chart_view.h>
#include <nk/widgets/code_editor.h>
#include <nk/widgets/dock_manager.h>
#include <nk/widgets/file_browser.h>
#include <nk/widgets/label.h>
#include <nk/widgets/notification_center.h>
#include <nk/widgets/rich_text_editor.h>
#include <nk/widgets/segmented_control.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/text_field.h>
#include <nk/widgets/toolbar_view.h>
#include <nk/widgets/tree_table.h>
#include <nk/widgets/wizard.h>

namespace {
using namespace nk;

auto page() {
    auto box = Box::create(Orientation::Vertical, 12);
    box->set_padding(Insets::uniform(18));
    return box;
}

void expand(Widget& widget) {
    widget.set_horizontal_size_policy(SizePolicy::Expanding);
    widget.set_vertical_size_policy(SizePolicy::Expanding);
    widget.set_vertical_stretch(1);
}
} // namespace

int main(int argc, char** argv) {
    using namespace nk;
    Application app(argc, argv);
    Window window({.title = "Project studio", .width = 940, .height = 640});
    const bool smoke = argc == 2 && std::string_view(argv[1]) == "--smoke-test";
    auto tabs = TabBar::create();
    for (auto title : {"Editors", "Activity", "Workspace", "Files", "New project"}) {
        tabs->append_tab(title);
    }
    std::vector<ScopedConnection> connections;
    auto button = [&](Box& row, std::string title, auto handler) {
        auto control = Button::create(std::move(title));
        connections.emplace_back(control->on_clicked().connect(handler));
        row.append(control);
        return control;
    };

    auto editors = page();
    editors->append(Label::create(
        "Source   /   Click a line number or press F9 on an opening brace to fold the block."));
    auto code = CodeEditor::create();
    code->set_text("// Calculate the remaining work\nint remaining(int total, int done) {\n    if "
                   "(total < done) {\n        return 0;\n    }\n    return total - done;\n}");
    expand(*code);
    editors->append(code);
    auto formatting = Box::create(Orientation::Horizontal, 8);
    formatting->append(Label::create("Notes"));
    auto notes = RichTextEditor::create();
    notes->ensure_accessible().set_name("Release notes");
    notes->set_text(
        "Release notes\nReview the activity chart and create a project in New project.");
    notes->toggle_format(0, 13, TextEmphasis::Bold);
    notes->toggle_format(25, 39, TextEmphasis::Italic);
    notes->toggle_format(44, 60, TextEmphasis::Underline);
    auto format = [&](const char* title, TextEmphasis style) {
        button(*formatting, title, [&, style] {
            notes->toggle_selection(style);
            notes->grab_focus();
        });
    };
    format("Bold", TextEmphasis::Bold);
    format("Italic", TextEmphasis::Italic);
    format("Underline", TextEmphasis::Underline);
    formatting->append(Label::create("Select text in Notes to format it."));
    editors->append(formatting);
    expand(*notes);
    editors->append(notes);
    tabs->set_tab_page(0, editors);

    auto activity = page();
    auto controls = Box::create(Orientation::Horizontal, 8);
    auto mode = SegmentedControl::create();
    mode->set_segments({"Line", "Bar", "Area", "Pie"});
    mode->set_selected_index(0);
    controls->append(mode);
    auto chart = ChartView::create();
    expand(*chart);
    std::vector<ChartPoint> data{
        {"Mon", 8}, {"Tue", 16}, {"Wed", 12}, {"Thu", 22}, {"Fri", 18}, {"Sat", 7}, {"Sun", 5}};
    chart->set_points(data);
    connections.emplace_back(mode->on_selection_changed().connect(
        [&](int i) { chart->set_type(static_cast<ChartType>(i)); }));
    UndoStack history;
    button(*controls, "Add task", [&] {
        const auto day = chart->selected_index().value_or(0);
        auto adjust = [&, day](int delta) {
            data[day].value += delta;
            chart->set_points(data);
            chart->select(day);
        };
        history.push({"Add task", [adjust] { adjust(1); }, [adjust] { adjust(-1); }});
    });
    auto undo = button(*controls, "Undo", [&] { history.undo(); });
    auto redo = button(*controls, "Redo", [&] { history.redo(); });
    auto refresh = [&] {
        undo->set_sensitive(history.can_undo());
        redo->set_sensitive(history.can_redo());
    };
    connections.emplace_back(history.on_changed().connect(refresh));
    refresh();
    activity->append(controls);
    activity->append(
        Label::create("Completed tasks   /   Click a day or use the arrow keys to select it."));
    activity->append(chart);
    tabs->set_tab_page(1, activity);

    auto workspace = page();
    auto model = std::make_shared<TreeModel>();
    auto core = model->add_root("Application");
    auto ui = model->append_child(core, "Views");
    (void)model->append_child(ui, "Dashboard.cpp");
    (void)model->append_child(ui, "Editor.cpp");
    (void)model->append_child(core, "Main.cpp");
    auto docs = model->add_root("Documentation");
    (void)model->append_child(docs, "Readme.md");
    (void)model->append_child(docs, "Changes.md");
    auto files = TreeTable::create(
        model, {{"Project", {}, 300}, {"Kind", [](const TreeModel& tree, TreeNodeId id) {
                                           return tree.parent(id) == InvalidTreeNodeId ? "Project"
                                                  : tree.has_children(id)              ? "Folder"
                                                                                       : "File";
                                       }}});
    auto manager = DockManager::create(files);
    auto notices = NotificationCenter::create();
    notices->post("Studio ready", "Choose a file in the tree.");
    connections.emplace_back(files->on_node_activated().connect(
        [&](TreeNodeId id) { notices->post("Selected", std::string(model->display_text(id))); }));
    manager->add_panel("history", "Inbox", notices, DockPlacement::Right);
    manager->panel("history")->set_tool_fraction(.38F);
    manager->add_panel("help",
                       "Keyboard",
                       Label::create("Enter toggles folders or posts the selected file to Inbox."),
                       DockPlacement::Bottom);
    manager->panel("help")->set_tool_fraction(.22F);
    Settings layout({});
    manager->save_layout(layout, "panels");
    auto tools = Box::create(Orientation::Horizontal, 8);
    button(*tools, "Save layout", [&] {
        manager->save_layout(layout, "panels");
        notices->post("Layout saved", "Restore it during this session.");
    });
    button(*tools, "Restore layout", [&] { manager->restore_layout(layout, "panels"); });
    workspace->append(tools);
    expand(*manager);
    workspace->append(manager);
    tabs->set_tab_page(2, workspace);

    auto browser = FileBrowser::create();
    auto directory =
        smoke ? std::filesystem::absolute(argv[0]).parent_path() : std::filesystem::current_path();
    if (!browser->open_directory(directory)) {
        return 1;
    }
    auto file_page = page();
    auto selected = Label::create("Open a folder or choose a file.");
    connections.emplace_back(
        browser->on_file_activated().connect([&](const std::filesystem::path& path) {
            const auto name = path.filename().u8string();
            selected->set_text(std::string(name.begin(), name.end()));
        }));
    expand(*browser);
    file_page->append(browser);
    file_page->append(selected);
    tabs->set_tab_page(3, file_page);

    auto form = page();
    auto wizard = Wizard::create();
    wizard->set_finish_label("Create project");
    auto name = TextField::create();
    name->set_placeholder("For example, Atlas");
    name->ensure_accessible().set_name("Project name");
    name->set_horizontal_size_policy(SizePolicy::Expanding);
    auto fields = Box::create(Orientation::Vertical, 6);
    fields->append(Label::create("Project name"));
    fields->append(name);
    auto review = Label::create();
    review->set_wrapping(true);
    std::string project_name;
    constexpr std::string_view spaces = " \t\r\n\f\v";
    connections.emplace_back(name->on_text_changed().connect([&](std::string_view text) {
        if (!wizard->error().empty() && text.find_first_not_of(spaces) != std::string_view::npos) {
            wizard->clear_error();
            name->remove_style_class("invalid");
            name->ensure_accessible().set_description({});
        }
    }));
    wizard->add_step("Name your project", fields, [&] {
        const auto text = name->text();
        const auto first = text.find_first_not_of(spaces);
        if (first == std::string_view::npos) {
            name->add_style_class("invalid");
            name->ensure_accessible().set_description("Enter a project name.");
            name->grab_focus();
            return "Enter a project name.";
        }
        project_name = text.substr(first, text.find_last_not_of(spaces) - first + 1);
        review->set_text("Add " + project_name + " to this workspace?");
        return "";
    });
    wizard->add_step("Review project", review);
    connections.emplace_back(wizard->on_finished().connect([&] {
        const auto id = model->add_root(project_name);
        notices->post("Project added", project_name);
        for (std::size_t i = 0; i < tabs->tab_count(); ++i) {
            if (tabs->tab_page(i) == workspace.get()) {
                tabs->set_selected_index(static_cast<int>(i));
                break;
            }
        }
        if (auto row = model->visible_row_for_node(id)) {
            files->selection_model()->set_current_row(*row);
            files->selection_model()->select(*row);
            files->reveal_row(*row);
            files->grab_focus();
        }
    }));
    form->append(wizard);
    button(*form, "Start over", [&] {
        name->set_text("");
        name->remove_style_class("invalid");
        name->ensure_accessible().set_description({});
        wizard->restart();
        name->grab_focus();
    });
    tabs->set_tab_page(4, form);

    auto frame = ToolbarView::create();
    frame->set_content(tabs);
    window.set_child(frame);
    window.present();
    if (smoke) {
        (void)app.event_loop().set_interval(
            std::chrono::milliseconds(240), [&, stage = 0]() mutable {
                constexpr std::array paths{"editors.ppm",
                                           "folded.ppm",
                                           "charts.ppm",
                                           "bar.ppm",
                                           "area.ppm",
                                           "pie.ppm",
                                           "workspace.ppm",
                                           "files.ppm",
                                           "wizard.ppm",
                                           "review.ppm",
                                           "finished.ppm",
                                           "dark.ppm"};
                if (!window.inspector().save_debug_screenshot_ppm_file(paths.at(stage))) {
                    app.quit(1);
                    return;
                }
                switch (stage++) {
                case 0:
                    if (!code->toggle_fold(1)) {
                        app.quit(1);
                    }
                    break;
                case 1:
                    tabs->set_selected_index(1);
                    break;
                case 2:
                case 3:
                case 4:
                    mode->set_selected_index(stage - 2);
                    break;
                case 5:
                    tabs->set_selected_index(2);
                    break;
                case 6:
                    tabs->set_selected_index(3);
                    break;
                case 7:
                    tabs->set_selected_index(4);
                    wizard->next();
                    break;
                case 8:
                    name->set_text("   ");
                    if (wizard->next() || wizard->error().empty()) {
                        app.quit(1);
                        return;
                    }
                    name->set_text("  Project Atlas  ");
                    if (!wizard->error().empty() || !wizard->next()) {
                        app.quit(1);
                    }
                    break;
                case 9:
                    tabs->move_tab(2, 1);
                    if (!wizard->next() ||
                        tabs->tab_page(tabs->selected_index()) != workspace.get() ||
                        files->current_node() == InvalidTreeNodeId ||
                        model->display_text(files->current_node()) != "Project Atlas") {
                        app.quit(1);
                    }
                    break;
                case 10: {
                    auto theme = app.theme_selection();
                    theme.color_scheme_override = ColorScheme::Dark;
                    app.set_theme_selection(theme);
                    tabs->set_selected_index(0);
                    break;
                }
                default:
                    app.quit();
                }
            });
    }
    return app.run();
}
