// Exercise both directions of virtual dispatch across the installed SDK boundary.
// The ABI check also compiles this file against the previous release headers.
#include <any>
#include <cstddef>
#include <iostream>
#include <memory>
#include <nk/layout/layout_manager.h>
#include <nk/model/list_model_adapters.h>
#include <nk/ui_core/widget.h>
#include <string>

namespace {

class Rows final : public nk::AbstractListModel {
public:
    std::size_t row_count() const override { return 3; }

    std::any data(std::size_t row) const override { return row + 10; }

    std::string display_text(std::size_t row) const override {
        return "item-" + std::to_string(row);
    }
};

class Panel final : public nk::Widget {};

class Layout final : public nk::LayoutManager {
public:
    explicit Layout(bool& destroyed) : destroyed_(destroyed) {}

    ~Layout() override { destroyed_ = true; }

    nk::SizeRequest measure(const nk::Widget&, const nk::Constraints& limits) const override {
        return {3, 5, limits.max_width, limits.max_height};
    }

    bool has_height_for_width(const nk::Widget&) const override { return true; }

    float height_for_width(const nk::Widget&, float width) const override { return width + 7; }

    void allocate(nk::Widget&, const nk::Rect& area) override { width_ = area.width; }

    float width() const { return width_; }

private:
    bool& destroyed_;
    float width_ = 0;
};

} // namespace

int main() {
    // The consumer calls the library adapter, which calls back into Rows.
    nk::FilterListModel adapter(
        std::make_shared<Rows>(),
        [](const nk::AbstractListModel&, std::size_t row) { return row != 1; });
    const nk::AbstractListModel& view = adapter;
    if (view.row_count() != 2 || view.display_text(1) != "item-2" ||
        std::any_cast<std::size_t>(view.data(1)) != 12) {
        std::cerr << "List model virtual dispatch failed\n";
        return 1;
    }

    bool destroyed = false;
    auto panel = std::make_shared<Panel>();
    panel->set_layout_manager(std::make_unique<Layout>(destroyed));
    const auto request = panel->measure(nk::Constraints::tight(31, 43));
    panel->allocate({0, 0, 53, 61});
    const auto* layout = dynamic_cast<const Layout*>(panel->layout_manager());
    if (!layout || layout->width() != 53 || !panel->has_height_for_width() ||
        panel->height_for_width(19) != 26 || request.minimum_width != 3 ||
        request.minimum_height != 5 || request.natural_width != 31 ||
        request.natural_height != 43) {
        std::cerr << "Layout virtual dispatch failed\n";
        return 1;
    }
    panel->set_layout_manager(nullptr);
    if (!destroyed) {
        std::cerr << "Consumer layout destructor was not called\n";
        return 1;
    }
    return 0;
}
