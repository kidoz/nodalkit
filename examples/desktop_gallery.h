#pragma once
#include <nk/layout/wrap_layout.h>
#include <nk/widgets/auto_complete_box.h>
#include <nk/widgets/button.h>
#include <nk/widgets/check_box.h>
#include <nk/widgets/color_picker.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/dock_panel.h>
#include <nk/widgets/form_field.h>
#include <nk/widgets/label.h>
#include <nk/widgets/tab_bar.h>

/// Keep connections and the demo's interactive controls together for the lifetime of the host.
struct DesktopGallery {
    DesktopGallery();
    DesktopGallery(const DesktopGallery&) = delete;
    DesktopGallery& operator=(const DesktopGallery&) = delete;
    std::shared_ptr<nk::TabBar> tabs;
    std::shared_ptr<nk::ComboBox> people;
    std::shared_ptr<nk::CheckBox> all_states;
    std::shared_ptr<nk::Label> result_count;
    std::shared_ptr<nk::Button> reset_filters;
    std::shared_ptr<nk::FormField> name;
    std::shared_ptr<nk::ColorPicker> color;
    std::shared_ptr<nk::WrapBox> reminder;
    std::shared_ptr<nk::AutoCompleteBox> search;
    std::shared_ptr<nk::DataTable> documents;
    std::shared_ptr<nk::DockPanel> dock;

private:
    // The controls own their slots. Keep callbacks that own controls here to avoid cycles.
    std::function<void()> refresh;
    std::function<void()> refresh_titles;
    bool syncing = false;
    std::vector<nk::ScopedConnection> connections;
};
