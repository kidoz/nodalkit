#include <cstddef>
#include <iostream>
#include <nk/debug/diagnostics.h>
#include <nk/foundation/signal.h>
#include <nk/foundation/types.h>
#include <nk/layout/constraints.h>
#include <nk/model/list_model_adapters.h>
#include <nk/model/selection_model.h>
#include <nk/platform/application.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/renderer.h>
#include <nk/runtime/event_loop.h>
#include <nk/ui_core/widget.h>
#include <nk/widgets/breadcrumb.h>
#include <nk/widgets/button.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/grid_view.h>
#include <nk/widgets/list_view.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/text_field.h>
#include <nk/widgets/view_stack.h>

template <class T> void layout(const char* type) {
    std::cout << type << ' ' << sizeof(T) << ' ' << alignof(T) << '\n';
}

int main() {
    layout<nk::Signal<>>("Signal<>");
    layout<nk::SelectionModel>("SelectionModel");
    layout<nk::SortListModel>("SortListModel");
    layout<nk::EventLoop>("EventLoop");
    layout<nk::Widget>("Widget");
    layout<nk::ListView>("ListView");
    layout<nk::GridView>("GridView");
    layout<nk::DataTable>("DataTable");
    layout<nk::DataTableColumn>("DataTableColumn");
    layout<nk::ViewStack>("ViewStack");
    layout<nk::Connection>("Connection");
    layout<nk::ScopedConnection>("ScopedConnection");
    layout<nk::Point>("Point");
    layout<nk::Size>("Size");
    layout<nk::Rect>("Rect");
    layout<nk::Insets>("Insets");
    layout<nk::Color>("Color");
    layout<nk::Matrix3x2>("Matrix3x2");
    layout<nk::Path2D>("Path2D");
    layout<nk::Constraints>("Constraints");
    layout<nk::SizeRequest>("SizeRequest");
    layout<nk::Application>("Application");
    layout<nk::Window>("Window");
    layout<nk::WindowConfig>("WindowConfig");
    layout<nk::MouseEvent>("MouseEvent");
    layout<nk::KeyEvent>("KeyEvent");
    layout<nk::TextInputRange>("TextInputRange");
    layout<nk::TextInputEvent>("TextInputEvent");
    layout<nk::WindowEvent>("WindowEvent");
    layout<nk::Renderer>("Renderer");
    layout<nk::FramePixels>("FramePixels");
    layout<nk::RenderHotspotCounters>("RenderHotspotCounters");
    layout<nk::FrameDiagnostics>("FrameDiagnostics");
    layout<nk::TraceEvent>("TraceEvent");
    layout<nk::TraceCapture>("TraceCapture");
    layout<nk::Button>("Button");
    layout<nk::TextField>("TextField");
    layout<nk::Breadcrumb>("Breadcrumb");
    layout<nk::TabBar>("TabBar");
    layout<nk::FilterListModel>("FilterListModel");

    // Equal size and alignment can hide reordered fields of the same type.
    std::cout << "Rect.fields " << offsetof(nk::Rect, x) << ' ' << offsetof(nk::Rect, y) << ' '
              << offsetof(nk::Rect, width) << ' ' << offsetof(nk::Rect, height) << '\n';
    std::cout << "Color.fields " << offsetof(nk::Color, r) << ' ' << offsetof(nk::Color, g) << ' '
              << offsetof(nk::Color, b) << ' ' << offsetof(nk::Color, a) << '\n';
    std::cout << "TextInputRange.fields " << offsetof(nk::TextInputRange, start) << ' '
              << offsetof(nk::TextInputRange, end) << '\n';
    std::cout << "MouseEvent.fields " << offsetof(nk::MouseEvent, type) << ' '
              << offsetof(nk::MouseEvent, x) << ' ' << offsetof(nk::MouseEvent, y) << ' '
              << offsetof(nk::MouseEvent, button) << ' ' << offsetof(nk::MouseEvent, scroll_dx)
              << ' ' << offsetof(nk::MouseEvent, scroll_dy) << ' '
              << offsetof(nk::MouseEvent, precise_scrolling) << ' '
              << offsetof(nk::MouseEvent, modifiers) << ' ' << offsetof(nk::MouseEvent, click_count)
              << ' ' << offsetof(nk::MouseEvent, native_serial) << '\n';
}
