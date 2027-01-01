#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <nk/model/abstract_list_model.h>
#include <nk/model/list_model_adapters.h>
#include <nk/platform/application.h>
#include <nk/platform/window.h>
#include <nk/runtime/event_loop.h>
#include <nk/widgets/label.h>
#include <nk/widgets/list_view.h>
#include <string>
#include <vector>

TEST_CASE("Sustained updates keep a large unsorted view proportional to its viewport",
          "[lifetime][model]") {
    constexpr std::size_t rows = 100000;
    auto source = std::make_shared<nk::StringListModel>(std::vector<std::string>(rows, "initial"));
    auto model = std::make_shared<nk::SortListModel>(source);
    std::size_t resets = 0;
    nk::ScopedConnection watch(model->on_model_reset().connect([&] { ++resets; }));
    std::size_t created = 0;
    auto view = nk::ListView::create();
    view->set_model(model);
    view->set_item_factory([&](std::size_t row) {
        ++created;
        return nk::Label::create(model->display_text(row));
    });
    const nk::Rect area{0, 0, 320, 240};
    view->allocate(area);
    const auto visible = created;
    REQUIRE(visible >= 2);
    REQUIRE(visible <= 12);

    for (std::size_t i = 0; i < 10000; ++i) {
        source->set_item(rows - 1 - i, "offscreen");
    }
    view->allocate(area);
    REQUIRE(created == visible);

    const auto unaffected = view->children().front();
    std::weak_ptr<nk::Widget> replaced;
    constexpr int updates = 500;
    for (int i = 0; i < updates; ++i) {
        REQUIRE(view->children().size() == visible);
        replaced = view->children()[1];
        source->set_item(1, std::to_string(i));
        view->allocate(area);
        REQUIRE(replaced.expired());
    }
    CHECK(visible + updates == created);
    CHECK(view->children().front() == unaffected);
    CHECK(resets == 0);
    view.reset();
    CHECK(model->on_data_changed().connection_count() == 0);
    model.reset();
    CHECK(source->on_data_changed().connection_count() == 0);
}

TEST_CASE("Repeated window teardown releases observers with pending frames", "[lifetime][window]") {
    nk::Application app(0, nullptr);
    auto model = std::make_shared<nk::StringListModel>(std::vector<std::string>{"initial"});
    for (int i = 0; i < 10; ++i) {
        std::weak_ptr<nk::ListView> observer;
        {
            nk::Window window({.title = "Teardown", .width = 240, .height = 120});
            auto view = nk::ListView::create();
            view->set_model(model);
            observer = view;
            window.set_child(view);
            window.present();
            app.event_loop().poll();
            model->set_item(0, std::to_string(i));
            window.close();
        }
        REQUIRE(observer.expired());
        REQUIRE(model->on_data_changed().connection_count() == 0);
        app.event_loop().poll();
    }
}
