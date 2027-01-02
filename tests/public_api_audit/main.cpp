// Public API compile and link audit for NodalKit.
//
// Taking the address of an out-of-line function forces a link reference.
// Virtual member pointers can encode a slot, so a successful link alone
// cannot establish vtable compatibility or exercise an implementation.
// Keep the volatile store even in optimized builds.

#include <functional>
#include <nk/accessibility/accessible.h>
#include <nk/accessibility/atspi_bridge.h>
#include <nk/accessibility/role.h>
#include <nk/actions/action.h>
#include <nk/actions/shortcut.h>
#include <nk/animation/easing.h>
#include <nk/animation/timed_animation.h>
#include <nk/controllers/event_controller.h>
#include <nk/debug/diagnostics.h>
#include <nk/foundation/logging.h>
#include <nk/foundation/property.h>
#include <nk/foundation/result.h>
#include <nk/foundation/service_locator.h>
#include <nk/foundation/signal.h>
#include <nk/foundation/types.h>
#include <nk/l10n/message_catalog.h>
#include <nk/layout/box_layout.h>
#include <nk/layout/breakpoint.h>
#include <nk/layout/constraints.h>
#include <nk/layout/grid_layout.h>
#include <nk/layout/layout_manager.h>
#include <nk/layout/stack_layout.h>
#include <nk/layout/wrap_layout.h>
#include <nk/model/abstract_list_model.h>
#include <nk/model/abstract_table_model.h>
#include <nk/model/abstract_tree_model.h>
#include <nk/model/list_model_adapters.h>
#include <nk/model/selection_model.h>
#include <nk/model/settings.h>
#include <nk/model/state_store.h>
#include <nk/model/tree_model.h>
#include <nk/model/undo_stack.h>
#include <nk/platform/application.h>
#include <nk/platform/drag_drop.h>
#include <nk/platform/events.h>
#include <nk/platform/file_dialog.h>
#include <nk/platform/key_codes.h>
#include <nk/platform/native_menu.h>
#include <nk/platform/native_toolbar.h>
#include <nk/platform/platform_backend.h>
#include <nk/platform/spell_checker.h>
#include <nk/platform/system_preferences.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/platform/windows_interop.h>
#include <nk/render/clip_stack.h>
#include <nk/render/image_node.h>
#include <nk/render/render_node.h>
#include <nk/render/renderer.h>
#include <nk/render/snapshot_context.h>
#include <nk/runtime/event_loop.h>
#include <nk/style/desktop_palette.h>
#include <nk/style/style_class.h>
#include <nk/style/theme.h>
#include <nk/style/theme_defaults.h>
#include <nk/style/theme_selection.h>
#include <nk/text/font.h>
#include <nk/text/shaped_text.h>
#include <nk/text/text_shaper.h>
#include <nk/ui_core/cursor_shape.h>
#include <nk/ui_core/state_flags.h>
#include <nk/ui_core/widget.h>
#include <nk/widgets/about_dialog.h>
#include <nk/widgets/auto_complete_box.h>
#include <nk/widgets/avatar.h>
#include <nk/widgets/badge.h>
#include <nk/widgets/banner.h>
#include <nk/widgets/box.h>
#include <nk/widgets/breadcrumb.h>
#include <nk/widgets/breadcrumb_bar.h>
#include <nk/widgets/busy_overlay.h>
#include <nk/widgets/button.h>
#include <nk/widgets/button_content.h>
#include <nk/widgets/calendar.h>
#include <nk/widgets/canvas_widget.h>
#include <nk/widgets/chart_view.h>
#include <nk/widgets/check_box.h>
#include <nk/widgets/clamp.h>
#include <nk/widgets/code_editor.h>
#include <nk/widgets/color_picker.h>
#include <nk/widgets/color_well.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/command_palette.h>
#include <nk/widgets/context_menu.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/date_picker.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/dock_manager.h>
#include <nk/widgets/dock_panel.h>
#include <nk/widgets/expander.h>
#include <nk/widgets/file_browser.h>
#include <nk/widgets/file_picker.h>
#include <nk/widgets/filter_chip.h>
#include <nk/widgets/form_field.h>
#include <nk/widgets/grid_view.h>
#include <nk/widgets/headerbar.h>
#include <nk/widgets/image_view.h>
#include <nk/widgets/info_bar.h>
#include <nk/widgets/label.h>
#include <nk/widgets/level_bar.h>
#include <nk/widgets/link_button.h>
#include <nk/widgets/list_view.h>
#include <nk/widgets/log_view.h>
#include <nk/widgets/menu_bar.h>
#include <nk/widgets/menu_button.h>
#include <nk/widgets/navigation_split_view.h>
#include <nk/widgets/navigation_stack.h>
#include <nk/widgets/notification_center.h>
#include <nk/widgets/overlay_split_view.h>
#include <nk/widgets/popover.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/progress_bar.h>
#include <nk/widgets/property_grid.h>
#include <nk/widgets/radio_button.h>
#include <nk/widgets/range_slider.h>
#include <nk/widgets/revealer.h>
#include <nk/widgets/rich_text_editor.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/search_bar.h>
#include <nk/widgets/search_field.h>
#include <nk/widgets/segmented_control.h>
#include <nk/widgets/separator.h>
#include <nk/widgets/shortcut_label.h>
#include <nk/widgets/shortcut_recorder.h>
#include <nk/widgets/slider.h>
#include <nk/widgets/spin_button.h>
#include <nk/widgets/spinner.h>
#include <nk/widgets/split_button.h>
#include <nk/widgets/split_view.h>
#include <nk/widgets/status_bar.h>
#include <nk/widgets/status_page.h>
#include <nk/widgets/switch_widget.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/text_area.h>
#include <nk/widgets/text_field.h>
#include <nk/widgets/time_picker.h>
#include <nk/widgets/toast_overlay.h>
#include <nk/widgets/toolbar.h>
#include <nk/widgets/toolbar_view.h>
#include <nk/widgets/tooltip.h>
#include <nk/widgets/tree_table.h>
#include <nk/widgets/tree_view.h>
#include <nk/widgets/view_stack.h>
#include <nk/widgets/visual_effect_view.h>
#include <nk/widgets/window_title.h>
#include <nk/widgets/wizard.h>
#include <type_traits>

namespace {

// The retained poster has no delivery acknowledgement. Only post() returns bool.
static_assert(
    std::is_same_v<nk::EventLoop::TaskPoster, std::function<void(std::function<void()>)>>);

template <class T> void require_symbol(T address) {
    [[maybe_unused]] volatile T reference = address;
}

void force_symbol_references() {
#if defined(_WIN32)
    require_symbol(&nk::window_hwnd);
    require_symbol(&nk::window_hinstance);
#endif
    require_symbol(&nk::AboutDialog::create);
    require_symbol(&nk::AboutDialog::dialog);
    require_symbol(&nk::AboutDialog::on_link_activated);
    require_symbol(&nk::AboutDialog::present);
    require_symbol(&nk::AbstractListModel::data);
    require_symbol(&nk::AbstractListModel::row_count);
    require_symbol(&nk::Accessible::numeric_range);
    require_symbol(&nk::Accessible::numeric_settable);
    require_symbol(&nk::Accessible::perform_numeric_set);
    require_symbol(&nk::Accessible::set_numeric_range);
    require_symbol(&nk::Accessible::set_numeric_setter);
    require_symbol(&nk::Avatar::measure);
    require_symbol(&nk::Badge::measure);
    require_symbol(&nk::Banner::allocate);
    require_symbol(&nk::Banner::handle_key_event);
    require_symbol(&nk::Banner::handle_mouse_event);
    require_symbol(&nk::Banner::measure);
    require_symbol(&nk::BoxLayout::has_height_for_width);
    require_symbol(&nk::BoxLayout::height_for_width);
    require_symbol(&nk::Breadcrumb::create);
    require_symbol(&nk::Breadcrumb::cursor_shape);
    require_symbol(&nk::Breadcrumb::damage_regions);
    require_symbol(&nk::Breadcrumb::depth);
    require_symbol(&nk::Breadcrumb::handle_key_event);
    require_symbol(&nk::Breadcrumb::handle_mouse_event);
    require_symbol(&nk::Breadcrumb::hit_test);
    require_symbol(&nk::Breadcrumb::measure);
    require_symbol(&nk::Breadcrumb::on_navigate);
    require_symbol(&nk::Breadcrumb::pop_to);
    require_symbol(&nk::Breadcrumb::push);
    require_symbol(&nk::Breadcrumb::segment);
    require_symbol(&nk::Breadcrumb::set_path);
    require_symbol(&nk::BreakpointBin::allocate);
    require_symbol(&nk::BreakpointBin::has_height_for_width);
    require_symbol(&nk::BreakpointBin::height_for_width);
    require_symbol(&nk::BreakpointBin::measure);
    require_symbol(&nk::BusyOverlay::allocate);
    require_symbol(&nk::Calendar::create);
    require_symbol(&nk::Calendar::cursor_shape);
    require_symbol(&nk::Calendar::displayed_month);
    require_symbol(&nk::Calendar::displayed_year);
    require_symbol(&nk::Calendar::go_next_month);
    require_symbol(&nk::Calendar::go_previous_month);
    require_symbol(&nk::Calendar::handle_key_event);
    require_symbol(&nk::Calendar::handle_mouse_event);
    require_symbol(&nk::Calendar::measure);
    require_symbol(&nk::Calendar::on_date_selected);
    require_symbol(&nk::Calendar::selected_date);
    require_symbol(&nk::Calendar::set_displayed_month);
    require_symbol(&nk::Calendar::set_selected_date);
    require_symbol(&nk::CallbackHandle::valid);
    require_symbol(&nk::CanvasWidget::create);
    require_symbol(&nk::CanvasWidget::measure);
    require_symbol(&nk::CanvasWidget::on_draw);
    require_symbol(&nk::CanvasWidget::queue_canvas_redraw);
    require_symbol(&nk::CheckBox::create);
    require_symbol(&nk::CheckBox::cursor_shape);
    require_symbol(&nk::CheckBox::handle_key_event);
    require_symbol(&nk::CheckBox::handle_mouse_event);
    require_symbol(&nk::CheckBox::is_checked);
    require_symbol(&nk::CheckBox::label);
    require_symbol(&nk::CheckBox::measure);
    require_symbol(&nk::CheckBox::on_toggled);
    require_symbol(&nk::CheckBox::set_checked);
    require_symbol(&nk::CheckBox::set_label);
    require_symbol(&nk::Clamp::allocate);
    require_symbol(&nk::Clamp::has_height_for_width);
    require_symbol(&nk::Clamp::height_for_width);
    require_symbol(&nk::Clamp::measure);
    require_symbol(&nk::ClipStack::active);
    require_symbol(&nk::ClipStack::clear);
    require_symbol(&nk::ClipStack::pop);
    require_symbol(&nk::ClipStack::push);
    require_symbol(&nk::Color::from_rgb);
    require_symbol(&nk::ColorWell::color);
    require_symbol(&nk::ColorWell::create);
    require_symbol(&nk::ColorWell::cursor_shape);
    require_symbol(&nk::ColorWell::handle_key_event);
    require_symbol(&nk::ColorWell::handle_mouse_event);
    require_symbol(&nk::ColorWell::measure);
    require_symbol(&nk::ColorWell::on_activated);
    require_symbol(&nk::ColorWell::set_color);
    require_symbol(&nk::ComboRow::create);
    require_symbol(&nk::ComboRow::on_selection_changed);
    require_symbol(&nk::ComboRow::selected_index);
    require_symbol(&nk::ComboRow::set_items);
    require_symbol(&nk::ComboRow::set_selected_index);
    require_symbol(&nk::CommandPalette::allocate);
    require_symbol(&nk::CommandPalette::cursor_shape);
    require_symbol(&nk::CommandPalette::handle_key_event);
    require_symbol(&nk::CommandPalette::handle_mouse_event);
    require_symbol(&nk::CommandPalette::handle_text_input_event);
    require_symbol(&nk::CommandPalette::measure);
    require_symbol(&nk::CommandPalette::on_focus_changed);
    require_symbol(&nk::Constraints::constrain);
    require_symbol(&nk::Constraints::unbounded);
    require_symbol(&nk::ContextMenu::add_item);
    require_symbol(&nk::ContextMenu::add_separator);
    require_symbol(&nk::ContextMenu::clear);
    require_symbol(&nk::ContextMenu::create);
    require_symbol(&nk::ContextMenu::damage_regions);
    require_symbol(&nk::ContextMenu::dismiss);
    require_symbol(&nk::ContextMenu::handle_key_event);
    require_symbol(&nk::ContextMenu::handle_mouse_event);
    require_symbol(&nk::ContextMenu::hit_test);
    require_symbol(&nk::ContextMenu::is_open);
    require_symbol(&nk::ContextMenu::item_count);
    require_symbol(&nk::ContextMenu::measure);
    require_symbol(&nk::ContextMenu::on_dismissed);
    require_symbol(&nk::ContextMenu::on_item_activated);
    require_symbol(&nk::ContextMenu::show_at);
    require_symbol(&nk::DataTable::allocate);
    require_symbol(&nk::DataTable::handle_key_event);
    require_symbol(&nk::DataTable::handle_mouse_event);
    require_symbol(&nk::DataTable::measure);
    require_symbol(&nk::EntryRow::create);
    require_symbol(&nk::EntryRow::on_text_changed);
    require_symbol(&nk::EntryRow::set_placeholder);
    require_symbol(&nk::EntryRow::set_text);
    require_symbol(&nk::EntryRow::text);
    require_symbol(&nk::EventLoop::current);
    require_symbol(&nk::Expander::allocate);
    require_symbol(&nk::Expander::cursor_shape);
    require_symbol(&nk::Expander::handle_key_event);
    require_symbol(&nk::Expander::handle_mouse_event);
    require_symbol(&nk::Expander::measure);
    require_symbol(&nk::ExpanderRow::allocate);
    require_symbol(&nk::ExpanderRow::handle_mouse_event);
    require_symbol(&nk::ExpanderRow::measure);
    require_symbol(&nk::FrameTimeHistogram::total_count);
    require_symbol(&nk::GridView::allocate);
    require_symbol(&nk::GridView::handle_key_event);
    require_symbol(&nk::GridView::handle_mouse_event);
    require_symbol(&nk::GridView::measure);
    require_symbol(&nk::Headerbar::allocate);
    require_symbol(&nk::Headerbar::handle_mouse_event);
    require_symbol(&nk::Headerbar::measure);
    require_symbol(&nk::Headerbar::set_subtitle);
    require_symbol(&nk::Headerbar::subtitle);
    require_symbol(&nk::InfoBar::create);
    require_symbol(&nk::InfoBar::handle_key_event);
    require_symbol(&nk::InfoBar::handle_mouse_event);
    require_symbol(&nk::InfoBar::is_closable);
    require_symbol(&nk::InfoBar::measure);
    require_symbol(&nk::InfoBar::message);
    require_symbol(&nk::InfoBar::on_dismissed);
    require_symbol(&nk::InfoBar::set_closable);
    require_symbol(&nk::InfoBar::set_message);
    require_symbol(&nk::InfoBar::set_severity);
    require_symbol(&nk::InfoBar::severity);
    require_symbol(&nk::Insets::symmetric);
    require_symbol(&nk::Insets::uniform);
    require_symbol(&nk::Label::has_height_for_width);
    require_symbol(&nk::Label::height_for_width);
    require_symbol(&nk::Label::set_wrapping);
    require_symbol(&nk::Label::wrapping);
    require_symbol(&nk::LayoutManager::allocate);
    require_symbol(&nk::LayoutManager::has_height_for_width);
    require_symbol(&nk::LayoutManager::height_for_width);
    require_symbol(&nk::LayoutManager::measure);
    require_symbol(&nk::LineNode::color);
    require_symbol(&nk::LineNode::end);
    require_symbol(&nk::LineNode::start);
    require_symbol(&nk::LineNode::thickness);
    require_symbol(&nk::LogView::allocate);
    require_symbol(&nk::LogView::append_line);
    require_symbol(&nk::LogView::auto_scroll);
    require_symbol(&nk::LogView::clear);
    require_symbol(&nk::LogView::create);
    require_symbol(&nk::LogView::export_text);
    require_symbol(&nk::LogView::handle_key_event);
    require_symbol(&nk::LogView::handle_mouse_event);
    require_symbol(&nk::LogView::line_count);
    require_symbol(&nk::LogView::line_severity);
    require_symbol(&nk::LogView::line_text);
    require_symbol(&nk::LogView::matches);
    require_symbol(&nk::LogView::max_lines);
    require_symbol(&nk::LogView::measure);
    require_symbol(&nk::LogView::next_match);
    require_symbol(&nk::LogView::on_lines_changed);
    require_symbol(&nk::LogView::previous_match);
    require_symbol(&nk::LogView::search);
    require_symbol(&nk::LogView::set_auto_scroll);
    require_symbol(&nk::LogView::set_max_lines);
    require_symbol(&nk::MenuButton::allocate);
    require_symbol(&nk::NativeMenuItem::action);
    require_symbol(&nk::NativeMenuItem::make_separator);
    require_symbol(&nk::NativeMenuItem::submenu);
    require_symbol(&nk::NativeSurface::content_insets);
    require_symbol(&nk::NativeSurface::framebuffer_size);
    require_symbol(&nk::NativeSurface::native_display_handle);
    require_symbol(&nk::NativeSurface::renderer_backend_support);
    require_symbol(&nk::NativeSurface::set_native_toolbar);
    require_symbol(&nk::NativeSurface::set_titlebar_style);
    require_symbol(&nk::NativeSurface::start_native_drag);
    require_symbol(&nk::NavigationSplitView::allocate);
    require_symbol(&nk::NavigationSplitView::measure);
    require_symbol(&nk::NavigationStack::allocate);
    require_symbol(&nk::NavigationStack::measure);
    require_symbol(&nk::OverlaySplitView::allocate);
    require_symbol(&nk::OverlaySplitView::measure);
    require_symbol(&nk::PathNode::path);
    require_symbol(&nk::PathNode::stroke_color);
    require_symbol(&nk::PathNode::thickness);
    require_symbol(&nk::PlatformBackend::clipboard_text);
    require_symbol(&nk::PlatformBackend::primary_selection_text);
    require_symbol(&nk::PlatformBackend::read_clipboard_text_async);
    require_symbol(&nk::PlatformBackend::set_clipboard_text);
    require_symbol(&nk::PlatformBackend::set_native_app_menu);
    require_symbol(&nk::PlatformBackend::set_primary_selection_text);
    require_symbol(&nk::PlatformBackend::start_system_preferences_observation);
    require_symbol(&nk::PlatformBackend::stop_system_preferences_observation);
    require_symbol(&nk::PlatformBackend::supports_clipboard_text);
    require_symbol(&nk::PlatformBackend::supports_native_app_menu);
    require_symbol(&nk::PlatformBackend::supports_open_file_dialog);
    require_symbol(&nk::PlatformBackend::supports_primary_selection_text);
    require_symbol(&nk::PlatformBackend::supports_system_preferences_observation);
    require_symbol(&nk::Popover::allocate);
    require_symbol(&nk::Popover::damage_regions);
    require_symbol(&nk::Popover::handle_key_event);
    require_symbol(&nk::Popover::handle_mouse_event);
    require_symbol(&nk::Popover::hit_test);
    require_symbol(&nk::Popover::measure);
    require_symbol(&nk::PreferencesGroup::allocate);
    require_symbol(&nk::PreferencesGroup::measure);
    require_symbol(&nk::PreferencesPage::allocate);
    require_symbol(&nk::PreferencesPage::measure);
    require_symbol(&nk::PreferencesRow::allocate);
    require_symbol(&nk::PreferencesRow::handle_key_event);
    require_symbol(&nk::PreferencesRow::handle_mouse_event);
    require_symbol(&nk::PreferencesRow::measure);
    require_symbol(&nk::ProgressBar::create);
    require_symbol(&nk::ProgressBar::fraction);
    require_symbol(&nk::ProgressBar::measure);
    require_symbol(&nk::ProgressBar::pulse);
    require_symbol(&nk::ProgressBar::set_fraction);
    require_symbol(&nk::RadioButton::create);
    require_symbol(&nk::RadioButton::cursor_shape);
    require_symbol(&nk::RadioButton::group);
    require_symbol(&nk::RadioButton::handle_key_event);
    require_symbol(&nk::RadioButton::handle_mouse_event);
    require_symbol(&nk::RadioButton::is_selected);
    require_symbol(&nk::RadioButton::label);
    require_symbol(&nk::RadioButton::measure);
    require_symbol(&nk::RadioButton::on_selected);
    require_symbol(&nk::RadioButton::set_group);
    require_symbol(&nk::RadioButton::set_label);
    require_symbol(&nk::RadioButton::set_selected);
    require_symbol(&nk::RadioGroup::add);
    require_symbol(&nk::RadioGroup::create);
    require_symbol(&nk::RadioGroup::remove);
    require_symbol(&nk::RadioGroup::select);
    require_symbol(&nk::Rect::bottom);
    require_symbol(&nk::Rect::contains);
    require_symbol(&nk::Rect::origin);
    require_symbol(&nk::Rect::right);
    require_symbol(&nk::Rect::size);
    require_symbol(&nk::Renderer::backend);
    require_symbol(&nk::Renderer::begin_frame);
    require_symbol(&nk::Renderer::end_frame);
    require_symbol(&nk::Renderer::present);
    require_symbol(&nk::Renderer::read_back_frame);
    require_symbol(&nk::Renderer::render);
    require_symbol(&nk::Revealer::allocate);
    require_symbol(&nk::Revealer::hit_test);
    require_symbol(&nk::Revealer::measure);
    require_symbol(&nk::SearchBar::allocate);
    require_symbol(&nk::SearchBar::cursor_shape);
    require_symbol(&nk::SearchBar::handle_key_event);
    require_symbol(&nk::SearchBar::handle_mouse_event);
    require_symbol(&nk::SearchBar::hit_test);
    require_symbol(&nk::SearchBar::measure);
    require_symbol(&nk::SearchField::create);
    require_symbol(&nk::SearchField::cursor_shape);
    require_symbol(&nk::SearchField::handle_key_event);
    require_symbol(&nk::SearchField::handle_mouse_event);
    require_symbol(&nk::SearchField::handle_text_input_event);
    require_symbol(&nk::SearchField::measure);
    require_symbol(&nk::SearchField::on_focus_changed);
    require_symbol(&nk::SearchField::on_search);
    require_symbol(&nk::SearchField::on_text_changed);
    require_symbol(&nk::SearchField::placeholder);
    require_symbol(&nk::SearchField::set_placeholder);
    require_symbol(&nk::SearchField::set_text);
    require_symbol(&nk::SearchField::text);
    require_symbol(&nk::Separator::create);
    require_symbol(&nk::Separator::measure);
    require_symbol(&nk::Separator::orientation);
    require_symbol(&nk::Settings::clear);
    require_symbol(&nk::Settings::contains);
    require_symbol(&nk::Settings::default_path);
    require_symbol(&nk::Settings::get_bool);
    require_symbol(&nk::Settings::get_double);
    require_symbol(&nk::Settings::get_int);
    require_symbol(&nk::Settings::get_string);
    require_symbol(&nk::Settings::get_string_list);
    require_symbol(&nk::Settings::get_window_geometry);
    require_symbol(&nk::Settings::load);
    require_symbol(&nk::Settings::path);
    require_symbol(&nk::Settings::push_recent_file);
    require_symbol(&nk::Settings::recent_files);
    require_symbol(&nk::Settings::remove);
    require_symbol(&nk::Settings::save);
    require_symbol(&nk::Settings::set_bool);
    require_symbol(&nk::Settings::set_double);
    require_symbol(&nk::Settings::set_int);
    require_symbol(&nk::Settings::set_string);
    require_symbol(&nk::Settings::set_string_list);
    require_symbol(&nk::Settings::set_window_geometry);
    require_symbol(&nk::Settings::size);
    require_symbol(&nk::Slider::create);
    require_symbol(&nk::Slider::cursor_shape);
    require_symbol(&nk::Slider::handle_key_event);
    require_symbol(&nk::Slider::handle_mouse_event);
    require_symbol(&nk::Slider::maximum);
    require_symbol(&nk::Slider::measure);
    require_symbol(&nk::Slider::minimum);
    require_symbol(&nk::Slider::on_value_changed);
    require_symbol(&nk::Slider::orientation);
    require_symbol(&nk::Slider::set_range);
    require_symbol(&nk::Slider::set_step);
    require_symbol(&nk::Slider::set_value);
    require_symbol(&nk::Slider::step);
    require_symbol(&nk::Slider::value);
    require_symbol(&nk::SnapshotContext::add_linear_gradient);
    require_symbol(&nk::SnapshotContext::add_shadow);
    require_symbol(&nk::SnapshotContext::add_wrapped_text);
    require_symbol(&nk::SnapshotContext::push_opacity);
    require_symbol(&nk::SoftwareRenderer::attach_surface);
    require_symbol(&nk::SoftwareRenderer::backend);
    require_symbol(&nk::SoftwareRenderer::begin_frame);
    require_symbol(&nk::SoftwareRenderer::end_frame);
    require_symbol(&nk::SoftwareRenderer::last_hotspot_counters);
    require_symbol(&nk::SoftwareRenderer::present);
    require_symbol(&nk::SoftwareRenderer::read_back_frame);
    require_symbol(&nk::SoftwareRenderer::render);
    require_symbol(&nk::SoftwareRenderer::set_damage_regions);
    require_symbol(&nk::SoftwareRenderer::set_text_shaper);
    require_symbol(&nk::SpellChecker::check);
    require_symbol(&nk::SpellChecker::suggestions);
    require_symbol(&nk::SpinButton::create);
    require_symbol(&nk::SpinButton::cursor_shape);
    require_symbol(&nk::SpinButton::handle_key_event);
    require_symbol(&nk::SpinButton::handle_mouse_event);
    require_symbol(&nk::SpinButton::maximum);
    require_symbol(&nk::SpinButton::measure);
    require_symbol(&nk::SpinButton::minimum);
    require_symbol(&nk::SpinButton::on_value_changed);
    require_symbol(&nk::SpinButton::precision);
    require_symbol(&nk::SpinButton::set_precision);
    require_symbol(&nk::SpinButton::set_range);
    require_symbol(&nk::SpinButton::set_step);
    require_symbol(&nk::SpinButton::set_value);
    require_symbol(&nk::SpinButton::step);
    require_symbol(&nk::SpinButton::value);
    require_symbol(&nk::Spinner::create);
    require_symbol(&nk::Spinner::diameter);
    require_symbol(&nk::Spinner::is_spinning);
    require_symbol(&nk::Spinner::measure);
    require_symbol(&nk::Spinner::set_diameter);
    require_symbol(&nk::Spinner::set_spinning);
    require_symbol(&nk::SplitButton::allocate);
    require_symbol(&nk::SplitView::allocate);
    require_symbol(&nk::SplitView::create);
    require_symbol(&nk::SplitView::cursor_shape);
    require_symbol(&nk::SplitView::handle_mouse_event);
    require_symbol(&nk::SplitView::measure);
    require_symbol(&nk::SplitView::on_position_changed);
    require_symbol(&nk::SplitView::orientation);
    require_symbol(&nk::SplitView::position);
    require_symbol(&nk::SplitView::set_end_child);
    require_symbol(&nk::SplitView::set_min_end_size);
    require_symbol(&nk::SplitView::set_min_start_size);
    require_symbol(&nk::SplitView::set_position);
    require_symbol(&nk::SplitView::set_start_child);
    require_symbol(&nk::StateStore<int, int>::dispatch);
    require_symbol(&nk::StatusPage::allocate);
    require_symbol(&nk::StatusPage::measure);
    require_symbol(&nk::Switch::create);
    require_symbol(&nk::Switch::cursor_shape);
    require_symbol(&nk::Switch::handle_key_event);
    require_symbol(&nk::Switch::handle_mouse_event);
    require_symbol(&nk::Switch::is_active);
    require_symbol(&nk::Switch::measure);
    require_symbol(&nk::Switch::on_toggled);
    require_symbol(&nk::Switch::set_active);
    require_symbol(&nk::SwitchRow::create);
    require_symbol(&nk::SwitchRow::is_active);
    require_symbol(&nk::SwitchRow::on_toggled);
    require_symbol(&nk::SwitchRow::set_active);
    require_symbol(&nk::TextArea::allocate);
    require_symbol(&nk::TextArea::create);
    require_symbol(&nk::TextArea::cursor_position);
    require_symbol(&nk::TextArea::cursor_shape);
    require_symbol(&nk::TextArea::handle_key_event);
    require_symbol(&nk::TextArea::handle_mouse_event);
    require_symbol(&nk::TextArea::handle_text_input_event);
    require_symbol(&nk::TextArea::has_selection);
    require_symbol(&nk::TextArea::is_editable);
    require_symbol(&nk::TextArea::measure);
    require_symbol(&nk::TextArea::on_focus_changed);
    require_symbol(&nk::TextArea::on_text_changed);
    require_symbol(&nk::TextArea::placeholder);
    require_symbol(&nk::TextArea::select_all);
    require_symbol(&nk::TextArea::selection_end);
    require_symbol(&nk::TextArea::selection_start);
    require_symbol(&nk::TextArea::set_editable);
    require_symbol(&nk::TextArea::set_placeholder);
    require_symbol(&nk::TextArea::set_text);
    require_symbol(&nk::TextArea::set_visible_rows);
    require_symbol(&nk::TextArea::text);
    require_symbol(&nk::TextArea::text_input_caret_rect);
    require_symbol(&nk::TextArea::text_input_state);
    require_symbol(&nk::TextArea::visible_rows);
    require_symbol(&nk::TextField::is_secure_text_entry);
    require_symbol(&nk::TextField::set_secure_text_entry);
    require_symbol(&nk::TextNode::max_width);
    require_symbol(&nk::TextShaper::measure);
    require_symbol(&nk::TextShaper::measure_wrapped);
    require_symbol(&nk::TextShaper::set_scale_factor);
    require_symbol(&nk::TextShaper::shape);
    require_symbol(&nk::TextShaper::shape_wrapped);
    require_symbol(&nk::TimedAnimation::duration);
    require_symbol(&nk::TimedAnimation::value_at);
    require_symbol(&nk::ToastOverlay::allocate);
    require_symbol(&nk::ToastOverlay::handle_mouse_event);
    require_symbol(&nk::ToastOverlay::measure);
    require_symbol(&nk::Toolbar::allocate);
    require_symbol(&nk::Toolbar::cursor_shape);
    require_symbol(&nk::Toolbar::damage_regions);
    require_symbol(&nk::ToolbarView::allocate);
    require_symbol(&nk::ToolbarView::handle_mouse_event);
    require_symbol(&nk::ToolbarView::measure);
    require_symbol(&nk::Tooltip::create);
    require_symbol(&nk::Tooltip::measure);
    require_symbol(&nk::Tooltip::set_text);
    require_symbol(&nk::Tooltip::text);
    require_symbol(&nk::TransformNode::transform);
    require_symbol(&nk::TreeView::allocate);
    require_symbol(&nk::TreeView::handle_key_event);
    require_symbol(&nk::TreeView::handle_mouse_event);
    require_symbol(&nk::TreeView::measure);
    require_symbol(&nk::ViewStack::allocate);
    require_symbol(&nk::ViewStack::measure);
    require_symbol(&nk::VisualEffectView::allocate);
    require_symbol(&nk::VisualEffectView::child);
    require_symbol(&nk::VisualEffectView::clear_fallback_tint);
    require_symbol(&nk::VisualEffectView::corner_radius);
    require_symbol(&nk::VisualEffectView::create);
    require_symbol(&nk::VisualEffectView::material);
    require_symbol(&nk::VisualEffectView::measure);
    require_symbol(&nk::VisualEffectView::set_child);
    require_symbol(&nk::VisualEffectView::set_corner_radius);
    require_symbol(&nk::VisualEffectView::set_fallback_tint);
    require_symbol(&nk::VisualEffectView::set_material);
    require_symbol(&nk::Widget::has_height_for_width);
    require_symbol(&nk::Widget::height_for_width);
    require_symbol(&nk::Window::is_focused);
    require_symbol(&nk::Window::request_close);
    require_symbol(&nk::Window::set_close_policy);
    require_symbol(&nk::WindowInspector::capture_debug_screenshot);
    require_symbol(&nk::accessible_action_name);
    require_symbol(&nk::accessible_relation_kind_name);
    require_symbol(&nk::default_theme_color);
    require_symbol(&nk::frame_budget_ms);
    require_symbol(&nk::frame_diagnostics_artifact_format);
    require_symbol(&nk::frame_diagnostics_trace_export_format);
    require_symbol(&nk::has_atspi_state);
    require_symbol(&nk::has_debug_overlay_flag);
    require_symbol(&nk::has_flag);
    require_symbol(&nk::render_snapshot_artifact_format);
    require_symbol(&nk::renderer_backend_available);
    require_symbol(&nk::renderer_backend_is_gpu);
    require_symbol(&nk::renderer_backend_name);
    require_symbol(&nk::renderer_backend_supported);
    require_symbol(&nk::widget_debug_artifact_format);
    require_symbol(&nk::FilterChip::create);
    require_symbol(&nk::FilterChip::measure);
    require_symbol(&nk::DatePicker::create);
    require_symbol(&nk::DatePicker::date);
    require_symbol(&nk::DatePicker::set_date);
    require_symbol(&nk::DatePicker::set_range);
    require_symbol(&nk::DatePicker::set_formatter);
    require_symbol(&nk::DatePicker::on_date_changed);
    require_symbol(&nk::ColorPicker::create);
    require_symbol(&nk::ColorPicker::parse_hex);
    require_symbol(&nk::ColorPicker::hex);
    require_symbol(&nk::ColorPicker::on_color_changed);
    require_symbol(&nk::FilePicker::create);
    require_symbol(&nk::FilePicker::path);
    require_symbol(&nk::FilePicker::set_path);
    require_symbol(&nk::FilePicker::browse);
    require_symbol(&nk::FilePicker::on_path_changed);
    require_symbol(&nk::FilePicker::on_error);
    require_symbol(&nk::TimePicker::create);
    require_symbol(&nk::TimePicker::hour);
    require_symbol(&nk::TimePicker::minute);
    require_symbol(&nk::TimePicker::set_time);
    require_symbol(&nk::TimePicker::on_time_changed);
    require_symbol(&nk::ShortcutRecorder::create);
    require_symbol(&nk::ShortcutRecorder::begin_recording);
    require_symbol(&nk::ShortcutRecorder::cancel);
    require_symbol(&nk::ShortcutRecorder::recording);
    require_symbol(&nk::ShortcutRecorder::shortcut);
    require_symbol(&nk::ShortcutRecorder::set_conflict_check);
    require_symbol(&nk::ShortcutRecorder::on_recorded);
    require_symbol(&nk::ShortcutRecorder::capture_key_event);
    require_symbol(&nk::ShortcutRecorder::on_focus_changed);
    require_symbol(&nk::RangeSlider::create);
    require_symbol(&nk::RangeSlider::lower);
    require_symbol(&nk::RangeSlider::upper);
    require_symbol(&nk::RangeSlider::set_values);
    require_symbol(&nk::RangeSlider::set_step);
    require_symbol(&nk::RangeSlider::on_values_changed);
    require_symbol(&nk::RangeSlider::measure);
    require_symbol(&nk::RangeSlider::allocate);
    require_symbol(&nk::RangeSlider::handle_mouse_event);
    require_symbol(&nk::WrapLayout::measure);
    require_symbol(&nk::WrapLayout::has_height_for_width);
    require_symbol(&nk::WrapLayout::height_for_width);
    require_symbol(&nk::WrapLayout::allocate);
    require_symbol(&nk::WrapBox::create);
    require_symbol(&nk::WrapBox::append);
    require_symbol(&nk::WrapBox::remove);
    require_symbol(&nk::FormField::create);
    require_symbol(&nk::FormField::editor);
    require_symbol(&nk::FormField::error);
    require_symbol(&nk::FormField::validate);
    require_symbol(&nk::FormField::validate_all);
    require_symbol(&nk::ComboBox::is_searchable);
    require_symbol(&nk::ComboBox::set_searchable);
    require_symbol(&nk::Dialog::set_response_enabled);
    require_symbol(&nk::SpinButton::set_minimum_digits);
    require_symbol(&nk::Widget::capture_key_event);
    require_symbol(&nk::StringListModel::set_item);
    require_symbol(&nk::Calendar::set_date_formatter);
    require_symbol(&nk::Calendar::allocate);
    require_symbol(&nk::DataTable::reveal_row);
    require_symbol(&nk::DataTable::begin_edit);
    require_symbol(&nk::DataTable::commit_edit);
    require_symbol(&nk::DataTable::cancel_edit);
    require_symbol(&nk::DataTable::is_editing);
    require_symbol(&nk::DataTable::edit_error);
    require_symbol(&nk::UndoStack::push);
    require_symbol(&nk::UndoStack::undo);
    require_symbol(&nk::UndoStack::redo);
    require_symbol(&nk::UndoStack::clear);
    require_symbol(&nk::UndoStack::can_undo);
    require_symbol(&nk::UndoStack::can_redo);
    require_symbol(&nk::UndoStack::undo_label);
    require_symbol(&nk::UndoStack::redo_label);
    require_symbol(&nk::UndoStack::on_changed);
    require_symbol(&nk::BreadcrumbBar::create);
    require_symbol(&nk::BreadcrumbBar::set_location);
    require_symbol(&nk::BreadcrumbBar::location);
    require_symbol(&nk::BreadcrumbBar::on_location_requested);
    require_symbol(&nk::FileBrowser::create);
    require_symbol(&nk::FileBrowser::open_directory);
    require_symbol(&nk::FileBrowser::refresh);
    require_symbol(&nk::FileBrowser::go_up);
    require_symbol(&nk::FileBrowser::directory);
    require_symbol(&nk::FileBrowser::entries);
    require_symbol(&nk::FileBrowser::error);
    require_symbol(&nk::FileBrowser::activate);
    require_symbol(&nk::FileBrowser::on_file_activated);
    require_symbol(&nk::FileBrowser::on_directory_changed);
    require_symbol(&nk::ChartView::create);
    require_symbol(&nk::ChartView::type);
    require_symbol(&nk::ChartView::set_type);
    require_symbol(&nk::ChartView::set_points);
    require_symbol(&nk::ChartView::points);
    require_symbol(&nk::ChartView::selected_index);
    require_symbol(&nk::ChartView::select);
    require_symbol(&nk::ChartView::on_selection_changed);
    require_symbol(&nk::ChartView::measure);
    require_symbol(&nk::ChartView::handle_key_event);
    require_symbol(&nk::ChartView::handle_mouse_event);
    require_symbol(&nk::TreeTable::create);
    require_symbol(&nk::TreeTable::tree);
    require_symbol(&nk::TreeTable::node_at);
    require_symbol(&nk::TreeTable::current_node);
    require_symbol(&nk::TreeTable::on_node_activated);
    require_symbol(&nk::TreeTable::handle_key_event);
    require_symbol(&nk::DockPanel::docked_edge);
    require_symbol(&nk::DockManager::create);
    require_symbol(&nk::DockManager::add_panel);
    require_symbol(&nk::DockManager::panel);
    require_symbol(&nk::DockManager::save_layout);
    require_symbol(&nk::DockManager::restore_layout);
    require_symbol(&nk::DockManager::measure);
    require_symbol(&nk::DockManager::allocate);
    require_symbol(&nk::Wizard::create);
    require_symbol(&nk::Wizard::add_step);
    require_symbol(&nk::Wizard::current_step);
    require_symbol(&nk::Wizard::error);
    require_symbol(&nk::Wizard::clear_error);
    require_symbol(&nk::Wizard::set_finish_label);
    require_symbol(&nk::Wizard::finished);
    require_symbol(&nk::Wizard::next);
    require_symbol(&nk::Wizard::back);
    require_symbol(&nk::Wizard::restart);
    require_symbol(&nk::Wizard::on_step_changed);
    require_symbol(&nk::Wizard::on_finished);
    require_symbol(&nk::NotificationCenter::create);
    require_symbol(&nk::NotificationCenter::post);
    require_symbol(&nk::NotificationCenter::history);
    require_symbol(&nk::NotificationCenter::unread_count);
    require_symbol(&nk::NotificationCenter::mark_read);
    require_symbol(&nk::NotificationCenter::dismiss);
    require_symbol(&nk::NotificationCenter::mark_all_read);
    require_symbol(&nk::NotificationCenter::clear);
    require_symbol(&nk::NotificationCenter::save_history);
    require_symbol(&nk::NotificationCenter::restore_history);
    require_symbol(&nk::NotificationCenter::on_changed);
    require_symbol(&nk::CodeEditor::create);
    require_symbol(&nk::CodeEditor::toggle_fold);
    require_symbol(&nk::CodeEditor::unfold_all);
    require_symbol(&nk::CodeEditor::folded);
    require_symbol(&nk::CodeEditor::visible_line_count);
    require_symbol(&nk::CodeEditor::handle_key_event);
    require_symbol(&nk::CodeEditor::handle_mouse_event);
    require_symbol(&nk::RichTextEditor::create);
    require_symbol(&nk::RichTextEditor::toggle_format);
    require_symbol(&nk::RichTextEditor::toggle_selection);
    require_symbol(&nk::RichTextEditor::has_format);
    require_symbol(&nk::RichTextEditor::handle_key_event);
    require_symbol(&nk::AutoCompleteBox::create);
    require_symbol(&nk::AutoCompleteBox::set_items);
    require_symbol(&nk::AutoCompleteBox::set_provider);
    require_symbol(&nk::AutoCompleteBox::suggestions);
    require_symbol(&nk::AutoCompleteBox::pending);
    require_symbol(&nk::AutoCompleteBox::accept);
    require_symbol(&nk::AutoCompleteBox::dismiss);
    require_symbol(&nk::AutoCompleteBox::on_suggestion_accepted);
    require_symbol(&nk::AutoCompleteBox::allocate);
    require_symbol(&nk::AutoCompleteBox::hit_test);
    require_symbol(&nk::AutoCompleteBox::damage_regions);
    require_symbol(&nk::AutoCompleteBox::handle_key_event);
    require_symbol(&nk::AutoCompleteBox::handle_mouse_event);
    require_symbol(&nk::AutoCompleteBox::on_focus_changed);
    require_symbol(&nk::DockPanel::create);
    require_symbol(&nk::DockPanel::placement);
    require_symbol(&nk::DockPanel::set_placement);
    require_symbol(&nk::DockPanel::tool_fraction);
    require_symbol(&nk::DockPanel::set_tool_fraction);
    require_symbol(&nk::DockPanel::floating_window);
    require_symbol(&nk::DockPanel::on_placement_changed);
    require_symbol(&nk::DockPanel::measure);
    require_symbol(&nk::DockPanel::allocate);
    require_symbol(&nk::PropertyGrid::create);
    require_symbol(&nk::PropertyGrid::add_property);
    require_symbol(&nk::PropertyGrid::value);
    require_symbol(&nk::PropertyGrid::set_value);
    require_symbol(&nk::PropertyGrid::on_changed);
    require_symbol(&nk::DataTable::resize_column);
    require_symbol(&nk::CheckBox::check_state);
    require_symbol(&nk::CheckBox::set_check_state);
    require_symbol(&nk::CheckBox::on_check_state_changed);
    require_symbol(&nk::TabBar::move_tab);
    require_symbol(&nk::TabBar::on_tab_moved);
    require_symbol(
        static_cast<nk::AccessibleRole (nk::Accessible::*)() const>(&nk::Accessible::role));
    require_symbol(
        static_cast<void (nk::Accessible::*)(nk::AccessibleRole)>(&nk::Accessible::set_role));
    require_symbol(
        static_cast<std::string_view (nk::Accessible::*)() const>(&nk::Accessible::name));
    require_symbol(static_cast<void (nk::Accessible::*)(std::string)>(&nk::Accessible::set_name));
    require_symbol(
        static_cast<std::string_view (nk::Accessible::*)() const>(&nk::Accessible::description));
    require_symbol(
        static_cast<void (nk::Accessible::*)(std::string)>(&nk::Accessible::set_description));
    require_symbol(static_cast<bool (nk::Accessible::*)() const>(&nk::Accessible::is_hidden));
    require_symbol(static_cast<void (nk::Accessible::*)(bool)>(&nk::Accessible::set_hidden));
    require_symbol(static_cast<nk::StateFlags (nk::Accessible::*)() const>(&nk::Accessible::state));
    require_symbol(
        static_cast<void (nk::Accessible::*)(nk::StateFlags)>(&nk::Accessible::set_state));
    require_symbol(
        static_cast<std::string_view (nk::Accessible::*)() const>(&nk::Accessible::value));
    require_symbol(static_cast<void (nk::Accessible::*)(std::string)>(&nk::Accessible::set_value));
    require_symbol(
        static_cast<void (nk::Accessible::*)(nk::AccessibleAction, std::function<bool()>)>(
            &nk::Accessible::add_action));
    require_symbol(static_cast<void (nk::Accessible::*)(nk::AccessibleAction)>(
        &nk::Accessible::remove_action));
    require_symbol(static_cast<bool (nk::Accessible::*)(nk::AccessibleAction) const>(
        &nk::Accessible::supports_action));
    require_symbol(static_cast<std::span<const nk::AccessibleAction> (nk::Accessible::*)() const>(
        &nk::Accessible::actions));
    require_symbol(static_cast<bool (nk::Accessible::*)(nk::AccessibleAction) const>(
        &nk::Accessible::perform_action));
    require_symbol(static_cast<void (nk::Accessible::*)(nk::AccessibleRelationKind, std::string)>(
        &nk::Accessible::set_relation));
    require_symbol(static_cast<void (nk::Accessible::*)(nk::AccessibleRelationKind)>(
        &nk::Accessible::remove_relation));
    require_symbol(static_cast<std::span<const nk::AccessibleRelation> (nk::Accessible::*)() const>(
        &nk::Accessible::relations));
    require_symbol(&nk::atspi_sanitize_object_name);
    require_symbol(&nk::atspi_role_name);
    require_symbol(&nk::atspi_state_bits);
    require_symbol(&nk::build_atspi_window_snapshot);
    require_symbol(&nk::find_atspi_accessible_node);
    require_symbol(static_cast<std::string_view (nk::Action::*)() const>(&nk::Action::name));
    require_symbol(static_cast<bool (nk::Action::*)() const>(&nk::Action::is_enabled));
    require_symbol(static_cast<void (nk::Action::*)(bool)>(&nk::Action::set_enabled));
    require_symbol(static_cast<void (nk::Action::*)()>(&nk::Action::activate));
    require_symbol(static_cast<nk::Signal<>& (nk::Action::*)()>(&nk::Action::on_activated));
    require_symbol(
        static_cast<void (nk::ActionGroup::*)(std::shared_ptr<nk::Action>)>(&nk::ActionGroup::add));
    require_symbol(static_cast<nk::Action* (nk::ActionGroup::*)(std::string_view) const>(
        &nk::ActionGroup::lookup));
    require_symbol(
        static_cast<void (nk::ActionGroup::*)(std::string_view)>(&nk::ActionGroup::activate));
    require_symbol(&nk::Action::is_checkable);
    require_symbol(&nk::Action::set_checkable);
    require_symbol(&nk::Action::is_checked);
    require_symbol(&nk::Action::set_checked);
    require_symbol(&nk::Action::on_changed);
    require_symbol(&nk::ActionGroup::find);
    require_symbol(&nk::ActionGroup::remove);
    require_symbol(&nk::ActionGroup::on_changed);
    require_symbol(&nk::Button::set_action);
    require_symbol(&nk::Button::action);
    require_symbol(&nk::MenuBar::set_action_group);
    require_symbol(&nk::MenuBar::action_group);
    require_symbol(&nk::CommandPalette::set_action_group);
    require_symbol(&nk::CommandPalette::action_group);
    require_symbol(&nk::Window::set_action_group);
    require_symbol(&nk::Window::action_group);
    require_symbol(&nk::Window::add_shortcut);
    require_symbol(&nk::Window::clear_shortcuts);
    require_symbol(
        static_cast<nk::Widget* (nk::EventController::*)() const>(&nk::EventController::widget));
    require_symbol(static_cast<nk::Signal<float, float>& (nk::PointerController::*)()>(
        &nk::PointerController::on_enter));
    require_symbol(
        static_cast<nk::Signal<>& (nk::PointerController::*)()>(&nk::PointerController::on_leave));
    require_symbol(static_cast<nk::Signal<float, float>& (nk::PointerController::*)()>(
        &nk::PointerController::on_motion));
    require_symbol(static_cast<nk::Signal<float, float, int>& (nk::PointerController::*)()>(
        &nk::PointerController::on_pressed));
    require_symbol(static_cast<nk::Signal<float, float, int>& (nk::PointerController::*)()>(
        &nk::PointerController::on_released));
    require_symbol(static_cast<nk::Signal<int, int>& (nk::KeyboardController::*)()>(
        &nk::KeyboardController::on_key_pressed));
    require_symbol(static_cast<nk::Signal<int, int>& (nk::KeyboardController::*)()>(
        &nk::KeyboardController::on_key_released));
    require_symbol(
        static_cast<nk::Signal<>& (nk::FocusController::*)()>(&nk::FocusController::on_focus_in));
    require_symbol(
        static_cast<nk::Signal<>& (nk::FocusController::*)()>(&nk::FocusController::on_focus_out));
    require_symbol(&nk::frame_request_reason_name);
    require_symbol(&nk::gpu_present_path_name);
    require_symbol(&nk::gpu_present_tradeoff_name);
    require_symbol(&nk::has_frame_request_reason);
    require_symbol(&nk::classify_frame_time);
    require_symbol(&nk::build_frame_time_histogram);
    require_symbol(&nk::count_render_snapshot_nodes);
    require_symbol(&nk::build_render_snapshot);
    require_symbol(&nk::format_widget_debug_tree);
    require_symbol(&nk::format_widget_debug_json);
    require_symbol(&nk::parse_widget_debug_json);
    require_symbol(&nk::load_widget_debug_json_file);
    require_symbol(&nk::save_widget_debug_json_file);
    require_symbol(&nk::format_render_snapshot_tree);
    require_symbol(&nk::format_render_snapshot_json);
    require_symbol(&nk::parse_render_snapshot_json);
    require_symbol(&nk::load_render_snapshot_json_file);
    require_symbol(&nk::save_render_snapshot_json_file);
    require_symbol(&nk::format_frame_diagnostics_artifact_json);
    require_symbol(&nk::parse_frame_diagnostics_artifact_json);
    require_symbol(&nk::load_frame_diagnostics_artifact_json_file);
    require_symbol(&nk::save_frame_diagnostics_artifact_json_file);
    require_symbol(&nk::format_frame_diagnostics_trace_json);
    require_symbol(&nk::parse_frame_diagnostics_trace_json);
    require_symbol(&nk::load_frame_diagnostics_trace_json_file);
    require_symbol(&nk::save_frame_diagnostics_trace_json_file);
    require_symbol(
        static_cast<int (nk::StyleSelector::*)() const>(&nk::StyleSelector::specificity));
    require_symbol(&nk::set_log_level);
    require_symbol(&nk::log_level);
    require_symbol(&nk::log);
    require_symbol(&nk::detail::should_log);
    require_symbol(&nk::Signal<int>::connect);
    require_symbol(&nk::Signal<int>::emit);
    require_symbol(&nk::Signal<int>::connection_count);
    require_symbol(&nk::Signal<int>::disconnect_all);
    require_symbol(static_cast<void (nk::Connection::*)()>(&nk::Connection::disconnect));
    require_symbol(static_cast<bool (nk::Connection::*)() const>(&nk::Connection::connected));
    require_symbol(
        static_cast<nk::ScopedConnection& (nk::ScopedConnection::*)(nk::ScopedConnection&&)>(
            &nk::ScopedConnection::operator=));
    require_symbol(
        static_cast<void (nk::ScopedConnection::*)()>(&nk::ScopedConnection::disconnect));
    require_symbol(
        static_cast<nk::Connection (nk::ScopedConnection::*)()>(&nk::ScopedConnection::release));
    require_symbol(
        static_cast<bool (nk::ScopedConnection::*)() const>(&nk::ScopedConnection::connected));
    require_symbol(static_cast<const int& (nk::Property<int>::*)() const>(&nk::Property<int>::get));
    require_symbol(static_cast<void (nk::Property<int>::*)(int)>(&nk::Property<int>::set));
    require_symbol(
        static_cast<nk::Signal<int>& (nk::Property<int>::*)()>(&nk::Property<int>::on_changed));
    require_symbol(static_cast<nk::ScopedConnection (nk::Property<int>::*)(nk::Property<int>&)>(
        &nk::Property<int>::bind_to));
    require_symbol(
        static_cast<std::pair<nk::ScopedConnection, nk::ScopedConnection> (nk::Property<int>::*)(
            nk::Property<int>&)>(&nk::Property<int>::bind_bidirectional));
    require_symbol(static_cast<void (*)(std::shared_ptr<int>)>(
        &nk::ServiceLocator::register_service<int, int>));
    require_symbol(static_cast<void (*)()>(&nk::ServiceLocator::register_service<int>));
    require_symbol(static_cast<std::shared_ptr<int> (*)()>(&nk::ServiceLocator::get<int>));
    require_symbol(static_cast<bool (*)()>(&nk::ServiceLocator::has<int>));
    require_symbol(static_cast<void (*)()>(&nk::ServiceLocator::clear));
    require_symbol(
        static_cast<nk::Result<void> (nk::MessageCatalog::*)(const std::filesystem::path&)>(
            &nk::MessageCatalog::load));
    require_symbol(
        static_cast<void (nk::MessageCatalog::*)() noexcept>(&nk::MessageCatalog::clear));
    require_symbol(static_cast<bool (nk::MessageCatalog::*)(std::string_view) const>(
        &nk::MessageCatalog::contains));
    require_symbol(static_cast<std::size_t (nk::MessageCatalog::*)() const noexcept>(
        &nk::MessageCatalog::size));
    require_symbol(
        static_cast<std::string (nk::MessageCatalog::*)(
            std::string_view, const nk::MessageArguments&) const>(&nk::MessageCatalog::translate));
    require_symbol(static_cast<float (nk::BoxLayout::*)() const>(&nk::BoxLayout::spacing));
    require_symbol(
        static_cast<nk::Orientation (nk::BoxLayout::*)() const>(&nk::BoxLayout::orientation));
    require_symbol(
        static_cast<void (nk::BoxLayout::*)(nk::Orientation)>(&nk::BoxLayout::set_orientation));
    require_symbol(
        static_cast<std::shared_ptr<nk::Box> (*)(nk::Orientation, float)>(&nk::Box::create));
    require_symbol(static_cast<nk::Orientation (nk::Box::*)() const>(&nk::Box::orientation));
    require_symbol(static_cast<void (nk::Box::*)(nk::Orientation)>(&nk::Box::set_orientation));
    require_symbol(static_cast<float (nk::Box::*)() const>(&nk::Box::spacing));
    require_symbol(static_cast<void (nk::Box::*)(float)>(&nk::Box::set_spacing));
    require_symbol(static_cast<bool (nk::Box::*)() const>(&nk::Box::homogeneous));
    require_symbol(static_cast<void (nk::Box::*)(bool)>(&nk::Box::set_homogeneous));
    require_symbol(static_cast<void (nk::Box::*)(std::shared_ptr<nk::Widget>)>(&nk::Box::append));
    require_symbol(static_cast<void (nk::Box::*)(std::shared_ptr<nk::Widget>)>(&nk::Box::prepend));
    require_symbol(
        static_cast<void (nk::Box::*)(std::size_t, std::shared_ptr<nk::Widget>)>(&nk::Box::insert));
    require_symbol(static_cast<void (nk::Box::*)(nk::Widget&)>(&nk::Box::remove));
    require_symbol(static_cast<void (nk::Box::*)()>(&nk::Box::clear));
    require_symbol(static_cast<void (nk::BoxLayout::*)(float)>(&nk::BoxLayout::set_spacing));
    require_symbol(static_cast<bool (nk::BoxLayout::*)() const>(&nk::BoxLayout::homogeneous));
    require_symbol(static_cast<void (nk::BoxLayout::*)(bool)>(&nk::BoxLayout::set_homogeneous));
    require_symbol(static_cast<nk::SizeRequest (nk::BoxLayout::*)(
                       const nk::Widget&, const nk::Constraints&) const>(&nk::BoxLayout::measure));
    require_symbol(static_cast<void (nk::BoxLayout::*)(nk::Widget&, const nk::Rect&)>(
        &nk::BoxLayout::allocate));
    require_symbol(static_cast<bool (nk::BreakpointCondition::*)(nk::Size) const>(
        &nk::BreakpointCondition::matches));
    require_symbol(&nk::Breakpoint::create);
    require_symbol(&nk::Breakpoint::condition);
    require_symbol(&nk::Breakpoint::set_condition);
    require_symbol(&nk::Breakpoint::is_active);
    require_symbol(&nk::Breakpoint::on_active_changed);
    require_symbol(&nk::BreakpointBin::create);
    require_symbol(&nk::BreakpointBin::set_child);
    require_symbol(&nk::BreakpointBin::child);
    require_symbol(&nk::BreakpointBin::add_breakpoint);
    require_symbol(&nk::BreakpointBin::remove_breakpoint);
    require_symbol(&nk::BreakpointBin::clear_breakpoints);
    require_symbol(&nk::BreakpointBin::breakpoints);
    require_symbol(static_cast<float (nk::GridLayout::*)() const>(&nk::GridLayout::row_spacing));
    require_symbol(static_cast<void (nk::GridLayout::*)(float)>(&nk::GridLayout::set_row_spacing));
    require_symbol(static_cast<float (nk::GridLayout::*)() const>(&nk::GridLayout::column_spacing));
    require_symbol(
        static_cast<void (nk::GridLayout::*)(float)>(&nk::GridLayout::set_column_spacing));
    require_symbol(static_cast<void (nk::GridLayout::*)(nk::Widget&, int, int, int, int)>(
        &nk::GridLayout::attach));
    require_symbol(static_cast<void (nk::GridLayout::*)(nk::Widget&)>(&nk::GridLayout::remove));
    require_symbol(static_cast<void (nk::GridLayout::*)()>(&nk::GridLayout::clear));
    require_symbol(static_cast<nk::SizeRequest (nk::GridLayout::*)(
                       const nk::Widget&, const nk::Constraints&) const>(&nk::GridLayout::measure));
    require_symbol(static_cast<void (nk::GridLayout::*)(nk::Widget&, const nk::Rect&)>(
        &nk::GridLayout::allocate));
    require_symbol(
        static_cast<nk::SizeRequest (nk::StackLayout::*)(const nk::Widget&, const nk::Constraints&)
                        const>(&nk::StackLayout::measure));
    require_symbol(static_cast<void (nk::StackLayout::*)(nk::Widget&, const nk::Rect&)>(
        &nk::StackLayout::allocate));
    require_symbol(static_cast<std::string (nk::AbstractListModel::*)(std::size_t) const>(
        &nk::AbstractListModel::display_text));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractListModel::*)()>(
        &nk::AbstractListModel::on_rows_about_to_insert));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractListModel::*)()>(
        &nk::AbstractListModel::on_rows_inserted));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractListModel::*)()>(
        &nk::AbstractListModel::on_rows_about_to_remove));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractListModel::*)()>(
        &nk::AbstractListModel::on_rows_removed));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractListModel::*)()>(
        &nk::AbstractListModel::on_data_changed));
    require_symbol(static_cast<nk::Signal<>& (nk::AbstractListModel::*)()>(
        &nk::AbstractListModel::on_model_reset));
    // REMOVED (protected member, caught by audit iteration): (void)static_cast<void
    // (nk::AbstractListModel::*)(std::size_t,
    // std::size_t)>(&nk::AbstractListModel::begin_insert_rows); REMOVED (protected member, caught
    // by audit iteration): (void)static_cast<void
    // (nk::AbstractListModel::*)()>(&nk::AbstractListModel::end_insert_rows); REMOVED (protected
    // member, caught by audit iteration): (void)static_cast<void
    // (nk::AbstractListModel::*)(std::size_t,
    // std::size_t)>(&nk::AbstractListModel::begin_remove_rows); REMOVED (protected member, caught
    // by audit iteration): (void)static_cast<void
    // (nk::AbstractListModel::*)()>(&nk::AbstractListModel::end_remove_rows); REMOVED (protected
    // member, caught by audit iteration): (void)static_cast<void
    // (nk::AbstractListModel::*)(std::size_t,
    // std::size_t)>(&nk::AbstractListModel::notify_data_changed); REMOVED (protected member, caught
    // by audit iteration): (void)static_cast<void
    // (nk::AbstractListModel::*)()>(&nk::AbstractListModel::notify_model_reset);
    require_symbol(
        static_cast<std::size_t (nk::StringListModel::*)() const>(&nk::StringListModel::row_count));
    require_symbol(static_cast<std::any (nk::StringListModel::*)(std::size_t) const>(
        &nk::StringListModel::data));
    require_symbol(static_cast<std::string (nk::StringListModel::*)(std::size_t) const>(
        &nk::StringListModel::display_text));
    require_symbol(
        static_cast<void (nk::StringListModel::*)(std::string)>(&nk::StringListModel::append));
    require_symbol(static_cast<void (nk::StringListModel::*)(std::size_t, std::string)>(
        &nk::StringListModel::insert));
    require_symbol(
        static_cast<void (nk::StringListModel::*)(std::size_t)>(&nk::StringListModel::remove));
    require_symbol(static_cast<void (nk::StringListModel::*)()>(&nk::StringListModel::clear));
    require_symbol(static_cast<const std::string& (nk::StringListModel::*)(std::size_t) const>(
        &nk::StringListModel::at));
    require_symbol(
        static_cast<void (nk::FilterListModel::*)(std::shared_ptr<nk::AbstractListModel>)>(
            &nk::FilterListModel::set_source_model));
    require_symbol(static_cast<nk::AbstractListModel* (nk::FilterListModel::*)() const>(
        &nk::FilterListModel::source_model));
    require_symbol(static_cast<void (nk::FilterListModel::*)(nk::ListModelFilter)>(
        &nk::FilterListModel::set_filter));
    require_symbol(
        static_cast<bool (nk::FilterListModel::*)() const>(&nk::FilterListModel::has_filter));
    require_symbol(
        static_cast<std::size_t (nk::FilterListModel::*)() const>(&nk::FilterListModel::row_count));
    require_symbol(static_cast<std::any (nk::FilterListModel::*)(std::size_t) const>(
        &nk::FilterListModel::data));
    require_symbol(static_cast<std::string (nk::FilterListModel::*)(std::size_t) const>(
        &nk::FilterListModel::display_text));
    require_symbol(static_cast<std::size_t (nk::FilterListModel::*)(std::size_t) const>(
        &nk::FilterListModel::map_to_source));
    require_symbol(
        static_cast<std::optional<std::size_t> (nk::FilterListModel::*)(std::size_t) const>(
            &nk::FilterListModel::map_from_source));
    require_symbol(static_cast<void (nk::SortListModel::*)(std::shared_ptr<nk::AbstractListModel>)>(
        &nk::SortListModel::set_source_model));
    require_symbol(static_cast<nk::AbstractListModel* (nk::SortListModel::*)() const>(
        &nk::SortListModel::source_model));
    require_symbol(
        static_cast<void (nk::SortListModel::*)(nk::ListModelLess)>(&nk::SortListModel::set_less));
    require_symbol(static_cast<bool (nk::SortListModel::*)() const>(&nk::SortListModel::has_less));
    require_symbol(
        static_cast<void (nk::SortListModel::*)(nk::ListModelSortKey, nk::ListModelSortDirection)>(
            &nk::SortListModel::set_sort_key));
    require_symbol(
        static_cast<bool (nk::SortListModel::*)() const>(&nk::SortListModel::has_sort_key));
    require_symbol(
        static_cast<std::size_t (nk::SortListModel::*)() const>(&nk::SortListModel::row_count));
    require_symbol(
        static_cast<std::any (nk::SortListModel::*)(std::size_t) const>(&nk::SortListModel::data));
    require_symbol(static_cast<std::string (nk::SortListModel::*)(std::size_t) const>(
        &nk::SortListModel::display_text));
    require_symbol(static_cast<std::size_t (nk::SortListModel::*)(std::size_t) const>(
        &nk::SortListModel::map_to_source));
    require_symbol(
        static_cast<std::optional<std::size_t> (nk::SortListModel::*)(std::size_t) const>(
            &nk::SortListModel::map_from_source));
    require_symbol(
        static_cast<nk::SelectionMode (nk::SelectionModel::*)() const>(&nk::SelectionModel::mode));
    require_symbol(static_cast<void (nk::SelectionModel::*)(nk::SelectionMode)>(
        &nk::SelectionModel::set_mode));
    require_symbol(
        static_cast<void (nk::SelectionModel::*)(std::size_t)>(&nk::SelectionModel::select));
    require_symbol(
        static_cast<void (nk::SelectionModel::*)(std::size_t)>(&nk::SelectionModel::deselect));
    require_symbol(
        static_cast<void (nk::SelectionModel::*)(std::size_t)>(&nk::SelectionModel::toggle));
    require_symbol(static_cast<void (nk::SelectionModel::*)()>(&nk::SelectionModel::clear));
    require_symbol(static_cast<bool (nk::SelectionModel::*)(std::size_t) const>(
        &nk::SelectionModel::is_selected));
    require_symbol(static_cast<const std::set<std::size_t>& (nk::SelectionModel::*)() const>(
        &nk::SelectionModel::selected_rows));
    require_symbol(
        static_cast<std::size_t (nk::SelectionModel::*)() const>(&nk::SelectionModel::current_row));
    require_symbol(
        static_cast<bool (nk::SelectionModel::*)() const>(&nk::SelectionModel::has_current_row));
    require_symbol(static_cast<void (nk::SelectionModel::*)(std::size_t)>(
        &nk::SelectionModel::set_current_row));
    require_symbol(static_cast<nk::Signal<>& (nk::SelectionModel::*)()>(
        &nk::SelectionModel::on_selection_changed));
    require_symbol(static_cast<nk::Signal<std::size_t>& (nk::SelectionModel::*)()>(
        &nk::SelectionModel::on_current_changed));
    require_symbol(
        static_cast<nk::TreeNodeId (nk::TreeModel::*)(std::string)>(&nk::TreeModel::add_root));
    require_symbol(static_cast<nk::TreeNodeId (nk::TreeModel::*)(nk::TreeNodeId, std::string)>(
        &nk::TreeModel::append_child));
    require_symbol(static_cast<void (nk::TreeModel::*)()>(&nk::TreeModel::clear));
    require_symbol(
        static_cast<bool (nk::TreeModel::*)(nk::TreeNodeId) const>(&nk::TreeModel::contains));
    require_symbol(static_cast<std::string_view (nk::TreeModel::*)(nk::TreeNodeId) const>(
        &nk::TreeModel::display_text));
    require_symbol(static_cast<void (nk::TreeModel::*)(nk::TreeNodeId, std::string)>(
        &nk::TreeModel::set_display_text));
    require_symbol(static_cast<nk::TreeNodeId (nk::TreeModel::*)(nk::TreeNodeId) const>(
        &nk::TreeModel::parent));
    require_symbol(
        static_cast<std::span<const nk::TreeNodeId> (nk::TreeModel::*)(nk::TreeNodeId) const>(
            &nk::TreeModel::children));
    require_symbol(static_cast<std::span<const nk::TreeNodeId> (nk::TreeModel::*)() const>(
        &nk::TreeModel::roots));
    require_symbol(
        static_cast<bool (nk::TreeModel::*)(nk::TreeNodeId) const>(&nk::TreeModel::has_children));
    require_symbol(
        static_cast<std::size_t (nk::TreeModel::*)(nk::TreeNodeId) const>(&nk::TreeModel::depth));
    require_symbol(
        static_cast<void (nk::TreeModel::*)(nk::TreeNodeId, bool)>(&nk::TreeModel::set_expanded));
    require_symbol(
        static_cast<void (nk::TreeModel::*)(nk::TreeNodeId)>(&nk::TreeModel::toggle_expanded));
    require_symbol(
        static_cast<bool (nk::TreeModel::*)(nk::TreeNodeId) const>(&nk::TreeModel::is_expanded));
    require_symbol(
        static_cast<std::size_t (nk::TreeModel::*)() const>(&nk::TreeModel::visible_row_count));
    require_symbol(static_cast<nk::TreeNodeId (nk::TreeModel::*)(std::size_t) const>(
        &nk::TreeModel::visible_node_at));
    require_symbol(static_cast<std::optional<std::size_t> (nk::TreeModel::*)(nk::TreeNodeId) const>(
        &nk::TreeModel::visible_row_for_node));
    require_symbol(static_cast<nk::Signal<>& (nk::TreeModel::*)()>(&nk::TreeModel::on_model_reset));
    require_symbol(static_cast<std::size_t (nk::AbstractTableModel::*)() const>(
        &nk::AbstractTableModel::row_count));
    require_symbol(static_cast<std::size_t (nk::AbstractTableModel::*)() const>(
        &nk::AbstractTableModel::column_count));
    require_symbol(
        static_cast<std::any (nk::AbstractTableModel::*)(std::size_t, std::size_t) const>(
            &nk::AbstractTableModel::data));
    require_symbol(
        static_cast<std::string (nk::AbstractTableModel::*)(std::size_t, std::size_t) const>(
            &nk::AbstractTableModel::display_text));
    require_symbol(static_cast<std::string (nk::AbstractTableModel::*)(std::size_t) const>(
        &nk::AbstractTableModel::header_text));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_rows_about_to_insert));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_rows_inserted));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_rows_about_to_remove));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_rows_removed));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_columns_about_to_insert));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_columns_inserted));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_columns_about_to_remove));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_columns_removed));
    require_symbol(static_cast<nk::Signal<std::size_t, std::size_t, std::size_t, std::size_t>& (
                       nk::AbstractTableModel::*)()>(&nk::AbstractTableModel::on_data_changed));
    require_symbol(static_cast<nk::Signal<>& (nk::AbstractTableModel::*)()>(
        &nk::AbstractTableModel::on_model_reset));
    require_symbol(static_cast<bool (nk::TreeIndex::*)() const>(&nk::TreeIndex::is_valid));
    require_symbol(static_cast<std::size_t (nk::AbstractTreeModel::*)(const nk::TreeIndex&) const>(
        &nk::AbstractTreeModel::children_count));
    require_symbol(static_cast<nk::TreeIndex (nk::AbstractTreeModel::*)(
                       const nk::TreeIndex&, std::size_t) const>(&nk::AbstractTreeModel::child));
    require_symbol(
        static_cast<nk::TreeIndex (nk::AbstractTreeModel::*)(const nk::TreeIndex&) const>(
            &nk::AbstractTreeModel::parent));
    require_symbol(static_cast<std::size_t (nk::AbstractTreeModel::*)(const nk::TreeIndex&) const>(
        &nk::AbstractTreeModel::row_of));
    require_symbol(static_cast<std::any (nk::AbstractTreeModel::*)(const nk::TreeIndex&) const>(
        &nk::AbstractTreeModel::data));
    require_symbol(static_cast<std::string (nk::AbstractTreeModel::*)(const nk::TreeIndex&) const>(
        &nk::AbstractTreeModel::display_text));
    require_symbol(
        static_cast<nk::Signal<nk::TreeIndex, std::size_t, std::size_t>& (
            nk::AbstractTreeModel::*)()>(&nk::AbstractTreeModel::on_nodes_about_to_insert));
    require_symbol(static_cast<nk::Signal<nk::TreeIndex, std::size_t, std::size_t>& (
                       nk::AbstractTreeModel::*)()>(&nk::AbstractTreeModel::on_nodes_inserted));
    require_symbol(
        static_cast<nk::Signal<nk::TreeIndex, std::size_t, std::size_t>& (
            nk::AbstractTreeModel::*)()>(&nk::AbstractTreeModel::on_nodes_about_to_remove));
    require_symbol(static_cast<nk::Signal<nk::TreeIndex, std::size_t, std::size_t>& (
                       nk::AbstractTreeModel::*)()>(&nk::AbstractTreeModel::on_nodes_removed));
    require_symbol(static_cast<nk::Signal<nk::TreeIndex, std::size_t, std::size_t>& (
                       nk::AbstractTreeModel::*)()>(&nk::AbstractTreeModel::on_data_changed));
    require_symbol(static_cast<nk::Signal<>& (nk::AbstractTreeModel::*)()>(
        &nk::AbstractTreeModel::on_model_reset));
    require_symbol(static_cast<const nk::Property<int>& (nk::StateStore<int, int>::*)() const>(
        &nk::StateStore<int, int>::state));
    require_symbol(static_cast<nk::Property<int>& (nk::StateStore<int, int>::*)()>(
        &nk::StateStore<int, int>::state));
    require_symbol(
        static_cast<void (nk::StateStore<int, int>::*)(int)>(&nk::StateStore<int, int>::dispatch));
    require_symbol(&nk::DataTable::create);
    require_symbol(static_cast<void (nk::DataTable::*)(std::shared_ptr<nk::AbstractListModel>)>(
        &nk::DataTable::set_model));
    require_symbol(
        static_cast<nk::AbstractListModel* (nk::DataTable::*)() const>(&nk::DataTable::model));
    require_symbol(static_cast<void (nk::DataTable::*)(std::shared_ptr<nk::SelectionModel>)>(
        &nk::DataTable::set_selection_model));
    require_symbol(static_cast<nk::SelectionModel* (nk::DataTable::*)() const>(
        &nk::DataTable::selection_model));
    require_symbol(static_cast<void (nk::DataTable::*)(std::vector<nk::DataTableColumn>)>(
        &nk::DataTable::set_columns));
    require_symbol(static_cast<std::span<const nk::DataTableColumn> (nk::DataTable::*)() const>(
        &nk::DataTable::columns));
    require_symbol(
        static_cast<void (nk::DataTable::*)(float)>(&nk::DataTable::set_min_column_width));
    require_symbol(static_cast<float (nk::DataTable::*)() const>(&nk::DataTable::min_column_width));
    require_symbol(static_cast<void (nk::DataTable::*)(float)>(&nk::DataTable::set_row_height));
    require_symbol(static_cast<float (nk::DataTable::*)() const>(&nk::DataTable::row_height));
    require_symbol(static_cast<void (nk::DataTable::*)(float)>(&nk::DataTable::set_header_height));
    require_symbol(static_cast<float (nk::DataTable::*)() const>(&nk::DataTable::header_height));
    require_symbol(static_cast<void (nk::DataTable::*)(std::size_t, nk::DataTableSortDirection)>(
        &nk::DataTable::sort_by_column));
    require_symbol(static_cast<void (nk::DataTable::*)()>(&nk::DataTable::clear_sort));
    require_symbol(static_cast<std::optional<std::size_t> (nk::DataTable::*)() const>(
        &nk::DataTable::sort_column));
    require_symbol(static_cast<nk::DataTableSortDirection (nk::DataTable::*)() const>(
        &nk::DataTable::sort_direction));
    require_symbol(static_cast<nk::Signal<std::size_t>& (nk::DataTable::*)()>(
        &nk::DataTable::on_row_activated));
    require_symbol(&nk::TreeView::create);
    require_symbol(static_cast<void (nk::TreeView::*)(std::shared_ptr<nk::TreeModel>)>(
        &nk::TreeView::set_model));
    require_symbol(static_cast<nk::TreeModel* (nk::TreeView::*)() const>(&nk::TreeView::model));
    require_symbol(static_cast<void (nk::TreeView::*)(std::shared_ptr<nk::SelectionModel>)>(
        &nk::TreeView::set_selection_model));
    require_symbol(
        static_cast<nk::SelectionModel* (nk::TreeView::*)() const>(&nk::TreeView::selection_model));
    require_symbol(static_cast<void (nk::TreeView::*)(float)>(&nk::TreeView::set_row_height));
    require_symbol(static_cast<float (nk::TreeView::*)() const>(&nk::TreeView::row_height));
    require_symbol(static_cast<void (nk::TreeView::*)(float)>(&nk::TreeView::set_indent_width));
    require_symbol(static_cast<float (nk::TreeView::*)() const>(&nk::TreeView::indent_width));
    require_symbol(static_cast<nk::Signal<nk::TreeNodeId>& (nk::TreeView::*)()>(
        &nk::TreeView::on_node_activated));
    require_symbol(&nk::GridView::create);
    require_symbol(static_cast<void (nk::GridView::*)(std::shared_ptr<nk::AbstractListModel>)>(
        &nk::GridView::set_model));
    require_symbol(
        static_cast<nk::AbstractListModel* (nk::GridView::*)() const>(&nk::GridView::model));
    require_symbol(static_cast<void (nk::GridView::*)(std::shared_ptr<nk::SelectionModel>)>(
        &nk::GridView::set_selection_model));
    require_symbol(
        static_cast<nk::SelectionModel* (nk::GridView::*)() const>(&nk::GridView::selection_model));
    require_symbol(static_cast<void (nk::GridView::*)(float)>(&nk::GridView::set_cell_width));
    require_symbol(static_cast<float (nk::GridView::*)() const>(&nk::GridView::cell_width));
    require_symbol(static_cast<void (nk::GridView::*)(float)>(&nk::GridView::set_cell_height));
    require_symbol(static_cast<float (nk::GridView::*)() const>(&nk::GridView::cell_height));
    require_symbol(static_cast<void (nk::GridView::*)(float)>(&nk::GridView::set_gap));
    require_symbol(static_cast<float (nk::GridView::*)() const>(&nk::GridView::gap));
    require_symbol(static_cast<nk::Signal<std::size_t>& (nk::GridView::*)()>(
        &nk::GridView::on_item_activated));
    require_symbol(&nk::CommandPalette::create);
    require_symbol(
        static_cast<void (nk::CommandPalette::*)(std::vector<nk::CommandPaletteCommand>)>(
            &nk::CommandPalette::set_commands));
    require_symbol(
        static_cast<std::span<const nk::CommandPaletteCommand> (nk::CommandPalette::*)() const>(
            &nk::CommandPalette::commands));
    require_symbol(
        static_cast<void (nk::CommandPalette::*)(std::string)>(&nk::CommandPalette::set_query));
    require_symbol(
        static_cast<std::string_view (nk::CommandPalette::*)() const>(&nk::CommandPalette::query));
    require_symbol(static_cast<void (nk::CommandPalette::*)()>(&nk::CommandPalette::clear_query));
    require_symbol(static_cast<std::optional<std::size_t> (nk::CommandPalette::*)() const>(
        &nk::CommandPalette::current_command));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::CommandPalette::*)()>(
        &nk::CommandPalette::on_command_activated));
    require_symbol(static_cast<nk::Signal<>& (nk::CommandPalette::*)()>(
        &nk::CommandPalette::on_dismiss_requested));
    require_symbol(
        static_cast<std::optional<nk::WidgetTextInputState> (nk::CommandPalette::*)() const>(
            &nk::CommandPalette::text_input_state));
    require_symbol(static_cast<int (nk::Application::*)()>(&nk::Application::run));
    require_symbol(static_cast<void (nk::Application::*)(int)>(&nk::Application::quit));
    require_symbol(
        static_cast<nk::EventLoop& (nk::Application::*)()>(&nk::Application::event_loop));
    require_symbol(
        static_cast<std::string_view (nk::Application::*)() const>(&nk::Application::app_id));
    require_symbol(
        static_cast<std::string_view (nk::Application::*)() const>(&nk::Application::app_name));
    require_symbol(static_cast<const nk::SystemPreferences& (nk::Application::*)() const>(
        &nk::Application::system_preferences));
    require_symbol(
        static_cast<void (nk::Application::*)()>(&nk::Application::refresh_system_preferences));
    require_symbol(static_cast<const nk::ThemeSelection& (nk::Application::*)() const>(
        &nk::Application::theme_selection));
    require_symbol(static_cast<void (nk::Application::*)(nk::ThemeSelection)>(
        &nk::Application::set_theme_selection));
    require_symbol(static_cast<void (nk::Application::*)(bool)>(
        &nk::Application::set_system_preferences_observation_enabled));
    require_symbol(static_cast<bool (nk::Application::*)() const>(
        &nk::Application::is_system_preferences_observation_enabled));
    require_symbol(static_cast<void (nk::Application::*)(std::chrono::milliseconds)>(
        &nk::Application::set_system_preferences_observation_interval));
    require_symbol(static_cast<std::chrono::milliseconds (nk::Application::*)() const>(
        &nk::Application::system_preferences_observation_interval));
    require_symbol(&nk::Application::instance);
    require_symbol(
        static_cast<bool (nk::Application::*)() const>(&nk::Application::has_platform_backend));
    require_symbol(static_cast<nk::PlatformBackend& (nk::Application::*)()>(
        &nk::Application::platform_backend));
    require_symbol(static_cast<bool (nk::Application::*)() const>(
        &nk::Application::supports_open_file_dialog));
    require_symbol(static_cast<void (nk::Application::*)(std::string_view,
                                                         const std::vector<std::string>&,
                                                         nk::Application::OpenFileDialogCallback)>(
        &nk::Application::open_file_dialog_async));
    require_symbol(static_cast<bool (nk::Application::*)() const>(
        &nk::Application::supports_save_file_dialog));
    require_symbol(static_cast<void (nk::Application::*)(nk::SaveFileDialogOptions,
                                                         nk::Application::SaveFileDialogCallback)>(
        &nk::Application::save_file_dialog_async));
    require_symbol(
        static_cast<bool (nk::Application::*)() const>(&nk::Application::supports_clipboard_text));
    require_symbol(
        static_cast<std::string (nk::Application::*)() const>(&nk::Application::clipboard_text));
    require_symbol(static_cast<void (nk::Application::*)(std::function<void(std::string)>, bool)>(
        &nk::Application::read_clipboard_text_async));
    require_symbol(
        static_cast<void (nk::Application::*)(std::string)>(&nk::Application::set_clipboard_text));
    require_symbol(static_cast<bool (nk::Application::*)() const>(
        &nk::Application::supports_primary_selection_text));
    require_symbol(static_cast<std::string (nk::Application::*)() const>(
        &nk::Application::primary_selection_text));
    require_symbol(static_cast<void (nk::Application::*)(std::string)>(
        &nk::Application::set_primary_selection_text));
    require_symbol(
        static_cast<bool (nk::Application::*)() const>(&nk::Application::supports_native_app_menu));
    require_symbol(static_cast<void (nk::Application::*)(std::vector<nk::NativeMenu>)>(
        &nk::Application::set_native_app_menu));
    require_symbol(static_cast<nk::Signal<const nk::SystemPreferences&>& (nk::Application::*)()>(
        &nk::Application::on_system_preferences_changed));
    require_symbol(static_cast<nk::Signal<const nk::ThemeSelection&>& (nk::Application::*)()>(
        &nk::Application::on_theme_selection_changed));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::Application::*)()>(
        &nk::Application::on_native_app_menu_action));
    require_symbol(&nk::NativeMenuItem::native_role);
    require_symbol(&nk::NativeSurface::set_native_toolbar_blocked);
    require_symbol(&nk::NativeSurface::text_input_state_changed);
    require_symbol(
        static_cast<nk::DragPayload (*)(std::string, std::string)>(&nk::DragPayload::from_text));
    require_symbol(static_cast<nk::DragPayload (*)(std::vector<std::filesystem::path>)>(
        &nk::DragPayload::from_files));
    require_symbol(static_cast<nk::DragPayload (*)(std::string, std::any)>(
        &nk::DragPayload::from_application_data));
    require_symbol(static_cast<bool (nk::DragPayload::*)() const>(&nk::DragPayload::has_text));
    require_symbol(static_cast<bool (nk::DragPayload::*)() const>(&nk::DragPayload::has_files));
    require_symbol(
        static_cast<bool (nk::DragPayload::*)() const>(&nk::DragPayload::has_application_data));
    require_symbol(
        static_cast<void (nk::DragDropEvent::*)(nk::DragOperation)>(&nk::DragDropEvent::accept));
    require_symbol(static_cast<void (nk::DragDropEvent::*)()>(&nk::DragDropEvent::reject));
    require_symbol(
        static_cast<bool (nk::DragDropEvent::*)() const>(&nk::DragDropEvent::is_accepted));
    require_symbol(static_cast<void (nk::NativeSurface::*)()>(&nk::NativeSurface::show));
    require_symbol(static_cast<void (nk::NativeSurface::*)()>(&nk::NativeSurface::hide));
    require_symbol(
        static_cast<void (nk::NativeSurface::*)(std::string_view)>(&nk::NativeSurface::set_title));
    require_symbol(static_cast<void (nk::NativeSurface::*)(int, int)>(&nk::NativeSurface::resize));
    require_symbol(static_cast<nk::Size (nk::NativeSurface::*)() const>(&nk::NativeSurface::size));
    require_symbol(
        static_cast<float (nk::NativeSurface::*)() const>(&nk::NativeSurface::scale_factor));
    require_symbol(
        static_cast<void (nk::NativeSurface::*)(
            const uint8_t*, int, int, std::span<const nk::Rect>)>(&nk::NativeSurface::present));
    require_symbol(
        static_cast<void (nk::NativeSurface::*)(bool)>(&nk::NativeSurface::set_fullscreen));
    require_symbol(
        static_cast<bool (nk::NativeSurface::*)() const>(&nk::NativeSurface::is_fullscreen));
    require_symbol(static_cast<void (nk::NativeSurface::*)()>(&nk::NativeSurface::minimize));
    require_symbol(static_cast<void (nk::NativeSurface::*)()>(&nk::NativeSurface::toggle_maximize));
    require_symbol(
        static_cast<bool (nk::NativeSurface::*)() const>(&nk::NativeSurface::is_maximized));
    require_symbol(static_cast<bool (nk::NativeSurface::*)() const>(
        &nk::NativeSurface::uses_client_side_decorations));
    require_symbol(static_cast<bool (nk::NativeSurface::*)(std::uint32_t)>(
        &nk::NativeSurface::begin_system_move));
    require_symbol(static_cast<nk::NativeWindowHandle (nk::NativeSurface::*)() const>(
        &nk::NativeSurface::native_handle));
    require_symbol(static_cast<void (nk::NativeSurface::*)(nk::CursorShape)>(
        &nk::NativeSurface::set_cursor_shape));
    require_symbol(
        static_cast<nk::Result<void> (nk::PlatformBackend::*)()>(&nk::PlatformBackend::initialize));
    require_symbol(static_cast<void (nk::PlatformBackend::*)()>(&nk::PlatformBackend::shutdown));
    require_symbol(
        static_cast<std::unique_ptr<nk::NativeSurface> (nk::PlatformBackend::*)(
            const nk::WindowConfig&, nk::Window&)>(&nk::PlatformBackend::create_surface));
    require_symbol(static_cast<int (nk::PlatformBackend::*)(nk::EventLoop&)>(
        &nk::PlatformBackend::run_event_loop));
    require_symbol(
        static_cast<void (nk::PlatformBackend::*)()>(&nk::PlatformBackend::wake_event_loop));
    require_symbol(
        static_cast<void (nk::PlatformBackend::*)(int)>(&nk::PlatformBackend::request_quit));
    require_symbol(
        static_cast<void (nk::PlatformBackend::*)(std::string_view,
                                                  const std::vector<std::string>&,
                                                  nk::PlatformBackend::OpenFileDialogCallback)>(
            &nk::PlatformBackend::show_open_file_dialog_async));
    require_symbol(static_cast<bool (nk::PlatformBackend::*)() const>(
        &nk::PlatformBackend::supports_save_file_dialog));
    require_symbol(static_cast<void (nk::PlatformBackend::*)(
                       nk::SaveFileDialogOptions, nk::PlatformBackend::SaveFileDialogCallback)>(
        &nk::PlatformBackend::show_save_file_dialog_async));
    require_symbol(static_cast<nk::SystemPreferences (nk::PlatformBackend::*)() const>(
        &nk::PlatformBackend::system_preferences));
    require_symbol(&nk::PlatformBackend::create);
    require_symbol(static_cast<std::string_view (*)(nk::PlatformFamily)>(&nk::to_string));
    require_symbol(static_cast<std::string_view (*)(nk::DesktopEnvironment)>(&nk::to_string));
    require_symbol(static_cast<void (nk::Window::*)(std::string_view)>(&nk::Window::set_title));
    require_symbol(static_cast<std::string_view (nk::Window::*)() const>(&nk::Window::title));
    require_symbol(static_cast<void (nk::Window::*)(int, int)>(&nk::Window::resize));
    require_symbol(static_cast<nk::Size (nk::Window::*)() const>(&nk::Window::size));
    require_symbol(static_cast<float (nk::Window::*)() const>(&nk::Window::scale_factor));
    require_symbol(static_cast<nk::Size (nk::Window::*)() const>(&nk::Window::framebuffer_size));
    require_symbol(
        static_cast<void (nk::Window::*)(std::shared_ptr<nk::Widget>)>(&nk::Window::set_child));
    require_symbol(static_cast<nk::Widget* (nk::Window::*)() const>(&nk::Window::child));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::present));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::hide));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::close));
    require_symbol(static_cast<bool (nk::Window::*)() const>(&nk::Window::is_visible));
    require_symbol(static_cast<void (nk::Window::*)(bool)>(&nk::Window::set_fullscreen));
    require_symbol(static_cast<bool (nk::Window::*)() const>(&nk::Window::is_fullscreen));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::minimize));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::toggle_maximize));
    require_symbol(static_cast<bool (nk::Window::*)() const>(&nk::Window::is_resizable));
    require_symbol(static_cast<bool (nk::Window::*)() const>(&nk::Window::is_maximized));
    require_symbol(
        static_cast<bool (nk::Window::*)() const>(&nk::Window::uses_client_side_decorations));
    require_symbol(
        static_cast<void (nk::Window::*)(nk::TitlebarStyle)>(&nk::Window::set_titlebar_style));
    require_symbol(
        static_cast<nk::TitlebarStyle (nk::Window::*)() const>(&nk::Window::titlebar_style));
    require_symbol(&nk::parse_desktop_palette_css);
    require_symbol(&nk::load_desktop_palette);
    require_symbol(static_cast<void (nk::TextShaper::*)(std::string_view, bool)>(
        &nk::TextShaper::set_system_default_family));
    require_symbol(static_cast<void (nk::TextShaper::*)(std::string_view)>(
        &nk::TextShaper::set_system_document_family));
    require_symbol(&nk::Headerbar::create);
    require_symbol(static_cast<std::string_view (nk::Headerbar::*)() const>(&nk::Headerbar::title));
    require_symbol(static_cast<void (nk::Headerbar::*)(std::string)>(&nk::Headerbar::set_title));
    require_symbol(static_cast<void (nk::Headerbar::*)(std::shared_ptr<nk::Widget>)>(
        &nk::Headerbar::set_title_widget));
    require_symbol(
        static_cast<nk::Widget* (nk::Headerbar::*)() const>(&nk::Headerbar::title_widget));
    require_symbol(static_cast<void (nk::Headerbar::*)(std::shared_ptr<nk::Widget>)>(
        &nk::Headerbar::add_leading));
    require_symbol(static_cast<void (nk::Headerbar::*)(std::shared_ptr<nk::Widget>)>(
        &nk::Headerbar::add_trailing));
    require_symbol(
        static_cast<void (nk::Headerbar::*)(bool)>(&nk::Headerbar::set_window_controls_enabled));
    require_symbol(static_cast<std::string_view (nk::Headerbar::*)() const>(
        &nk::Headerbar::decoration_layout));
    require_symbol(
        static_cast<void (nk::Headerbar::*)(std::string)>(&nk::Headerbar::set_decoration_layout));
    require_symbol(static_cast<nk::HeaderbarCenteringPolicy (nk::Headerbar::*)() const>(
        &nk::Headerbar::centering_policy));
    require_symbol(static_cast<void (nk::Headerbar::*)(nk::HeaderbarCenteringPolicy)>(
        &nk::Headerbar::set_centering_policy));
    require_symbol(static_cast<bool (nk::Headerbar::*)() const>(&nk::Headerbar::shows_back_button));
    require_symbol(
        static_cast<void (nk::Headerbar::*)(bool)>(&nk::Headerbar::set_show_back_button));
    require_symbol(
        static_cast<nk::Signal<>& (nk::Headerbar::*)()>(&nk::Headerbar::on_back_requested));
    require_symbol(static_cast<bool (nk::Headerbar::*)(nk::Point) const>(&nk::Headerbar::hit_test));
    require_symbol(static_cast<std::vector<nk::Rect> (nk::Headerbar::*)() const>(
        &nk::Headerbar::damage_regions));
    require_symbol(&nk::Clamp::create);
    require_symbol(&nk::Clamp::set_child);
    require_symbol(&nk::Clamp::child);
    require_symbol(&nk::Clamp::orientation);
    require_symbol(&nk::Clamp::maximum_size);
    require_symbol(&nk::Clamp::set_maximum_size);
    require_symbol(&nk::Clamp::tightening_threshold);
    require_symbol(&nk::Clamp::set_tightening_threshold);
    require_symbol(&nk::Clamp::scales_with_text);
    require_symbol(&nk::Clamp::set_scales_with_text);
    require_symbol(&nk::NavigationSplitView::create);
    require_symbol(&nk::NavigationSplitView::set_sidebar);
    require_symbol(&nk::NavigationSplitView::sidebar);
    require_symbol(&nk::NavigationSplitView::set_content);
    require_symbol(&nk::NavigationSplitView::content);
    require_symbol(&nk::NavigationSplitView::is_collapsed);
    require_symbol(&nk::NavigationSplitView::set_collapsed);
    require_symbol(&nk::NavigationSplitView::shows_content);
    require_symbol(&nk::NavigationSplitView::set_show_content);
    require_symbol(&nk::NavigationSplitView::shows_sidebar);
    require_symbol(&nk::NavigationSplitView::set_show_sidebar);
    require_symbol(&nk::NavigationSplitView::sidebar_width_fraction);
    require_symbol(&nk::NavigationSplitView::set_sidebar_width_fraction);
    require_symbol(&nk::NavigationSplitView::set_min_sidebar_width);
    require_symbol(&nk::NavigationSplitView::set_max_sidebar_width);
    require_symbol(&nk::NavigationSplitView::on_collapsed_changed);
    require_symbol(&nk::NavigationSplitView::on_show_content_changed);
    require_symbol(&nk::NavigationSplitView::on_show_sidebar_changed);
    require_symbol(static_cast<void (nk::NavigationSplitView::*)(nk::Headerbar&)>(
        &nk::NavigationSplitView::bind_headerbar));
    require_symbol(&nk::NavigationSplitView::unbind_headerbar);
    require_symbol(&nk::NavigationStack::create);
    require_symbol(
        static_cast<void (nk::NavigationStack::*)(std::shared_ptr<nk::Widget>, std::string)>(
            &nk::NavigationStack::set_root));
    require_symbol(
        static_cast<void (nk::NavigationStack::*)(std::shared_ptr<nk::Widget>, std::string)>(
            &nk::NavigationStack::push));
    require_symbol(&nk::NavigationStack::pop);
    require_symbol(
        static_cast<void (nk::NavigationStack::*)(std::size_t)>(&nk::NavigationStack::pop_to));
    require_symbol(
        static_cast<std::size_t (nk::NavigationStack::*)() const>(&nk::NavigationStack::depth));
    require_symbol(static_cast<std::string_view (nk::NavigationStack::*)() const>(
        &nk::NavigationStack::title));
    require_symbol(
        static_cast<nk::Widget* (nk::NavigationStack::*)() const>(&nk::NavigationStack::current));
    require_symbol(static_cast<void (nk::NavigationStack::*)(nk::Headerbar&)>(
        &nk::NavigationStack::bind_headerbar));
    require_symbol(&nk::NavigationStack::unbind_headerbar);
    require_symbol(static_cast<nk::Signal<std::size_t>& (nk::NavigationStack::*)()>(
        &nk::NavigationStack::on_depth_changed));
    require_symbol(&nk::OverlaySplitView::create);
    require_symbol(&nk::OverlaySplitView::set_sidebar);
    require_symbol(&nk::OverlaySplitView::sidebar);
    require_symbol(&nk::OverlaySplitView::set_content);
    require_symbol(&nk::OverlaySplitView::content);
    require_symbol(&nk::OverlaySplitView::is_collapsed);
    require_symbol(&nk::OverlaySplitView::set_collapsed);
    require_symbol(&nk::OverlaySplitView::shows_sidebar);
    require_symbol(&nk::OverlaySplitView::set_show_sidebar);
    require_symbol(&nk::OverlaySplitView::sidebar_width);
    require_symbol(&nk::OverlaySplitView::set_sidebar_width);
    require_symbol(&nk::OverlaySplitView::on_collapsed_changed);
    require_symbol(&nk::OverlaySplitView::on_show_sidebar_changed);
    require_symbol(&nk::Toolbar::create);
    require_symbol(
        static_cast<void (nk::Toolbar::*)(std::shared_ptr<nk::Widget>)>(&nk::Toolbar::add_item));
    require_symbol(&nk::Toolbar::add_separator);
    require_symbol(&nk::Toolbar::clear_items);
    require_symbol(static_cast<nk::SizeRequest (nk::Toolbar::*)(const nk::Constraints&) const>(
        &nk::Toolbar::measure));
    require_symbol(static_cast<bool (nk::Toolbar::*)(const nk::MouseEvent&)>(
        &nk::Toolbar::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::Toolbar::*)(const nk::KeyEvent&)>(&nk::Toolbar::handle_key_event));
    require_symbol(static_cast<bool (nk::Toolbar::*)(nk::Point) const>(&nk::Toolbar::hit_test));
    require_symbol(&nk::ToolbarView::create);
    require_symbol(&nk::ToolbarView::set_content);
    require_symbol(&nk::ToolbarView::content);
    require_symbol(&nk::ToolbarView::add_top_bar);
    require_symbol(&nk::ToolbarView::add_bottom_bar);
    require_symbol(&nk::ToolbarView::remove);
    require_symbol(&nk::ToolbarView::top_bars);
    require_symbol(&nk::ToolbarView::bottom_bars);
    require_symbol(&nk::ToolbarView::top_bar_style);
    require_symbol(&nk::ToolbarView::set_top_bar_style);
    require_symbol(&nk::ToolbarView::bottom_bar_style);
    require_symbol(&nk::ToolbarView::set_bottom_bar_style);
    require_symbol(&nk::ToolbarView::reveals_top_bars);
    require_symbol(&nk::ToolbarView::set_reveal_top_bars);
    require_symbol(&nk::ToolbarView::reveals_bottom_bars);
    require_symbol(&nk::ToolbarView::set_reveal_bottom_bars);
    require_symbol(&nk::ToolbarView::extends_content_to_top_edge);
    require_symbol(&nk::ToolbarView::set_extend_content_to_top_edge);
    require_symbol(&nk::ToolbarView::extends_content_to_bottom_edge);
    require_symbol(&nk::ToolbarView::set_extend_content_to_bottom_edge);
    require_symbol(&nk::ToolbarView::top_bar_height);
    require_symbol(&nk::ToolbarView::bottom_bar_height);
    require_symbol(&nk::PreferencesRow::create);
    require_symbol(&nk::PreferencesRow::title);
    require_symbol(&nk::PreferencesRow::set_title);
    require_symbol(&nk::PreferencesRow::subtitle);
    require_symbol(&nk::PreferencesRow::set_subtitle);
    require_symbol(&nk::PreferencesRow::set_suffix);
    require_symbol(&nk::PreferencesRow::suffix);
    require_symbol(&nk::PreferencesRow::is_activatable);
    require_symbol(&nk::PreferencesRow::set_activatable);
    require_symbol(&nk::PreferencesRow::on_activated);
    require_symbol(&nk::ActionRow::create);
    require_symbol(&nk::Expander::create);
    require_symbol(static_cast<std::string_view (nk::Expander::*)() const>(&nk::Expander::title));
    require_symbol(static_cast<void (nk::Expander::*)(std::string)>(&nk::Expander::set_title));
    require_symbol(
        static_cast<std::string_view (nk::Expander::*)() const>(&nk::Expander::subtitle));
    require_symbol(static_cast<void (nk::Expander::*)(std::string)>(&nk::Expander::set_subtitle));
    require_symbol(static_cast<void (nk::Expander::*)(std::shared_ptr<nk::Widget>)>(
        &nk::Expander::set_suffix));
    require_symbol(static_cast<nk::Widget* (nk::Expander::*)() const>(&nk::Expander::suffix));
    require_symbol(static_cast<bool (nk::Expander::*)() const>(&nk::Expander::is_expanded));
    require_symbol(static_cast<void (nk::Expander::*)(bool)>(&nk::Expander::set_expanded));
    require_symbol(
        static_cast<void (nk::Expander::*)(std::shared_ptr<nk::Widget>)>(&nk::Expander::set_child));
    require_symbol(
        static_cast<nk::Signal<bool>& (nk::Expander::*)()>(&nk::Expander::on_expanded_changed));
    require_symbol(&nk::ExpanderRow::create);
    require_symbol(static_cast<bool (nk::ExpanderRow::*)() const>(&nk::ExpanderRow::is_expanded));
    require_symbol(static_cast<void (nk::ExpanderRow::*)(bool)>(&nk::ExpanderRow::set_expanded));
    require_symbol(static_cast<void (nk::ExpanderRow::*)(std::shared_ptr<nk::Widget>)>(
        &nk::ExpanderRow::set_child));
    require_symbol(static_cast<nk::Widget* (nk::ExpanderRow::*)() const>(&nk::ExpanderRow::child));
    require_symbol(static_cast<nk::Signal<bool>& (nk::ExpanderRow::*)()>(
        &nk::ExpanderRow::on_expanded_changed));
    require_symbol(&nk::PasswordRow::create);
    require_symbol(
        static_cast<std::string_view (nk::PasswordRow::*)() const>(&nk::PasswordRow::text));
    require_symbol(static_cast<void (nk::PasswordRow::*)(std::string)>(&nk::PasswordRow::set_text));
    require_symbol(
        static_cast<void (nk::PasswordRow::*)(std::string)>(&nk::PasswordRow::set_placeholder));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::PasswordRow::*)()>(
        &nk::PasswordRow::on_text_changed));
    require_symbol(&nk::SpinRow::create);
    require_symbol(static_cast<double (nk::SpinRow::*)() const>(&nk::SpinRow::value));
    require_symbol(static_cast<void (nk::SpinRow::*)(double)>(&nk::SpinRow::set_value));
    require_symbol(static_cast<void (nk::SpinRow::*)(double, double)>(&nk::SpinRow::set_range));
    require_symbol(static_cast<void (nk::SpinRow::*)(double)>(&nk::SpinRow::set_step));
    require_symbol(static_cast<void (nk::SpinRow::*)(int)>(&nk::SpinRow::set_precision));
    require_symbol(
        static_cast<nk::Signal<double>& (nk::SpinRow::*)()>(&nk::SpinRow::on_value_changed));
    require_symbol(&nk::PreferencesGroup::create);
    require_symbol(&nk::PreferencesGroup::title);
    require_symbol(&nk::PreferencesGroup::set_title);
    require_symbol(&nk::PreferencesGroup::add);
    require_symbol(&nk::PreferencesGroup::remove);
    require_symbol(&nk::PreferencesGroup::rows);
    require_symbol(&nk::PreferencesPage::create);
    require_symbol(&nk::PreferencesPage::title);
    require_symbol(&nk::PreferencesPage::set_title);
    require_symbol(&nk::PreferencesPage::description);
    require_symbol(&nk::PreferencesPage::set_description);
    require_symbol(&nk::PreferencesPage::add);
    require_symbol(&nk::PreferencesPage::remove);
    require_symbol(&nk::PreferencesPage::groups);
    require_symbol(&nk::Avatar::create);
    require_symbol(static_cast<std::string_view (nk::Avatar::*)() const>(&nk::Avatar::initials));
    require_symbol(static_cast<void (nk::Avatar::*)(std::string)>(&nk::Avatar::set_initials));
    require_symbol(
        static_cast<void (nk::Avatar::*)(const std::uint32_t*, int, int)>(&nk::Avatar::set_image));
    require_symbol(&nk::Avatar::clear_image);
    require_symbol(static_cast<void (nk::Avatar::*)(nk::AvatarStatus)>(&nk::Avatar::set_status));
    require_symbol(static_cast<nk::AvatarStatus (nk::Avatar::*)() const>(&nk::Avatar::status));
    require_symbol(static_cast<float (nk::Avatar::*)() const>(&nk::Avatar::diameter));
    require_symbol(static_cast<void (nk::Avatar::*)(float)>(&nk::Avatar::set_diameter));
    require_symbol(static_cast<std::shared_ptr<nk::Badge> (*)(std::string)>(&nk::Badge::create));
    require_symbol(static_cast<std::shared_ptr<nk::Badge> (*)(int)>(&nk::Badge::create));
    require_symbol(static_cast<std::string_view (nk::Badge::*)() const>(&nk::Badge::text));
    require_symbol(static_cast<void (nk::Badge::*)(std::string)>(&nk::Badge::set_text));
    require_symbol(static_cast<void (nk::Badge::*)(int)>(&nk::Badge::set_count));
    require_symbol(static_cast<int (nk::Badge::*)() const>(&nk::Badge::count));
    require_symbol(static_cast<void (nk::Badge::*)(int)>(&nk::Badge::set_count_cap));
    require_symbol(static_cast<int (nk::Badge::*)() const>(&nk::Badge::count_cap));
    require_symbol(static_cast<void (nk::Badge::*)(bool)>(&nk::Badge::set_dot));
    require_symbol(static_cast<bool (nk::Badge::*)() const>(&nk::Badge::is_dot));
    require_symbol(static_cast<void (nk::Badge::*)(bool)>(&nk::Badge::set_conveys_status));
    require_symbol(static_cast<bool (nk::Badge::*)() const>(&nk::Badge::conveys_status));
    require_symbol(&nk::Banner::create);
    require_symbol(&nk::Banner::title);
    require_symbol(&nk::Banner::set_title);
    require_symbol(&nk::Banner::button_label);
    require_symbol(&nk::Banner::set_button_label);
    require_symbol(&nk::Banner::is_revealed);
    require_symbol(&nk::Banner::set_revealed);
    require_symbol(&nk::Banner::on_button_clicked);
    require_symbol(&nk::Revealer::create);
    require_symbol(
        static_cast<void (nk::Revealer::*)(std::shared_ptr<nk::Widget>)>(&nk::Revealer::set_child));
    require_symbol(static_cast<nk::Widget* (nk::Revealer::*)() const>(&nk::Revealer::child));
    require_symbol(static_cast<bool (nk::Revealer::*)() const>(&nk::Revealer::is_revealed));
    require_symbol(static_cast<void (nk::Revealer::*)(bool)>(&nk::Revealer::set_revealed));
    require_symbol(static_cast<float (nk::Revealer::*)() const>(&nk::Revealer::reveal_fraction));
    require_symbol(static_cast<nk::Signal<>& (nk::Revealer::*)()>(&nk::Revealer::on_settled));
    require_symbol(&nk::StatusPage::create);
    require_symbol(&nk::StatusPage::title);
    require_symbol(&nk::StatusPage::set_title);
    require_symbol(&nk::StatusPage::description);
    require_symbol(&nk::StatusPage::set_description);
    require_symbol(&nk::StatusPage::set_icon);
    require_symbol(&nk::StatusPage::icon);
    require_symbol(&nk::StatusPage::set_action);
    require_symbol(&nk::StatusPage::action);
    require_symbol(static_cast<void (nk::StatusPage::*)(std::shared_ptr<nk::Widget>)>(
        &nk::StatusPage::set_content));
    require_symbol(static_cast<nk::Widget* (nk::StatusPage::*)() const>(&nk::StatusPage::content));
    require_symbol(&nk::ToastOverlay::create);
    require_symbol(&nk::ToastOverlay::set_child);
    require_symbol(&nk::ToastOverlay::child);
    require_symbol(&nk::ToastOverlay::add_toast);
    require_symbol(&nk::ToastOverlay::dismiss_current);
    require_symbol(&nk::ToastOverlay::dismiss_all);
    require_symbol(&nk::ToastOverlay::toast_count);
    require_symbol(&nk::ToastOverlay::current_toast);
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::ToastOverlay::*)()>(
        &nk::ToastOverlay::on_action));
    require_symbol(static_cast<bool (nk::ToastOverlay::*)(const nk::KeyEvent&)>(
        &nk::ToastOverlay::handle_key_event));
    require_symbol(&nk::ToastOverlay::on_dismissed);
    require_symbol(static_cast<void (nk::Window::*)(nk::NativeToolbarConfig)>(
        &nk::Window::set_native_toolbar));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::clear_native_toolbar));
    require_symbol(static_cast<bool (nk::Window::*)() const>(&nk::Window::has_native_toolbar));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::request_frame));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::invalidate_layout));
    require_symbol(static_cast<void (nk::Window::*)(const nk::MouseEvent&)>(
        &nk::Window::dispatch_mouse_event));
    require_symbol(
        static_cast<void (nk::Window::*)(const nk::KeyEvent&)>(&nk::Window::dispatch_key_event));
    require_symbol(static_cast<void (nk::Window::*)(const nk::TextInputEvent&)>(
        &nk::Window::dispatch_text_input_event));
    require_symbol(static_cast<void (nk::Window::*)(const nk::WindowEvent&)>(
        &nk::Window::dispatch_window_event));
    require_symbol(static_cast<nk::DragOperation (nk::Window::*)(nk::DragDropEvent)>(
        &nk::Window::dispatch_drag_drop_event));
    require_symbol(static_cast<void (nk::Window::*)(nk::DragPayload, nk::DragOperation)>(
        &nk::Window::start_drag));
    require_symbol(static_cast<void (nk::Window::*)()>(&nk::Window::cancel_drag));
    require_symbol(static_cast<bool (nk::Window::*)() const>(&nk::Window::is_drag_active));
    require_symbol(
        static_cast<nk::NativeSurface* (nk::Window::*)() const>(&nk::Window::native_surface));
    require_symbol(
        static_cast<nk::RendererBackend (nk::Window::*)() const>(&nk::Window::renderer_backend));
    require_symbol(
        static_cast<nk::CursorShape (nk::Window::*)() const>(&nk::Window::current_cursor_shape));
    require_symbol(
        static_cast<bool (nk::Window::*)(nk::KeyCode) const>(&nk::Window::is_key_pressed));
    require_symbol(static_cast<std::optional<nk::Rect> (nk::Window::*)() const>(
        &nk::Window::current_text_input_caret_rect));
    require_symbol(static_cast<std::optional<nk::WindowTextInputState> (nk::Window::*)() const>(
        &nk::Window::current_text_input_state));
    require_symbol(static_cast<void (nk::WindowInspector::*)(nk::DebugOverlayFlags)>(
        &nk::WindowInspector::set_debug_overlay_flags));
    require_symbol(static_cast<nk::DebugOverlayFlags (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_overlay_flags));
    require_symbol(static_cast<void (nk::WindowInspector::*)(nk::DebugInspectorPresentation)>(
        &nk::WindowInspector::set_debug_inspector_presentation));
    require_symbol(static_cast<nk::DebugInspectorPresentation (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_inspector_presentation));
    require_symbol(static_cast<const nk::FrameDiagnostics& (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::last_frame_diagnostics));
    require_symbol(
        static_cast<std::span<const nk::FrameDiagnostics> (nk::WindowInspector::*)() const>(
            &nk::WindowInspector::debug_frame_history));
    require_symbol(static_cast<nk::WidgetDebugNode (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_tree));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_widget_tree));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_widget_tree_json));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_widget_tree_json_file));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_frame_trace_json));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_frame_diagnostics_artifact_json_file));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_frame_trace_json_file));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_debug_bundle));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_support_bundle));
    require_symbol(static_cast<std::vector<nk::TraceEvent> (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_selected_frame_runtime_events));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_selected_frame_summary));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::copy_selected_frame_summary_to_clipboard));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_selected_frame_summary_file));
    require_symbol(static_cast<nk::RenderSnapshotNode (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_selected_frame_render_snapshot));
    require_symbol(static_cast<nk::RenderSnapshotNode (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_selected_render_node));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_selected_frame_render_snapshot));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_selected_frame_render_snapshot_json));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_selected_render_node_details));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::copy_selected_render_node_details_to_clipboard));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_selected_render_node_details_file));
    require_symbol(static_cast<void (nk::WindowInspector::*)(bool)>(
        &nk::WindowInspector::set_debug_picker_enabled));
    require_symbol(static_cast<bool (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_picker_enabled));
    require_symbol(static_cast<nk::Widget* (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_selected_widget));
    require_symbol(static_cast<void (nk::WindowInspector::*)(nk::Widget*)>(
        &nk::WindowInspector::set_debug_selected_widget));
    require_symbol(static_cast<void (nk::WindowInspector::*)(std::string_view)>(
        &nk::WindowInspector::set_debug_widget_filter));
    require_symbol(static_cast<std::string_view (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_widget_filter));
    require_symbol(static_cast<nk::WidgetDebugNode (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_selected_widget_info));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_selected_widget_details));
    require_symbol(static_cast<std::string (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::dump_selected_widget_details_json));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::copy_selected_widget_details_to_clipboard));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_selected_widget_details_file));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_selected_widget_details_json_file));
    require_symbol(static_cast<nk::Result<void> (nk::WindowInspector::*)(std::string_view) const>(
        &nk::WindowInspector::save_debug_screenshot_ppm_file));
    require_symbol(static_cast<void (nk::WindowInspector::*)()>(
        &nk::WindowInspector::sync_debug_selected_render_path));
    require_symbol(static_cast<nk::Widget* (nk::WindowInspector::*)() const>(
        &nk::WindowInspector::debug_selected_render_widget));
    require_symbol(static_cast<void (nk::WindowInspector::*)()>(
        &nk::WindowInspector::sync_debug_selected_widget_from_render_selection));
    require_symbol(static_cast<nk::WindowInspector& (nk::Window::*)()>(&nk::Window::inspector));
    require_symbol(
        static_cast<const nk::WindowInspector& (nk::Window::*)() const>(&nk::Window::inspector));
    require_symbol(static_cast<nk::Signal<>& (nk::Window::*)()>(&nk::Window::on_close_requested));
    require_symbol(static_cast<nk::Signal<int, int>& (nk::Window::*)()>(&nk::Window::on_resize));
    require_symbol(
        static_cast<nk::Signal<float>& (nk::Window::*)()>(&nk::Window::on_scale_factor_changed));
    require_symbol(
        static_cast<nk::Signal<>& (nk::Window::*)()>(&nk::Window::on_window_state_changed));
    require_symbol(
        static_cast<const uint32_t* (nk::ImageNode::*)() const>(&nk::ImageNode::pixel_data));
    require_symbol(static_cast<int (nk::ImageNode::*)() const>(&nk::ImageNode::src_width));
    require_symbol(static_cast<int (nk::ImageNode::*)() const>(&nk::ImageNode::src_height));
    require_symbol(
        static_cast<nk::ScaleMode (nk::ImageNode::*)() const>(&nk::ImageNode::scale_mode));
    require_symbol(static_cast<void (nk::ImageNode::*)(std::optional<uint64_t>)>(
        &nk::ImageNode::set_content_revision));
    require_symbol(static_cast<std::optional<uint64_t> (nk::ImageNode::*)() const>(
        &nk::ImageNode::content_revision));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(
                       nk::Rect, const uint32_t*, int, int, nk::ScaleMode, uint64_t)>(
        &nk::SnapshotContext::add_image));
    require_symbol(
        static_cast<nk::RenderNodeKind (nk::RenderNode::*)() const>(&nk::RenderNode::kind));
    require_symbol(
        static_cast<const nk::Rect& (nk::RenderNode::*)() const>(&nk::RenderNode::bounds));
    require_symbol(static_cast<void (nk::RenderNode::*)(nk::Rect)>(&nk::RenderNode::set_bounds));
    require_symbol(static_cast<void (nk::RenderNode::*)(std::string, std::span<const std::size_t>)>(
        &nk::RenderNode::set_debug_source));
    require_symbol(static_cast<std::string_view (nk::RenderNode::*)() const>(
        &nk::RenderNode::debug_source_label));
    require_symbol(static_cast<std::span<const std::size_t> (nk::RenderNode::*)() const>(
        &nk::RenderNode::debug_source_path));
    require_symbol(static_cast<void (nk::RenderNode::*)(std::unique_ptr<nk::RenderNode>)>(
        &nk::RenderNode::append_child));
    require_symbol(static_cast<const std::vector<std::unique_ptr<nk::RenderNode>>& (
                       nk::RenderNode::*)() const>(&nk::RenderNode::children));
    require_symbol(
        static_cast<nk::Color (nk::ColorRectNode::*)() const>(&nk::ColorRectNode::color));
    require_symbol(
        static_cast<nk::Color (nk::RoundedRectNode::*)() const>(&nk::RoundedRectNode::color));
    require_symbol(
        static_cast<float (nk::RoundedRectNode::*)() const>(&nk::RoundedRectNode::corner_radius));
    require_symbol(static_cast<nk::Color (nk::BorderNode::*)() const>(&nk::BorderNode::color));
    require_symbol(static_cast<float (nk::BorderNode::*)() const>(&nk::BorderNode::thickness));
    require_symbol(static_cast<float (nk::BorderNode::*)() const>(&nk::BorderNode::corner_radius));
    require_symbol(
        static_cast<float (nk::RoundedClipNode::*)() const>(&nk::RoundedClipNode::corner_radius));
    require_symbol(static_cast<const std::string& (nk::TextNode::*)() const>(&nk::TextNode::text));
    require_symbol(static_cast<nk::Color (nk::TextNode::*)() const>(&nk::TextNode::text_color));
    require_symbol(
        static_cast<const nk::FontDescriptor& (nk::TextNode::*)() const>(&nk::TextNode::font));
    require_symbol(
        static_cast<bool (nk::Renderer::*)(nk::NativeSurface&)>(&nk::Renderer::attach_surface));
    require_symbol(
        static_cast<void (nk::Renderer::*)(nk::TextShaper*)>(&nk::Renderer::set_text_shaper));
    require_symbol(static_cast<void (nk::Renderer::*)(std::span<const nk::Rect>)>(
        &nk::Renderer::set_damage_regions));
    require_symbol(static_cast<nk::RenderHotspotCounters (nk::Renderer::*)() const>(
        &nk::Renderer::last_hotspot_counters));
    require_symbol(static_cast<const uint8_t* (nk::SoftwareRenderer::*)() const>(
        &nk::SoftwareRenderer::pixel_data));
    require_symbol(
        static_cast<int (nk::SoftwareRenderer::*)() const>(&nk::SoftwareRenderer::pixel_width));
    require_symbol(
        static_cast<int (nk::SoftwareRenderer::*)() const>(&nk::SoftwareRenderer::pixel_height));
    require_symbol(&nk::create_renderer);
    require_symbol(static_cast<void (nk::SnapshotContext::*)(std::unique_ptr<nk::RenderNode>)>(
        &nk::SnapshotContext::add_node));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(nk::Rect, nk::Color)>(
        &nk::SnapshotContext::add_color_rect));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(nk::Rect, nk::Color, float)>(
        &nk::SnapshotContext::add_rounded_rect));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(nk::Rect, nk::Color, float, float)>(
        &nk::SnapshotContext::add_border));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(
                       nk::Point, std::string, nk::Color, nk::FontDescriptor)>(
        &nk::SnapshotContext::add_text));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)(
            nk::Rect, const uint32_t*, int, int, nk::ScaleMode)>(&nk::SnapshotContext::add_image));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)(
            nk::Rect, std::shared_ptr<const std::vector<uint32_t>>, int, int, nk::ScaleMode)>(
            &nk::SnapshotContext::add_image));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)(nk::Point, nk::Point, nk::Color, float)>(
            &nk::SnapshotContext::add_line));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(nk::Path2D, nk::Color, float)>(
        &nk::SnapshotContext::add_path));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)(nk::Rect)>(&nk::SnapshotContext::push_container));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(nk::Matrix3x2)>(
        &nk::SnapshotContext::push_transform));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)()>(&nk::SnapshotContext::pop_transform));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(bool)>(
        &nk::SnapshotContext::set_debug_annotations_enabled));
    require_symbol(static_cast<bool (nk::SnapshotContext::*)() const>(
        &nk::SnapshotContext::debug_annotations_enabled));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)(std::string, std::span<const std::size_t>)>(
            &nk::SnapshotContext::push_debug_source));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)()>(&nk::SnapshotContext::pop_debug_source));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(nk::Rect, float)>(
        &nk::SnapshotContext::push_rounded_clip));
    require_symbol(static_cast<void (nk::SnapshotContext::*)(nk::Rect)>(
        &nk::SnapshotContext::push_overlay_container));
    require_symbol(
        static_cast<void (nk::SnapshotContext::*)()>(&nk::SnapshotContext::pop_container));
    require_symbol(static_cast<std::unique_ptr<nk::RenderNode> (nk::SnapshotContext::*)()>(
        &nk::SnapshotContext::take_root));
    require_symbol(static_cast<int (nk::EventLoop::*)()>(&nk::EventLoop::run));
    require_symbol(
        static_cast<nk::EventLoop::TaskPoster (nk::EventLoop::*)(std::string_view) const>(
            &nk::EventLoop::task_poster));
    require_symbol(static_cast<void (nk::EventLoop::*)(int)>(&nk::EventLoop::quit));
    require_symbol(static_cast<bool (nk::EventLoop::*)(std::function<void()>, std::string_view)>(
        &nk::EventLoop::post));
    require_symbol(static_cast<nk::CallbackHandle (nk::EventLoop::*)(
                       std::chrono::milliseconds, std::function<void()>, std::string_view)>(
        &nk::EventLoop::set_timeout));
    require_symbol(static_cast<nk::CallbackHandle (nk::EventLoop::*)(
                       std::chrono::milliseconds, std::function<void()>, std::string_view)>(
        &nk::EventLoop::set_interval));
    require_symbol(
        static_cast<void (nk::EventLoop::*)(nk::CallbackHandle)>(&nk::EventLoop::cancel));
    require_symbol(
        static_cast<nk::CallbackHandle (nk::EventLoop::*)(std::function<void()>, std::string_view)>(
            &nk::EventLoop::add_idle));
    require_symbol(static_cast<bool (nk::EventLoop::*)()>(&nk::EventLoop::poll));
    require_symbol(
        static_cast<std::chrono::milliseconds (nk::EventLoop::*)(std::chrono::milliseconds) const>(
            &nk::EventLoop::poll_timeout));
    require_symbol(static_cast<void (nk::EventLoop::*)()>(&nk::EventLoop::wake));
    require_symbol(static_cast<void (nk::EventLoop::*)(std::function<void()>)>(
        &nk::EventLoop::set_wake_handler));
    require_symbol(static_cast<bool (nk::EventLoop::*)() const>(&nk::EventLoop::is_running));
    require_symbol(static_cast<int (nk::EventLoop::*)() const>(&nk::EventLoop::exit_code));
    require_symbol(static_cast<std::span<const nk::TraceEvent> (nk::EventLoop::*)() const>(
        &nk::EventLoop::debug_trace_events));
    require_symbol(
        static_cast<void (nk::EventLoop::*)()>(&nk::EventLoop::clear_debug_trace_events));
    require_symbol(
        static_cast<int (nk::StyleSelector::*)() const>(&nk::StyleSelector::specificity));
    require_symbol(static_cast<std::string_view (nk::Theme::*)() const>(&nk::Theme::name));
    require_symbol(static_cast<void (nk::Theme::*)(nk::StyleRule)>(&nk::Theme::add_rule));
    require_symbol(
        static_cast<void (nk::Theme::*)(std::string, nk::StyleValue)>(&nk::Theme::set_token));
    require_symbol(static_cast<const nk::StyleValue* (nk::Theme::*)(std::string_view) const>(
        &nk::Theme::token));
    using ThemeResolveSignature = const nk::StyleValue*(
        std::string_view, const std::vector<std::string>&, nk::StateFlags, std::string_view, int)
        const;
    require_symbol(static_cast<ThemeResolveSignature nk::Theme::*>(&nk::Theme::resolve));
    require_symbol(&nk::Theme::set_active);
    require_symbol(&nk::Theme::active);
    require_symbol(&nk::Theme::make_light);
    require_symbol(&nk::Theme::make_dark);
    require_symbol(&nk::Theme::make_linux_gnome);
    require_symbol(&nk::Theme::make_windows_11);
    require_symbol(&nk::Theme::make_windows_10);
    require_symbol(&nk::Theme::make_macos_26);
    require_symbol(&nk::resolve_theme_selection);
    require_symbol(&nk::make_theme);
    require_symbol(&nk::default_theme_family_for);
    require_symbol(static_cast<nk::ShapedText& (nk::ShapedText::*)(nk::ShapedText&&)>(
        &nk::ShapedText::operator=));
    require_symbol(static_cast<nk::Size (nk::ShapedText::*)() const>(&nk::ShapedText::text_size));
    require_symbol(static_cast<void (nk::ShapedText::*)(nk::Size)>(&nk::ShapedText::set_text_size));
    require_symbol(static_cast<float (nk::ShapedText::*)() const>(&nk::ShapedText::baseline));
    require_symbol(static_cast<void (nk::ShapedText::*)(float)>(&nk::ShapedText::set_baseline));
    require_symbol(
        static_cast<const uint8_t* (nk::ShapedText::*)() const>(&nk::ShapedText::bitmap_data));
    require_symbol(static_cast<int (nk::ShapedText::*)() const>(&nk::ShapedText::bitmap_width));
    require_symbol(static_cast<int (nk::ShapedText::*)() const>(&nk::ShapedText::bitmap_height));
    require_symbol(static_cast<void (nk::ShapedText::*)(std::vector<uint8_t>, int, int)>(
        &nk::ShapedText::set_bitmap));
    require_symbol(&nk::TextShaper::create);
    require_symbol(&nk::TextShaper::hit_test);
    require_symbol(static_cast<nk::Widget* (nk::Widget::*)() const>(&nk::Widget::parent));
    require_symbol(
        static_cast<std::span<const std::shared_ptr<nk::Widget>> (nk::Widget::*)() const>(
            &nk::Widget::children));
    require_symbol(static_cast<bool (nk::Widget::*)() const>(&nk::Widget::is_visible));
    require_symbol(static_cast<void (nk::Widget::*)(bool)>(&nk::Widget::set_visible));
    require_symbol(static_cast<bool (nk::Widget::*)() const>(&nk::Widget::is_sensitive));
    require_symbol(static_cast<void (nk::Widget::*)(bool)>(&nk::Widget::set_sensitive));
    require_symbol(static_cast<nk::StateFlags (nk::Widget::*)() const>(&nk::Widget::state_flags));
    require_symbol(
        static_cast<void (nk::Widget::*)(std::string_view)>(&nk::Widget::add_style_class));
    require_symbol(
        static_cast<void (nk::Widget::*)(std::string_view)>(&nk::Widget::remove_style_class));
    require_symbol(
        static_cast<bool (nk::Widget::*)(std::string_view) const>(&nk::Widget::has_style_class));
    require_symbol(static_cast<std::span<const std::string> (nk::Widget::*)() const>(
        &nk::Widget::style_classes));
    require_symbol(
        static_cast<void (nk::Widget::*)(std::string_view)>(&nk::Widget::set_debug_name));
    require_symbol(static_cast<std::string_view (nk::Widget::*)() const>(&nk::Widget::debug_name));
    require_symbol(static_cast<nk::SizeRequest (nk::Widget::*)(const nk::Constraints&) const>(
        &nk::Widget::measure));
    require_symbol(static_cast<nk::SizeRequest (nk::Widget::*)(const nk::Constraints&) const>(
        &nk::Widget::measure_for_diagnostics));
    require_symbol(static_cast<void (nk::Widget::*)(const nk::Rect&)>(&nk::Widget::allocate));
    require_symbol(static_cast<const nk::Rect& (nk::Widget::*)() const>(&nk::Widget::allocation));
    require_symbol(static_cast<void (nk::Widget::*)(std::unique_ptr<nk::LayoutManager>)>(
        &nk::Widget::set_layout_manager));
    require_symbol(
        static_cast<nk::LayoutManager* (nk::Widget::*)() const>(&nk::Widget::layout_manager));
    require_symbol(
        static_cast<nk::SizePolicy (nk::Widget::*)() const>(&nk::Widget::horizontal_size_policy));
    require_symbol(
        static_cast<void (nk::Widget::*)(nk::SizePolicy)>(&nk::Widget::set_horizontal_size_policy));
    require_symbol(
        static_cast<nk::SizePolicy (nk::Widget::*)() const>(&nk::Widget::vertical_size_policy));
    require_symbol(
        static_cast<void (nk::Widget::*)(nk::SizePolicy)>(&nk::Widget::set_vertical_size_policy));
    require_symbol(static_cast<uint8_t (nk::Widget::*)() const>(&nk::Widget::horizontal_stretch));
    require_symbol(static_cast<void (nk::Widget::*)(uint8_t)>(&nk::Widget::set_horizontal_stretch));
    require_symbol(static_cast<uint8_t (nk::Widget::*)() const>(&nk::Widget::vertical_stretch));
    require_symbol(static_cast<void (nk::Widget::*)(uint8_t)>(&nk::Widget::set_vertical_stretch));
    require_symbol(static_cast<bool (nk::Widget::*)() const>(&nk::Widget::retain_size_when_hidden));
    require_symbol(
        static_cast<void (nk::Widget::*)(bool)>(&nk::Widget::set_retain_size_when_hidden));
    require_symbol(static_cast<nk::Insets (nk::Widget::*)() const>(&nk::Widget::margin));
    require_symbol(static_cast<void (nk::Widget::*)(nk::Insets)>(&nk::Widget::set_margin));
    require_symbol(static_cast<nk::Insets (nk::Widget::*)() const>(&nk::Widget::padding));
    require_symbol(static_cast<void (nk::Widget::*)(nk::Insets)>(&nk::Widget::set_padding));
    require_symbol(static_cast<nk::Rect (nk::Widget::*)() const>(&nk::Widget::content_rect));
    require_symbol(static_cast<float (nk::OpacityNode::*)() const>(&nk::OpacityNode::opacity));
    require_symbol(static_cast<nk::Color (nk::LinearGradientNode::*)() const>(
        &nk::LinearGradientNode::start_color));
    require_symbol(static_cast<nk::Color (nk::LinearGradientNode::*)() const>(
        &nk::LinearGradientNode::end_color));
    require_symbol(static_cast<nk::Orientation (nk::LinearGradientNode::*)() const>(
        &nk::LinearGradientNode::direction));
    require_symbol(static_cast<nk::Color (nk::ShadowNode::*)() const>(&nk::ShadowNode::color));
    require_symbol(static_cast<float (nk::ShadowNode::*)() const>(&nk::ShadowNode::offset_x));
    require_symbol(static_cast<float (nk::ShadowNode::*)() const>(&nk::ShadowNode::offset_y));
    require_symbol(static_cast<float (nk::ShadowNode::*)() const>(&nk::ShadowNode::blur_radius));
    require_symbol(static_cast<float (nk::ShadowNode::*)() const>(&nk::ShadowNode::spread));
    require_symbol(static_cast<float (nk::ShadowNode::*)() const>(&nk::ShadowNode::corner_radius));

    // animation
    require_symbol(&nk::easing::linear);
    require_symbol(&nk::easing::ease_in);
    require_symbol(&nk::easing::ease_out);
    require_symbol(&nk::easing::ease_in_out);
    require_symbol(static_cast<void (nk::TimedAnimation::*)()>(&nk::TimedAnimation::start));
    require_symbol(static_cast<void (nk::TimedAnimation::*)()>(&nk::TimedAnimation::stop));
    require_symbol(
        static_cast<bool (nk::TimedAnimation::*)() const>(&nk::TimedAnimation::is_running));
    require_symbol(
        static_cast<bool (nk::TimedAnimation::*)() const>(&nk::TimedAnimation::is_finished));
    require_symbol(static_cast<float (nk::TimedAnimation::*)() const>(&nk::TimedAnimation::value));
    require_symbol(static_cast<bool (nk::Widget::*)() const>(&nk::Widget::is_focusable));
    require_symbol(static_cast<void (nk::Widget::*)(bool)>(&nk::Widget::set_focusable));
    require_symbol(static_cast<void (nk::Widget::*)()>(&nk::Widget::grab_focus));
    require_symbol(static_cast<void (nk::Widget::*)(std::string)>(&nk::Widget::set_tooltip));
    require_symbol(static_cast<std::string_view (nk::Widget::*)() const>(&nk::Widget::tooltip));
    require_symbol(static_cast<nk::Accessible* (nk::Widget::*)()>(&nk::Widget::accessible));
    require_symbol(
        static_cast<const nk::Accessible* (nk::Widget::*)() const>(&nk::Widget::accessible));
    require_symbol(static_cast<nk::Accessible& (nk::Widget::*)()>(&nk::Widget::ensure_accessible));
    require_symbol(static_cast<nk::WidgetHotspotCounters (nk::Widget::*)() const>(
        &nk::Widget::debug_hotspot_counters));
    require_symbol(static_cast<bool (nk::Widget::*)() const>(&nk::Widget::debug_pending_redraw));
    require_symbol(static_cast<bool (nk::Widget::*)() const>(&nk::Widget::debug_pending_layout));
    require_symbol(static_cast<bool (nk::Widget::*)() const>(&nk::Widget::debug_has_last_measure));
    require_symbol(static_cast<nk::Constraints (nk::Widget::*)() const>(
        &nk::Widget::debug_last_measure_constraints));
    require_symbol(
        static_cast<nk::SizeRequest (nk::Widget::*)() const>(&nk::Widget::debug_last_size_request));
    require_symbol(static_cast<std::vector<nk::Rect> (nk::Widget::*)() const>(
        &nk::Widget::debug_damage_regions));
    require_symbol(static_cast<std::span<const nk::Rect> (nk::Widget::*)() const>(
        &nk::Widget::debug_preserved_damage_regions));
    require_symbol(
        static_cast<bool (nk::Widget::*)() const>(&nk::Widget::debug_has_previous_allocation));
    require_symbol(
        static_cast<nk::Rect (nk::Widget::*)() const>(&nk::Widget::debug_previous_allocation));
    require_symbol(static_cast<void (nk::Widget::*)()>(&nk::Widget::queue_redraw));
    require_symbol(static_cast<void (nk::Widget::*)(nk::Rect)>(&nk::Widget::queue_redraw));
    require_symbol(static_cast<void (nk::Widget::*)()>(&nk::Widget::queue_layout));
    require_symbol(static_cast<void (nk::Widget::*)(std::shared_ptr<nk::EventController>)>(
        &nk::Widget::add_controller));
    require_symbol(static_cast<nk::Signal<>& (nk::Widget::*)()>(&nk::Widget::on_map));
    require_symbol(static_cast<nk::Signal<>& (nk::Widget::*)()>(&nk::Widget::on_unmap));
    require_symbol(static_cast<nk::Signal<>& (nk::Widget::*)()>(&nk::Widget::on_destroy));
    require_symbol(
        static_cast<nk::Signal<nk::DragDropEvent&>& (nk::Widget::*)()>(&nk::Widget::on_drag_enter));
    require_symbol(static_cast<nk::Signal<nk::DragDropEvent&>& (nk::Widget::*)()>(
        &nk::Widget::on_drag_motion));
    require_symbol(
        static_cast<nk::Signal<nk::DragDropEvent&>& (nk::Widget::*)()>(&nk::Widget::on_drag_leave));
    require_symbol(
        static_cast<nk::Signal<nk::DragDropEvent&>& (nk::Widget::*)()>(&nk::Widget::on_drop));
    require_symbol(
        static_cast<void (nk::Widget::*)(nk::SnapshotContext&) const>(&nk::Widget::snapshot));
    require_symbol(
        static_cast<bool (nk::Widget::*)(const nk::MouseEvent&)>(&nk::Widget::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::Widget::*)(const nk::KeyEvent&)>(&nk::Widget::handle_key_event));
    require_symbol(static_cast<bool (nk::Widget::*)(const nk::TextInputEvent&)>(
        &nk::Widget::handle_text_input_event));
    require_symbol(static_cast<std::optional<nk::WidgetTextInputState> (nk::Widget::*)() const>(
        &nk::Widget::text_input_state));
    require_symbol(
        static_cast<bool (nk::Widget::*)(nk::DragDropEvent&)>(&nk::Widget::handle_drag_drop_event));
    require_symbol(static_cast<bool (nk::Widget::*)(nk::Point) const>(&nk::Widget::hit_test));
    require_symbol(
        static_cast<std::vector<nk::Rect> (nk::Widget::*)() const>(&nk::Widget::damage_regions));
    require_symbol(static_cast<nk::CursorShape (nk::Widget::*)() const>(&nk::Widget::cursor_shape));
    require_symbol(static_cast<void (nk::Widget::*)(bool)>(&nk::Widget::on_focus_changed));
    // REMOVED (protected member, caught by audit iteration): (void)static_cast<nk::Color
    // (nk::Widget::*)(std::string_view, nk::Color) const>(&nk::Widget::theme_color); REMOVED
    // (protected member, caught by audit iteration): (void)static_cast<float
    // (nk::Widget::*)(std::string_view, float) const>(&nk::Widget::theme_number); REMOVED
    // (protected member, caught by audit iteration): (void)static_cast<nk::Size
    // (nk::Widget::*)(std::string_view, const nk::FontDescriptor&)
    // const>(&nk::Widget::measure_text); REMOVED (protected member, caught by audit iteration):
    // (void)static_cast<void (nk::Widget::*)()
    // const>(&nk::Widget::note_text_measure_for_diagnostics); REMOVED (protected member, caught by
    // audit iteration): (void)static_cast<void (nk::Widget::*)()
    // const>(&nk::Widget::note_image_snapshot_for_diagnostics); REMOVED (protected member, caught
    // by audit iteration): (void)static_cast<void (nk::Widget::*)(std::size_t, std::size_t,
    // std::size_t) const>(&nk::Widget::note_model_view_sync_for_diagnostics); REMOVED (protected
    // member, caught by audit iteration): (void)static_cast<void
    // (nk::Widget::*)()>(&nk::Widget::preserve_damage_regions_for_next_redraw); REMOVED (protected
    // member, caught by audit iteration): (void)static_cast<void
    // (nk::Widget::*)(std::shared_ptr<nk::Widget>)>(&nk::Widget::append_child); REMOVED (protected
    // member, caught by audit iteration): (void)static_cast<void (nk::Widget::*)(std::size_t,
    // std::shared_ptr<nk::Widget>)>(&nk::Widget::insert_child); REMOVED (protected member, caught
    // by audit iteration): (void)static_cast<void
    // (nk::Widget::*)(nk::Widget&)>(&nk::Widget::remove_child); REMOVED (protected member, caught
    // by audit iteration): (void)static_cast<void (nk::Widget::*)()>(&nk::Widget::clear_children);
    // REMOVED (protected): set_state_flag
    require_symbol(&nk::BusyOverlay::create);
    require_symbol(static_cast<void (nk::BusyOverlay::*)(std::shared_ptr<nk::Widget>)>(
        &nk::BusyOverlay::set_child));
    require_symbol(static_cast<nk::Widget* (nk::BusyOverlay::*)() const>(&nk::BusyOverlay::child));
    require_symbol(static_cast<bool (nk::BusyOverlay::*)() const>(&nk::BusyOverlay::is_busy));
    require_symbol(static_cast<void (nk::BusyOverlay::*)(bool)>(&nk::BusyOverlay::set_busy));
    require_symbol(
        static_cast<std::string_view (nk::BusyOverlay::*)() const>(&nk::BusyOverlay::message));
    require_symbol(
        static_cast<void (nk::BusyOverlay::*)(std::string)>(&nk::BusyOverlay::set_message));
    require_symbol(static_cast<nk::SizeRequest (nk::BusyOverlay::*)(const nk::Constraints&) const>(
        &nk::BusyOverlay::measure));
    require_symbol(&nk::ButtonContent::create);
    require_symbol(
        static_cast<std::string_view (nk::ButtonContent::*)() const>(&nk::ButtonContent::label));
    require_symbol(
        static_cast<void (nk::ButtonContent::*)(std::string)>(&nk::ButtonContent::set_label));
    require_symbol(
        static_cast<nk::SymbolicIcon (nk::ButtonContent::*)() const>(&nk::ButtonContent::icon));
    require_symbol(
        static_cast<void (nk::ButtonContent::*)(nk::SymbolicIcon)>(&nk::ButtonContent::set_icon));
    require_symbol(
        static_cast<bool (nk::ButtonContent::*)() const>(&nk::ButtonContent::shows_indicator));
    require_symbol(
        static_cast<void (nk::ButtonContent::*)(bool)>(&nk::ButtonContent::set_shows_indicator));
    require_symbol(
        static_cast<nk::SizeRequest (nk::ButtonContent::*)(const nk::Constraints&) const>(
            &nk::ButtonContent::measure));
    require_symbol(&nk::Button::create);
    require_symbol(static_cast<std::string_view (nk::Button::*)() const>(&nk::Button::label));
    require_symbol(static_cast<void (nk::Button::*)(std::string)>(&nk::Button::set_label));
    require_symbol(static_cast<nk::Signal<>& (nk::Button::*)()>(&nk::Button::on_clicked));
    require_symbol(static_cast<nk::SizeRequest (nk::Button::*)(const nk::Constraints&) const>(
        &nk::Button::measure));
    require_symbol(
        static_cast<bool (nk::Button::*)(const nk::MouseEvent&)>(&nk::Button::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::Button::*)(const nk::KeyEvent&)>(&nk::Button::handle_key_event));
    require_symbol(static_cast<nk::CursorShape (nk::Button::*)() const>(&nk::Button::cursor_shape));
    require_symbol(&nk::ComboBox::create);
    require_symbol(
        static_cast<void (nk::ComboBox::*)(std::vector<std::string>)>(&nk::ComboBox::set_items));
    require_symbol(static_cast<std::size_t (nk::ComboBox::*)() const>(&nk::ComboBox::item_count));
    require_symbol(
        static_cast<std::string_view (nk::ComboBox::*)(std::size_t) const>(&nk::ComboBox::item));
    require_symbol(static_cast<int (nk::ComboBox::*)() const>(&nk::ComboBox::selected_index));
    require_symbol(static_cast<void (nk::ComboBox::*)(int)>(&nk::ComboBox::set_selected_index));
    require_symbol(
        static_cast<std::string_view (nk::ComboBox::*)() const>(&nk::ComboBox::selected_text));
    require_symbol(
        static_cast<nk::Signal<int>& (nk::ComboBox::*)()>(&nk::ComboBox::on_selection_changed));
    require_symbol(static_cast<nk::SizeRequest (nk::ComboBox::*)(const nk::Constraints&) const>(
        &nk::ComboBox::measure));
    require_symbol(static_cast<bool (nk::ComboBox::*)(const nk::MouseEvent&)>(
        &nk::ComboBox::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::ComboBox::*)(const nk::KeyEvent&)>(&nk::ComboBox::handle_key_event));
    require_symbol(static_cast<bool (nk::ComboBox::*)(nk::Point) const>(&nk::ComboBox::hit_test));
    require_symbol(static_cast<std::vector<nk::Rect> (nk::ComboBox::*)() const>(
        &nk::ComboBox::damage_regions));
    require_symbol(
        static_cast<nk::CursorShape (nk::ComboBox::*)() const>(&nk::ComboBox::cursor_shape));
    require_symbol(static_cast<void (nk::ComboBox::*)(bool)>(&nk::ComboBox::on_focus_changed));
    require_symbol(static_cast<void (nk::ComboBox::*)(const nk::Rect&)>(&nk::ComboBox::allocate));
    require_symbol(
        static_cast<void (nk::ContextMenu::*)(const nk::Rect&)>(&nk::ContextMenu::allocate));
    require_symbol(static_cast<void (nk::ContextMenu::*)(std::vector<nk::NativeMenuItem>)>(
        &nk::ContextMenu::set_items));
    require_symbol(static_cast<void (nk::ContextMenu::*)(std::shared_ptr<nk::ActionGroup>)>(
        &nk::ContextMenu::set_action_group));
    require_symbol(
        static_cast<nk::ActionGroup* (nk::ContextMenu::*)() const>(&nk::ContextMenu::action_group));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::ContextMenu::*)()>(
        &nk::ContextMenu::on_action));
    require_symbol(static_cast<void (nk::MenuBar::*)(const nk::Rect&)>(&nk::MenuBar::allocate));
    require_symbol(&nk::MenuButton::create);
    require_symbol(
        static_cast<std::string_view (nk::MenuButton::*)() const>(&nk::MenuButton::label));
    require_symbol(static_cast<void (nk::MenuButton::*)(std::string)>(&nk::MenuButton::set_label));
    require_symbol(static_cast<void (nk::MenuButton::*)(std::vector<nk::NativeMenuItem>)>(
        &nk::MenuButton::set_items));
    require_symbol(static_cast<void (nk::MenuButton::*)(std::shared_ptr<nk::ActionGroup>)>(
        &nk::MenuButton::set_action_group));
    require_symbol(
        static_cast<nk::ActionGroup* (nk::MenuButton::*)() const>(&nk::MenuButton::action_group));
    require_symbol(static_cast<bool (nk::MenuButton::*)() const>(&nk::MenuButton::is_open));
    require_symbol(
        static_cast<nk::Signal<int>& (nk::MenuButton::*)()>(&nk::MenuButton::on_item_activated));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::MenuButton::*)()>(
        &nk::MenuButton::on_action));
    require_symbol(static_cast<nk::Signal<>& (nk::MenuButton::*)()>(&nk::MenuButton::on_dismissed));
    require_symbol(static_cast<nk::SizeRequest (nk::MenuButton::*)(const nk::Constraints&) const>(
        &nk::MenuButton::measure));
    require_symbol(static_cast<bool (nk::MenuButton::*)(const nk::MouseEvent&)>(
        &nk::MenuButton::handle_mouse_event));
    require_symbol(static_cast<bool (nk::MenuButton::*)(const nk::KeyEvent&)>(
        &nk::MenuButton::handle_key_event));
    require_symbol(
        static_cast<bool (nk::MenuButton::*)(nk::Point) const>(&nk::MenuButton::hit_test));
    require_symbol(static_cast<std::vector<nk::Rect> (nk::MenuButton::*)() const>(
        &nk::MenuButton::damage_regions));
    require_symbol(
        static_cast<nk::CursorShape (nk::MenuButton::*)() const>(&nk::MenuButton::cursor_shape));
    require_symbol(&nk::SplitButton::create);
    require_symbol(
        static_cast<std::string_view (nk::SplitButton::*)() const>(&nk::SplitButton::label));
    require_symbol(
        static_cast<void (nk::SplitButton::*)(std::string)>(&nk::SplitButton::set_label));
    require_symbol(static_cast<void (nk::SplitButton::*)(std::shared_ptr<nk::Action>)>(
        &nk::SplitButton::set_action));
    require_symbol(static_cast<nk::Action* (nk::SplitButton::*)() const>(&nk::SplitButton::action));
    require_symbol(static_cast<nk::Signal<>& (nk::SplitButton::*)()>(&nk::SplitButton::on_clicked));
    require_symbol(static_cast<void (nk::SplitButton::*)(std::vector<nk::NativeMenuItem>)>(
        &nk::SplitButton::set_items));
    require_symbol(static_cast<void (nk::SplitButton::*)(std::shared_ptr<nk::ActionGroup>)>(
        &nk::SplitButton::set_action_group));
    require_symbol(
        static_cast<nk::ActionGroup* (nk::SplitButton::*)() const>(&nk::SplitButton::action_group));
    require_symbol(static_cast<bool (nk::SplitButton::*)() const>(&nk::SplitButton::is_open));
    require_symbol(
        static_cast<nk::Signal<int>& (nk::SplitButton::*)()>(&nk::SplitButton::on_item_activated));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::SplitButton::*)()>(
        &nk::SplitButton::on_action));
    require_symbol(
        static_cast<nk::Signal<>& (nk::SplitButton::*)()>(&nk::SplitButton::on_dismissed));
    require_symbol(static_cast<nk::SizeRequest (nk::SplitButton::*)(const nk::Constraints&) const>(
        &nk::SplitButton::measure));
    require_symbol(static_cast<bool (nk::SplitButton::*)(const nk::MouseEvent&)>(
        &nk::SplitButton::handle_mouse_event));
    require_symbol(static_cast<bool (nk::SplitButton::*)(const nk::KeyEvent&)>(
        &nk::SplitButton::handle_key_event));
    require_symbol(
        static_cast<bool (nk::SplitButton::*)(nk::Point) const>(&nk::SplitButton::hit_test));
    require_symbol(static_cast<std::vector<nk::Rect> (nk::SplitButton::*)() const>(
        &nk::SplitButton::damage_regions));
    require_symbol(
        static_cast<nk::CursorShape (nk::SplitButton::*)() const>(&nk::SplitButton::cursor_shape));
    require_symbol(&nk::Popover::create);
    require_symbol(
        static_cast<void (nk::Popover::*)(std::shared_ptr<nk::Widget>)>(&nk::Popover::set_child));
    require_symbol(static_cast<void (nk::Popover::*)(nk::Widget&)>(&nk::Popover::set_anchor));
    require_symbol(&nk::Popover::clear_anchor);
    require_symbol(&nk::Popover::show);
    require_symbol(static_cast<void (nk::Popover::*)(nk::Point)>(&nk::Popover::show_at));
    require_symbol(&nk::Popover::dismiss);
    require_symbol(static_cast<bool (nk::Popover::*)() const>(&nk::Popover::is_open));
    require_symbol(static_cast<nk::Signal<>& (nk::Popover::*)()>(&nk::Popover::on_dismissed));
    require_symbol(&nk::Dialog::create);
    require_symbol(static_cast<void (nk::Dialog::*)(std::string, nk::DialogResponse)>(
        &nk::Dialog::add_button));
    require_symbol(
        static_cast<void (nk::Dialog::*)(std::string, nk::DialogResponse, nk::DialogButtonStyle)>(
            &nk::Dialog::add_button));
    require_symbol(static_cast<void (nk::Dialog::*)(std::string, int, nk::DialogButtonStyle)>(
        &nk::Dialog::add_custom_button));
    require_symbol(static_cast<int (nk::Dialog::*)() const>(&nk::Dialog::custom_response_id));
    require_symbol(
        static_cast<void (nk::Dialog::*)(std::shared_ptr<nk::Widget>)>(&nk::Dialog::set_content));
    require_symbol(static_cast<void (nk::Dialog::*)(nk::DialogPresentationStyle)>(
        &nk::Dialog::set_presentation_style));
    require_symbol(static_cast<void (nk::Dialog::*)(float)>(&nk::Dialog::set_minimum_panel_width));
    require_symbol(
        static_cast<void (nk::Dialog::*)(nk::DialogResponse)>(&nk::Dialog::set_default_response));
    require_symbol(static_cast<void (nk::Dialog::*)(nk::Window&)>(&nk::Dialog::present));
    require_symbol(static_cast<bool (nk::Dialog::*)() const>(&nk::Dialog::is_presented));
    require_symbol(static_cast<void (nk::Dialog::*)(nk::DialogResponse)>(&nk::Dialog::close));
    require_symbol(
        static_cast<nk::Signal<nk::DialogResponse>& (nk::Dialog::*)()>(&nk::Dialog::on_response));
    require_symbol(static_cast<nk::SizeRequest (nk::Dialog::*)(const nk::Constraints&) const>(
        &nk::Dialog::measure));
    require_symbol(static_cast<void (nk::Dialog::*)(const nk::Rect&)>(&nk::Dialog::allocate));
    require_symbol(
        static_cast<bool (nk::Dialog::*)(const nk::MouseEvent&)>(&nk::Dialog::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::Dialog::*)(const nk::KeyEvent&)>(&nk::Dialog::handle_key_event));
    require_symbol(static_cast<bool (nk::Dialog::*)(nk::Point) const>(&nk::Dialog::hit_test));
    require_symbol(
        static_cast<std::vector<nk::Rect> (nk::Dialog::*)() const>(&nk::Dialog::damage_regions));
    require_symbol(&nk::ImageView::create);
    require_symbol(static_cast<void (nk::ImageView::*)(const uint32_t*, int, int)>(
        &nk::ImageView::update_pixel_buffer));
    require_symbol(
        static_cast<void (nk::ImageView::*)(nk::ScaleMode)>(&nk::ImageView::set_scale_mode));
    require_symbol(
        static_cast<nk::ScaleMode (nk::ImageView::*)() const>(&nk::ImageView::scale_mode));
    require_symbol(
        static_cast<void (nk::ImageView::*)(bool)>(&nk::ImageView::set_preserve_aspect_ratio));
    require_symbol(
        static_cast<bool (nk::ImageView::*)() const>(&nk::ImageView::preserve_aspect_ratio));
    require_symbol(static_cast<int (nk::ImageView::*)() const>(&nk::ImageView::source_width));
    require_symbol(static_cast<int (nk::ImageView::*)() const>(&nk::ImageView::source_height));
    require_symbol(static_cast<nk::SizeRequest (nk::ImageView::*)(const nk::Constraints&) const>(
        &nk::ImageView::measure));
    require_symbol(&nk::LevelBar::create);
    require_symbol(static_cast<int (nk::LevelBar::*)() const>(&nk::LevelBar::value));
    require_symbol(static_cast<void (nk::LevelBar::*)(int)>(&nk::LevelBar::set_value));
    require_symbol(static_cast<int (nk::LevelBar::*)() const>(&nk::LevelBar::maximum));
    require_symbol(static_cast<void (nk::LevelBar::*)(int)>(&nk::LevelBar::set_maximum));
    require_symbol(static_cast<nk::SizeRequest (nk::LevelBar::*)(const nk::Constraints&) const>(
        &nk::LevelBar::measure));
    require_symbol(&nk::LinkButton::create);
    require_symbol(
        static_cast<std::string_view (nk::LinkButton::*)() const>(&nk::LinkButton::label));
    require_symbol(static_cast<void (nk::LinkButton::*)(std::string)>(&nk::LinkButton::set_label));
    require_symbol(
        static_cast<std::string_view (nk::LinkButton::*)() const>(&nk::LinkButton::target));
    require_symbol(static_cast<void (nk::LinkButton::*)(std::string)>(&nk::LinkButton::set_target));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::LinkButton::*)()>(
        &nk::LinkButton::on_activated));
    require_symbol(static_cast<nk::SizeRequest (nk::LinkButton::*)(const nk::Constraints&) const>(
        &nk::LinkButton::measure));
    require_symbol(static_cast<bool (nk::LinkButton::*)(const nk::MouseEvent&)>(
        &nk::LinkButton::handle_mouse_event));
    require_symbol(static_cast<bool (nk::LinkButton::*)(const nk::KeyEvent&)>(
        &nk::LinkButton::handle_key_event));
    require_symbol(
        static_cast<nk::CursorShape (nk::LinkButton::*)() const>(&nk::LinkButton::cursor_shape));
    require_symbol(&nk::Label::create);
    require_symbol(static_cast<std::string_view (nk::Label::*)() const>(&nk::Label::text));
    require_symbol(static_cast<void (nk::Label::*)(std::string)>(&nk::Label::set_text));
    require_symbol(static_cast<nk::HAlign (nk::Label::*)() const>(&nk::Label::h_align));
    require_symbol(static_cast<void (nk::Label::*)(nk::HAlign)>(&nk::Label::set_h_align));
    require_symbol(static_cast<nk::SizeRequest (nk::Label::*)(const nk::Constraints&) const>(
        &nk::Label::measure));
    require_symbol(&nk::ListView::create);
    require_symbol(static_cast<void (nk::ListView::*)(std::shared_ptr<nk::AbstractListModel>)>(
        &nk::ListView::set_model));
    require_symbol(
        static_cast<nk::AbstractListModel* (nk::ListView::*)() const>(&nk::ListView::model));
    require_symbol(static_cast<void (nk::ListView::*)(std::shared_ptr<nk::SelectionModel>)>(
        &nk::ListView::set_selection_model));
    require_symbol(
        static_cast<nk::SelectionModel* (nk::ListView::*)() const>(&nk::ListView::selection_model));
    require_symbol(
        static_cast<void (nk::ListView::*)(nk::ItemFactory)>(&nk::ListView::set_item_factory));
    require_symbol(static_cast<void (nk::ListView::*)(float)>(&nk::ListView::set_row_height));
    require_symbol(
        static_cast<nk::Signal<std::size_t>& (nk::ListView::*)()>(&nk::ListView::on_row_activated));
    require_symbol(static_cast<nk::SizeRequest (nk::ListView::*)(const nk::Constraints&) const>(
        &nk::ListView::measure));
    require_symbol(static_cast<void (nk::ListView::*)(const nk::Rect&)>(&nk::ListView::allocate));
    require_symbol(static_cast<bool (nk::ListView::*)(const nk::MouseEvent&)>(
        &nk::ListView::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::ListView::*)(const nk::KeyEvent&)>(&nk::ListView::handle_key_event));
    require_symbol(&nk::MenuBar::create);
    require_symbol(static_cast<void (nk::MenuBar::*)(nk::Menu)>(&nk::MenuBar::add_menu));
    require_symbol(static_cast<void (nk::MenuBar::*)()>(&nk::MenuBar::clear));
    require_symbol(
        static_cast<nk::Signal<std::string_view>& (nk::MenuBar::*)()>(&nk::MenuBar::on_action));
    require_symbol(static_cast<nk::SizeRequest (nk::MenuBar::*)(const nk::Constraints&) const>(
        &nk::MenuBar::measure));
    require_symbol(static_cast<bool (nk::MenuBar::*)(const nk::MouseEvent&)>(
        &nk::MenuBar::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::MenuBar::*)(const nk::KeyEvent&)>(&nk::MenuBar::handle_key_event));
    require_symbol(static_cast<bool (nk::MenuBar::*)(nk::Point) const>(&nk::MenuBar::hit_test));
    require_symbol(
        static_cast<std::vector<nk::Rect> (nk::MenuBar::*)() const>(&nk::MenuBar::damage_regions));
    require_symbol(
        static_cast<nk::CursorShape (nk::MenuBar::*)() const>(&nk::MenuBar::cursor_shape));
    require_symbol(static_cast<void (nk::MenuBar::*)(bool)>(&nk::MenuBar::on_focus_changed));
    require_symbol(&nk::ScrollArea::create);
    require_symbol(static_cast<void (nk::ScrollArea::*)(std::shared_ptr<nk::Widget>)>(
        &nk::ScrollArea::set_content));
    require_symbol(static_cast<nk::Widget* (nk::ScrollArea::*)() const>(&nk::ScrollArea::content));
    require_symbol(static_cast<void (nk::ScrollArea::*)(nk::ScrollPolicy)>(
        &nk::ScrollArea::set_h_scroll_policy));
    require_symbol(static_cast<void (nk::ScrollArea::*)(nk::ScrollPolicy)>(
        &nk::ScrollArea::set_v_scroll_policy));
    require_symbol(static_cast<float (nk::ScrollArea::*)() const>(&nk::ScrollArea::h_offset));
    require_symbol(static_cast<float (nk::ScrollArea::*)() const>(&nk::ScrollArea::v_offset));
    require_symbol(static_cast<void (nk::ScrollArea::*)(float, float)>(&nk::ScrollArea::scroll_to));
    require_symbol(static_cast<void (nk::ScrollArea::*)(const nk::Widget&, float)>(
        &nk::ScrollArea::reveal_child));
    require_symbol(static_cast<nk::Signal<float, float>& (nk::ScrollArea::*)()>(
        &nk::ScrollArea::on_scroll_changed));
    require_symbol(static_cast<nk::SizeRequest (nk::ScrollArea::*)(const nk::Constraints&) const>(
        &nk::ScrollArea::measure));
    require_symbol(
        static_cast<void (nk::ScrollArea::*)(const nk::Rect&)>(&nk::ScrollArea::allocate));
    require_symbol(static_cast<bool (nk::ScrollArea::*)(const nk::MouseEvent&)>(
        &nk::ScrollArea::handle_mouse_event));
    require_symbol(static_cast<bool (nk::ScrollArea::*)(const nk::KeyEvent&)>(
        &nk::ScrollArea::handle_key_event));
    require_symbol(&nk::SegmentedControl::create);
    require_symbol(static_cast<void (nk::SegmentedControl::*)(std::vector<std::string>)>(
        &nk::SegmentedControl::set_segments));
    require_symbol(static_cast<std::size_t (nk::SegmentedControl::*)() const>(
        &nk::SegmentedControl::segment_count));
    require_symbol(static_cast<std::string_view (nk::SegmentedControl::*)(std::size_t) const>(
        &nk::SegmentedControl::segment));
    require_symbol(
        static_cast<int (nk::SegmentedControl::*)() const>(&nk::SegmentedControl::selected_index));
    require_symbol(static_cast<void (nk::SegmentedControl::*)(int)>(
        &nk::SegmentedControl::set_selected_index));
    require_symbol(static_cast<std::string_view (nk::SegmentedControl::*)() const>(
        &nk::SegmentedControl::selected_text));
    require_symbol(static_cast<nk::Signal<int>& (nk::SegmentedControl::*)()>(
        &nk::SegmentedControl::on_selection_changed));
    require_symbol(
        static_cast<nk::SizeRequest (nk::SegmentedControl::*)(const nk::Constraints&) const>(
            &nk::SegmentedControl::measure));
    require_symbol(static_cast<bool (nk::SegmentedControl::*)(const nk::MouseEvent&)>(
        &nk::SegmentedControl::handle_mouse_event));
    require_symbol(static_cast<bool (nk::SegmentedControl::*)(const nk::KeyEvent&)>(
        &nk::SegmentedControl::handle_key_event));
    require_symbol(static_cast<nk::CursorShape (nk::SegmentedControl::*)() const>(
        &nk::SegmentedControl::cursor_shape));
    require_symbol(
        static_cast<void (nk::SegmentedControl::*)(bool)>(&nk::SegmentedControl::on_focus_changed));
    require_symbol(&nk::SpinButton::on_focus_changed);
    require_symbol(&nk::TabBar::create);
    require_symbol(static_cast<void (nk::TabBar::*)(std::string)>(&nk::TabBar::append_tab));
    require_symbol(
        static_cast<void (nk::TabBar::*)(std::size_t, std::string)>(&nk::TabBar::insert_tab));
    require_symbol(static_cast<void (nk::TabBar::*)(std::size_t)>(&nk::TabBar::remove_tab));
    require_symbol(&nk::TabBar::clear_tabs);
    require_symbol(static_cast<std::size_t (nk::TabBar::*)() const>(&nk::TabBar::tab_count));
    require_symbol(
        static_cast<std::string_view (nk::TabBar::*)(std::size_t) const>(&nk::TabBar::tab_label));
    require_symbol(
        static_cast<void (nk::TabBar::*)(std::size_t, std::string)>(&nk::TabBar::set_tab_label));
    require_symbol(static_cast<void (nk::TabBar::*)(std::size_t, nk::SymbolicIcon)>(
        &nk::TabBar::set_tab_icon));
    require_symbol(
        static_cast<nk::SymbolicIcon (nk::TabBar::*)(std::size_t) const>(&nk::TabBar::tab_icon));
    require_symbol(
        static_cast<void (nk::TabBar::*)(std::size_t, bool)>(&nk::TabBar::set_tab_closable));
    require_symbol(
        static_cast<bool (nk::TabBar::*)(std::size_t) const>(&nk::TabBar::is_tab_closable));
    require_symbol(static_cast<void (nk::TabBar::*)(std::size_t, std::shared_ptr<nk::Widget>)>(
        &nk::TabBar::set_tab_page));
    require_symbol(
        static_cast<nk::Widget* (nk::TabBar::*)(std::size_t) const>(&nk::TabBar::tab_page));
    require_symbol(static_cast<int (nk::TabBar::*)() const>(&nk::TabBar::selected_index));
    require_symbol(static_cast<void (nk::TabBar::*)(int)>(&nk::TabBar::set_selected_index));
    require_symbol(
        static_cast<nk::Signal<int>& (nk::TabBar::*)()>(&nk::TabBar::on_selection_changed));
    require_symbol(static_cast<nk::SizeRequest (nk::TabBar::*)(const nk::Constraints&) const>(
        &nk::TabBar::measure));
    require_symbol(static_cast<void (nk::TabBar::*)(const nk::Rect&)>(&nk::TabBar::allocate));
    require_symbol(
        static_cast<bool (nk::TabBar::*)(const nk::MouseEvent&)>(&nk::TabBar::handle_mouse_event));
    require_symbol(
        static_cast<bool (nk::TabBar::*)(const nk::KeyEvent&)>(&nk::TabBar::handle_key_event));
    require_symbol(static_cast<bool (nk::TabBar::*)(nk::Point) const>(&nk::TabBar::hit_test));
    require_symbol(
        static_cast<std::vector<nk::Rect> (nk::TabBar::*)() const>(&nk::TabBar::damage_regions));
    require_symbol(static_cast<nk::CursorShape (nk::TabBar::*)() const>(&nk::TabBar::cursor_shape));
    require_symbol(static_cast<void (nk::TabBar::*)(bool)>(&nk::TabBar::on_focus_changed));
    require_symbol(&nk::ViewStack::create);
    require_symbol(static_cast<void (nk::ViewStack::*)(std::shared_ptr<nk::Widget>, std::string)>(
        &nk::ViewStack::append));
    require_symbol(
        static_cast<void (nk::ViewStack::*)(std::size_t, std::shared_ptr<nk::Widget>, std::string)>(
            &nk::ViewStack::insert));
    require_symbol(static_cast<void (nk::ViewStack::*)(nk::Widget&)>(&nk::ViewStack::remove));
    require_symbol(&nk::ViewStack::clear);
    require_symbol(static_cast<std::size_t (nk::ViewStack::*)() const>(&nk::ViewStack::page_count));
    require_symbol(
        static_cast<std::string_view (nk::ViewStack::*)(std::size_t) const>(&nk::ViewStack::title));
    require_symbol(
        static_cast<nk::Widget* (nk::ViewStack::*)(std::size_t) const>(&nk::ViewStack::page));
    require_symbol(static_cast<int (nk::ViewStack::*)() const>(&nk::ViewStack::selected_index));
    require_symbol(static_cast<void (nk::ViewStack::*)(int)>(&nk::ViewStack::set_selected_index));
    require_symbol(static_cast<nk::Widget* (nk::ViewStack::*)() const>(&nk::ViewStack::current));
    require_symbol(
        static_cast<void (nk::ViewStack::*)(nk::SegmentedControl&)>(&nk::ViewStack::bind_switcher));
    require_symbol(&nk::ViewStack::unbind_switcher);
    require_symbol(&nk::WindowTitle::create);
    require_symbol(
        static_cast<std::string_view (nk::WindowTitle::*)() const>(&nk::WindowTitle::title));
    require_symbol(
        static_cast<void (nk::WindowTitle::*)(std::string)>(&nk::WindowTitle::set_title));
    require_symbol(
        static_cast<std::string_view (nk::WindowTitle::*)() const>(&nk::WindowTitle::subtitle));
    require_symbol(
        static_cast<void (nk::WindowTitle::*)(std::string)>(&nk::WindowTitle::set_subtitle));
    require_symbol(static_cast<nk::SizeRequest (nk::WindowTitle::*)(const nk::Constraints&) const>(
        &nk::WindowTitle::measure));
    require_symbol(&nk::SearchBar::create);
    require_symbol(static_cast<std::string_view (nk::SearchBar::*)() const>(&nk::SearchBar::text));
    require_symbol(static_cast<void (nk::SearchBar::*)(std::string)>(&nk::SearchBar::set_text));
    require_symbol(
        static_cast<std::string_view (nk::SearchBar::*)() const>(&nk::SearchBar::placeholder));
    require_symbol(
        static_cast<void (nk::SearchBar::*)(std::string)>(&nk::SearchBar::set_placeholder));
    require_symbol(static_cast<bool (nk::SearchBar::*)() const>(&nk::SearchBar::is_revealed));
    require_symbol(static_cast<void (nk::SearchBar::*)(bool)>(&nk::SearchBar::set_revealed));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::SearchBar::*)()>(
        &nk::SearchBar::on_text_changed));
    require_symbol(
        static_cast<nk::Signal<std::string_view>& (nk::SearchBar::*)()>(&nk::SearchBar::on_search));
    require_symbol(
        static_cast<nk::Signal<bool>& (nk::SearchBar::*)()>(&nk::SearchBar::on_revealed_changed));
    require_symbol(&nk::ShortcutLabel::create);
    require_symbol(
        static_cast<std::string (*)(const nk::NativeMenuShortcut&)>(&nk::ShortcutLabel::format));
    require_symbol(static_cast<nk::NativeMenuShortcut (nk::ShortcutLabel::*)() const>(
        &nk::ShortcutLabel::shortcut));
    require_symbol(static_cast<void (nk::ShortcutLabel::*)(nk::NativeMenuShortcut)>(
        &nk::ShortcutLabel::set_shortcut));
    require_symbol(
        static_cast<nk::SizeRequest (nk::ShortcutLabel::*)(const nk::Constraints&) const>(
            &nk::ShortcutLabel::measure));
    require_symbol(
        static_cast<nk::Signal<int>& (nk::ViewStack::*)()>(&nk::ViewStack::on_selection_changed));
    require_symbol(&nk::StatusBar::create);
    require_symbol(static_cast<void (nk::StatusBar::*)(std::vector<std::string>)>(
        &nk::StatusBar::set_segments));
    require_symbol(static_cast<void (nk::StatusBar::*)(std::size_t, std::string)>(
        &nk::StatusBar::set_segment));
    require_symbol(static_cast<void (nk::StatusBar::*)(std::size_t, std::shared_ptr<nk::Widget>)>(
        &nk::StatusBar::set_segment_widget));
    require_symbol(static_cast<nk::Widget* (nk::StatusBar::*)(std::size_t) const>(
        &nk::StatusBar::segment_widget));
    require_symbol(
        static_cast<std::size_t (nk::StatusBar::*)() const>(&nk::StatusBar::segment_count));
    require_symbol(static_cast<std::string_view (nk::StatusBar::*)(std::size_t) const>(
        &nk::StatusBar::segment));
    require_symbol(static_cast<void (nk::StatusBar::*)(std::string)>(&nk::StatusBar::set_trailing));
    require_symbol(
        static_cast<std::string_view (nk::StatusBar::*)() const>(&nk::StatusBar::trailing));
    require_symbol(static_cast<nk::SizeRequest (nk::StatusBar::*)(const nk::Constraints&) const>(
        &nk::StatusBar::measure));
    require_symbol(static_cast<void (nk::StatusBar::*)(const nk::Rect&)>(&nk::StatusBar::allocate));
    require_symbol(static_cast<bool (nk::StatusBar::*)(const nk::MouseEvent&)>(
        &nk::StatusBar::handle_mouse_event));
    require_symbol(
        static_cast<nk::CursorShape (nk::StatusBar::*)() const>(&nk::StatusBar::cursor_shape));
    require_symbol(&nk::TextField::create);
    require_symbol(static_cast<std::string_view (nk::TextField::*)() const>(&nk::TextField::text));
    require_symbol(static_cast<void (nk::TextField::*)(std::string)>(&nk::TextField::set_text));
    require_symbol(
        static_cast<std::string_view (nk::TextField::*)() const>(&nk::TextField::placeholder));
    require_symbol(
        static_cast<void (nk::TextField::*)(std::string)>(&nk::TextField::set_placeholder));
    require_symbol(static_cast<bool (nk::TextField::*)() const>(&nk::TextField::is_editable));
    require_symbol(static_cast<void (nk::TextField::*)(bool)>(&nk::TextField::set_editable));
    require_symbol(
        static_cast<std::size_t (nk::TextField::*)() const>(&nk::TextField::cursor_position));
    require_symbol(
        static_cast<std::size_t (nk::TextField::*)() const>(&nk::TextField::selection_start));
    require_symbol(
        static_cast<std::size_t (nk::TextField::*)() const>(&nk::TextField::selection_end));
    require_symbol(static_cast<bool (nk::TextField::*)() const>(&nk::TextField::has_selection));
    require_symbol(static_cast<void (nk::TextField::*)()>(&nk::TextField::select_all));
    require_symbol(
        static_cast<void (nk::TextField::*)(bool)>(&nk::TextField::set_spell_check_enabled));
    require_symbol(
        static_cast<bool (nk::TextField::*)() const>(&nk::TextField::is_spell_check_enabled));
    require_symbol(static_cast<nk::SpellChecker* (nk::PlatformBackend::*)()>(
        &nk::PlatformBackend::spell_checker));
    require_symbol(static_cast<nk::Signal<std::string_view>& (nk::TextField::*)()>(
        &nk::TextField::on_text_changed));
    require_symbol(static_cast<nk::Signal<>& (nk::TextField::*)()>(&nk::TextField::on_activate));
    require_symbol(static_cast<nk::SizeRequest (nk::TextField::*)(const nk::Constraints&) const>(
        &nk::TextField::measure));
    require_symbol(static_cast<void (nk::TextField::*)(const nk::Rect&)>(&nk::TextField::allocate));
    require_symbol(static_cast<bool (nk::TextField::*)(const nk::MouseEvent&)>(
        &nk::TextField::handle_mouse_event));
    require_symbol(static_cast<bool (nk::TextField::*)(const nk::KeyEvent&)>(
        &nk::TextField::handle_key_event));
    require_symbol(static_cast<bool (nk::TextField::*)(const nk::TextInputEvent&)>(
        &nk::TextField::handle_text_input_event));
    require_symbol(static_cast<std::optional<nk::WidgetTextInputState> (nk::TextField::*)() const>(
        &nk::TextField::text_input_state));
    require_symbol(static_cast<std::optional<nk::Rect> (nk::TextField::*)() const>(
        &nk::TextField::text_input_caret_rect));
    require_symbol(
        static_cast<nk::CursorShape (nk::TextField::*)() const>(&nk::TextField::cursor_shape));
    require_symbol(static_cast<void (nk::TextField::*)(bool)>(&nk::TextField::on_focus_changed));
}

} // namespace

int main() {
    force_symbol_references();
    return 0;
}
