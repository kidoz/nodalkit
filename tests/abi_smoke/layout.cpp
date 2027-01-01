#include <iostream>
#include <nk/foundation/signal.h>
#include <nk/model/list_model_adapters.h>
#include <nk/model/selection_model.h>
#include <nk/runtime/event_loop.h>
#include <nk/ui_core/widget.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/grid_view.h>
#include <nk/widgets/list_view.h>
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
}
