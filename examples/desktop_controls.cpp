#include "desktop_gallery.h"

#include <array>
#include <chrono>
#include <nk/platform/application.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/widgets/toolbar_view.h>

int main(int argc, char** argv) {
    nk::Application app(argc, argv);
    nk::Window window({.title = "Desktop controls", .width = 760, .height = 540});
    DesktopGallery gallery;
    auto& tabs = gallery.tabs;
    auto frame = nk::ToolbarView::create();
    frame->set_content(tabs);
    window.set_child(frame);
    window.present();
    if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") {
        (void)app.event_loop().set_interval(
            std::chrono::milliseconds(180), [&, stage = 0]() mutable {
                constexpr std::array paths{"library.ppm",
                                           "choices.ppm",
                                           "preferences.ppm",
                                           "colors.ppm",
                                           "dates.ppm",
                                           "workspace.ppm",
                                           "suggestions.ppm",
                                           "editing.ppm",
                                           "detached.ppm",
                                           "restored.ppm",
                                           "dark.ppm",
                                           "narrow.ppm",
                                           "narrow-library.ppm",
                                           "narrow-preferences.ppm"};
                if (!window.inspector().save_debug_screenshot_ppm_file(paths.at(stage))) {
                    app.quit(1);
                    return;
                }
                auto press = [&](nk::KeyCode k) {
                    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = k});
                };
                switch (stage++) {
                case 0:
                    gallery.people->grab_focus();
                    press(nk::KeyCode::Return);
                    window.dispatch_text_input_event(
                        {.type = nk::TextInputEvent::Type::Commit, .text = "al"});
                    break;
                case 1:
                    press(nk::KeyCode::Escape);
                    tabs->set_selected_index(1);
                    gallery.name->validate();
                    break;
                case 2:
                    gallery.color->grab_focus();
                    press(nk::KeyCode::Return);
                    break;
                case 3:
                    press(nk::KeyCode::Escape);
                    gallery.reminder->children()[0]->grab_focus();
                    press(nk::KeyCode::Return);
                    break;
                case 4:
                    press(nk::KeyCode::Escape);
                    tabs->set_selected_index(2);
                    break;
                case 5:
                    gallery.search->grab_focus();
                    gallery.search->set_text("De");
                    press(nk::KeyCode::Down);
                    break;
                case 6:
                    press(nk::KeyCode::Return);
                    if (gallery.documents->is_editing()) {
                        app.quit(1);
                        return;
                    }
                    press(nk::KeyCode::F2);
                    if (!gallery.documents->is_editing()) {
                        app.quit(1);
                    }
                    break;
                case 7:
                    press(nk::KeyCode::Escape);
                    gallery.dock->set_placement(nk::DockPlacement::Floating);
                    break;
                case 8: {
                    auto* tool = gallery.dock->floating_window();
                    if (!tool || !tool->is_visible() ||
                        !tool->inspector().save_debug_screenshot_ppm_file("tool.ppm")) {
                        app.quit(1);
                        return;
                    }
                    tool->request_close();
                    if (gallery.dock->placement() != nk::DockPlacement::Right) {
                        app.quit(1);
                    }
                    break;
                }
                case 9: {
                    auto theme = app.theme_selection();
                    theme.color_scheme_override = nk::ColorScheme::Dark;
                    app.set_theme_selection(theme);
                    break;
                }
                case 10:
                    window.resize(420, 600);
                    break;
                case 11:
                    tabs->set_selected_index(0);
                    break;
                case 12:
                    tabs->set_selected_index(1);
                    break;
                default:
                    app.quit();
                }
            });
    }
    return app.run();
}
