#include "examples/trading_terminal/candlestick_chart.h"
#include "examples/trading_terminal/instrument_chart_panel.h"
#include "examples/trading_terminal/market_feed.h"
#include "examples/trading_terminal/order_ticket.h"
#include "examples/trading_terminal/orders_view.h"
#include "examples/trading_terminal/trading_model.h"
#include "examples/trading_terminal/trading_terminal_app.h"
#include "examples/trading_terminal/watchlist_view.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <nk/accessibility/accessible.h>
#include <nk/foundation/signal.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/platform/window.h>
#include <nk/ui_core/widget.h>
#include <nk/widgets/button.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/label.h>
#include <nk/widgets/list_view.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/spin_button.h>
#include <nk/widgets/tab_bar.h>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

TEST_CASE("Trading model seeds deterministic instruments and advances candles",
          "[trading_terminal]") {
    trading::TradingModel model;
    REQUIRE(model.instruments().size() == 4);
    REQUIRE(model.selected_index() == 0);
    REQUIRE(model.selected_instrument()->symbol == "NODA");
    REQUIRE(model.selected_instrument()->candles.size() == 64);

    const auto initial_last = model.selected_instrument()->last;
    const auto initial_candle_close = model.selected_instrument()->candles.back().close;
    model.advance_market();

    const auto* instrument = model.selected_instrument();
    REQUIRE(model.market_revision() == 1);
    REQUIRE(instrument->last != initial_last);
    REQUIRE(instrument->candles.back().close == instrument->last);
    REQUIRE(instrument->candles.back().close != initial_candle_close);
    REQUIRE(instrument->candles.back().high >= instrument->last);
    REQUIRE(instrument->candles.back().low <= instrument->last);
    REQUIRE(instrument->ask == instrument->last + 2 * trading::Cent);
    REQUIRE(instrument->bid == instrument->last - 2 * trading::Cent);

    trading::TradingModel identical;
    identical.advance_market();
    REQUIRE(identical.selected_instrument()->last == instrument->last);

    REQUIRE(model.select_instrument(2));
    REQUIRE(model.selected_instrument()->symbol == "LUMN");
    REQUIRE_FALSE(model.select_instrument(99));
    REQUIRE(model.selected_instrument()->symbol == "LUMN");
}

TEST_CASE("Trading model validates orders without changing the blotter", "[trading_terminal]") {
    trading::TradingModel model;
    REQUIRE_FALSE(model.submit_order(
        {"MISSING", trading::OrderSide::Buy, trading::OrderType::Market, 10, 0}));
    REQUIRE_FALSE(
        model.submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Market, 0, 0}));
    REQUIRE_FALSE(model.submit_order(
        {"NODA", trading::OrderSide::Buy, trading::OrderType::Market, 1000001, 0}));
    REQUIRE_FALSE(
        model.submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Limit, 10, 0}));
    REQUIRE(model.orders().empty());
    REQUIRE(model.order_revision() == 0);
}

TEST_CASE("Market orders fill and position averages use execution prices", "[trading_terminal]") {
    trading::TradingModel model;
    const auto expected_first_fill = model.selected_instrument()->ask;
    auto first =
        model.submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Market, 10, 0});
    REQUIRE(first);
    REQUIRE(first.value() == 1001);
    REQUIRE(model.orders().back().status == trading::OrderStatus::Filled);
    REQUIRE(model.orders().back().average_fill_price == expected_first_fill);
    REQUIRE(model.find_position("NODA")->quantity == 10);
    REQUIRE(model.find_position("NODA")->average_price == expected_first_fill);

    const auto expected_second_fill = model.selected_instrument()->ask;
    auto second =
        model.submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Market, 20, 0});
    REQUIRE(second);
    const auto expected_average = ((expected_first_fill * 10) + (expected_second_fill * 20)) / 30;
    REQUIRE(model.find_position("NODA")->quantity == 30);
    REQUIRE(model.find_position("NODA")->average_price == expected_average);

    auto reduce =
        model.submit_order({"NODA", trading::OrderSide::Sell, trading::OrderType::Market, 10, 0});
    REQUIRE(reduce);
    REQUIRE(model.find_position("NODA")->quantity == 20);
    REQUIRE(model.find_position("NODA")->average_price == expected_average);

    auto flip =
        model.submit_order({"NODA", trading::OrderSide::Sell, trading::OrderType::Market, 25, 0});
    REQUIRE(flip);
    REQUIRE(model.find_position("NODA")->quantity == -5);
    REQUIRE(model.find_position("NODA")->average_price == model.orders().back().average_fill_price);
    REQUIRE_FALSE(model.cancel_order(first.value()));
}

TEST_CASE("Working limit orders can fill later or be cancelled", "[trading_terminal]") {
    trading::TradingModel model;
    const auto limit = model.selected_instrument()->ask - trading::Cent;
    auto submitted =
        model.submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Limit, 15, limit});
    REQUIRE(submitted);
    REQUIRE(model.orders().back().status == trading::OrderStatus::Working);
    REQUIRE(model.find_position("NODA") == nullptr);

    for (int attempt = 0;
         attempt < 1000 && model.orders().back().status == trading::OrderStatus::Working;
         ++attempt) {
        model.advance_market();
    }
    REQUIRE(model.orders().back().status == trading::OrderStatus::Filled);
    REQUIRE(model.orders().back().average_fill_price <= limit);
    REQUIRE(model.find_position("NODA")->quantity == 15);

    const auto unmarketable_sell_limit =
        model.find_instrument("ORBT")->bid + 100000 * trading::Cent;
    auto working = model.submit_order(
        {"ORBT", trading::OrderSide::Sell, trading::OrderType::Limit, 5, unmarketable_sell_limit});
    REQUIRE(working);
    REQUIRE(model.orders().back().status == trading::OrderStatus::Working);
    REQUIRE(model.cancel_order(working.value()));
    REQUIRE(model.orders().back().status == trading::OrderStatus::Cancelled);
    REQUIRE_FALSE(model.cancel_order(working.value()));
}

TEST_CASE("Trading price formatting preserves cents and signs", "[trading_terminal]") {
    REQUIRE(trading::format_price(18450 * trading::Cent) == "$184.50");
    REQUIRE(trading::format_price(5 * trading::Cent) == "$0.05");
    REQUIRE(trading::format_price(-1205 * trading::Cent) == "-$12.05");
    REQUIRE(trading::format_signed_price(1205 * trading::Cent) == "+$12.05");
    REQUIRE(trading::format_signed_price(-1205 * trading::Cent) == "-$12.05");
}

TEST_CASE("Candlestick chart supports zoom and pointer or keyboard inspection",
          "[trading_terminal]") {
    trading::TradingModel model;
    auto chart = trading::CandlestickChart::create();
    chart->set_data(model.selected_instrument()->symbol, model.selected_instrument()->candles);
    chart->allocate({0.0F, 0.0F, 800.0F, 500.0F});

    REQUIRE(chart->visible_candle_count() == 48);
    chart->zoom_in();
    REQUIRE(chart->visible_candle_count() == 40);
    chart->zoom_out();
    REQUIRE(chart->visible_candle_count() == 48);

    REQUIRE(
        chart->handle_mouse_event({.type = nk::MouseEvent::Type::Move, .x = 100.0F, .y = 100.0F}));
    REQUIRE(chart->cursor_index().has_value());
    REQUIRE(chart->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::End}));
    REQUIRE(chart->cursor_index().value() == model.selected_instrument()->candles.size() - 1);
    REQUIRE(chart->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Left}));
    REQUIRE(chart->cursor_index().value() == model.selected_instrument()->candles.size() - 2);
    REQUIRE(chart->accessible()->value().find("Open") != std::string::npos);
    const auto summary = chart->accessible()->value();
    CHECK((summary.find("Up.") != std::string::npos || summary.find("Down.") != std::string::npos ||
           summary.find("Flat.") != std::string::npos));
    REQUIRE(
        chart->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Escape}));
    REQUIRE_FALSE(chart->cursor_index().has_value());

    chart->reset_view();
    REQUIRE(chart->visible_candle_count() == 48);
}

namespace {

template <typename T>
T* find_widget(
    nk::Widget& root, std::function<bool(const T&)> matches = [](const T&) { return true; }) {
    if (auto* widget = dynamic_cast<T*>(&root); widget != nullptr && matches(*widget)) {
        return widget;
    }
    for (const auto& child : root.children()) {
        if (auto* found = find_widget<T>(*child, matches)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("Order ticket preserves edits across quotes and emits requests without submitting",
          "[trading_terminal]") {
    trading::TradingModel model;
    trading::OrderTicket ticket;
    ticket.set_instrument(*model.selected_instrument(), true);
    ticket.set_side(trading::OrderSide::Sell);
    ticket.set_order_type(trading::OrderType::Limit);
    ticket.set_quantity(17);
    ticket.set_limit_price(12345 * trading::Cent);

    model.advance_market();
    ticket.set_instrument(*model.selected_instrument(), false);
    const auto request = ticket.request();
    REQUIRE(request.symbol == "NODA");
    REQUIRE(request.side == trading::OrderSide::Sell);
    REQUIRE(request.type == trading::OrderType::Limit);
    REQUIRE(request.quantity == 17);
    REQUIRE(request.limit_price == 12345 * trading::Cent);

    auto* price = find_widget<nk::SpinButton>(
        *ticket.widget(), [](const auto& input) { return input.precision() == 2; });
    REQUIRE(price != nullptr);
    REQUIRE(price->is_sensitive());
    auto* notional = find_widget<nk::Label>(*ticket.widget(), [](const auto& label) {
        return label.text().starts_with("Estimated notional:");
    });
    REQUIRE(notional != nullptr);
    REQUIRE(notional->text() == "Estimated notional: $2098.65");

    std::optional<trading::OrderRequest> emitted;
    nk::ScopedConnection connection(ticket.on_submit_requested().connect(
        [&](const trading::OrderRequest& value) { emitted = value; }));
    auto* submit = find_widget<nk::Button>(
        *ticket.widget(), [](const auto& button) { return button.label().ends_with("Simulated"); });
    REQUIRE(submit != nullptr);
    REQUIRE(
        submit->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    REQUIRE(emitted.has_value());
    REQUIRE(emitted->limit_price == request.limit_price);
    REQUIRE(emitted->symbol == request.symbol);
    REQUIRE(model.orders().empty());

    REQUIRE(model.select_instrument(2));
    ticket.set_instrument(*model.selected_instrument(), true);
    REQUIRE(ticket.request().symbol == "LUMN");
    REQUIRE(ticket.request().limit_price == model.selected_instrument()->ask);
    REQUIRE(ticket.request().quantity == 17);
    ticket.set_order_type(trading::OrderType::Market);
    REQUIRE_FALSE(price->is_sensitive());
}

TEST_CASE("Orders view retains source order identity across sorting and refresh",
          "[trading_terminal]") {
    auto model = std::make_shared<trading::TradingModel>();
    const auto first =
        model->submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Limit, 10, 1});
    const auto second = model->submit_order(
        {"NODA", trading::OrderSide::Sell, trading::OrderType::Limit, 10, 1000000 * trading::Cent});
    REQUIRE(first);
    REQUIRE(second);
    trading::OrdersView orders(model);
    REQUIRE_FALSE(orders.selected_order_id().has_value());
    auto* table = find_widget<nk::DataTable>(*orders.widget());
    REQUIRE(table != nullptr);
    table->sort_by_column(0, nk::DataTableSortDirection::Descending);
    REQUIRE(table->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Home}));
    REQUIRE(orders.selected_order_id() == second.value());

    std::optional<std::uint64_t> requested_id;
    nk::ScopedConnection connection(
        orders.on_cancel_requested().connect([&] { requested_id = orders.selected_order_id(); }));
    auto* cancel = find_widget<nk::Button>(*orders.widget());
    REQUIRE(cancel != nullptr);
    CHECK(cancel->is_sensitive());
    REQUIRE(
        cancel->handle_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Return}));
    REQUIRE(requested_id == second.value());
    REQUIRE(model->orders()[1].status == trading::OrderStatus::Working);
    REQUIRE(
        model->submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Limit, 1, 1}));
    orders.refresh();
    REQUIRE(orders.selected_order_id() == second.value());
    REQUIRE(model->cancel_order(*requested_id));
    orders.refresh();
    REQUIRE(orders.selected_order_id() == second.value());
    REQUIRE(table->columns().back().text(*table->model(), 1) == "Cancelled");
    CHECK_FALSE(cancel->is_sensitive());
}

TEST_CASE("Watchlist selection synchronization does not emit recursive requests",
          "[trading_terminal]") {
    auto model = std::make_shared<trading::TradingModel>();
    trading::WatchlistView watchlist(model);
    std::vector<std::size_t> requested;
    nk::ScopedConnection connection(watchlist.on_instrument_selected().connect(
        [&](std::size_t index) { requested.push_back(index); }));
    watchlist.set_selected_instrument(2);
    REQUIRE(requested.empty());
    auto* table = find_widget<nk::DataTable>(*watchlist.widget());
    REQUIRE(table != nullptr);
    table->selection_model()->set_current_row(1);
    REQUIRE(requested == std::vector<std::size_t>{1});
    REQUIRE(model->selected_index() == 0);
    model->advance_market();
    watchlist.refresh();
    REQUIRE(table->selection_model()->current_row() == 1);
    REQUIRE(requested.size() == 1);
}

TEST_CASE("Cancel follows the selected working order across refresh and deselection",
          "[trading_terminal]") {
    auto model = std::make_shared<trading::TradingModel>();
    trading::OrdersView orders(model);
    auto* cancel = find_widget<nk::Button>(*orders.widget());
    auto* table = find_widget<nk::DataTable>(*orders.widget());
    REQUIRE(cancel);
    REQUIRE(table);
    CHECK_FALSE(cancel->is_sensitive());
    REQUIRE(
        model->submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Market, 1, 0}));
    REQUIRE(
        model->submit_order({"NODA", trading::OrderSide::Buy, trading::OrderType::Limit, 1, 1}));
    orders.refresh();
    table->selection_model()->select(0);
    CHECK_FALSE(cancel->is_sensitive());
    table->selection_model()->select(1);
    CHECK(cancel->is_sensitive());
    table->selection_model()->clear();
    CHECK_FALSE(cancel->is_sensitive());
    CHECK_FALSE(orders.selected_order_id());
}

TEST_CASE("Compact terminal keeps order entry and activity reachable after resizing",
          "[trading_terminal]") {
    trading::OrderTicket ticket;
    ticket.set_quantity(25);
    auto model = std::make_shared<trading::TradingModel>();
    trading::OrdersView orders(model);
    auto chart = nk::Label::create("Chart");
    auto workspace = trading::build_workspace(nk::Label::create("Watchlist"),
                                              chart,
                                              ticket.widget(),
                                              orders.widget(),
                                              nk::Label::create("Positions"));
    nk::Window host;
    host.set_child(workspace);
    workspace->allocate({0, 0, 1440, 780});
    workspace->allocate({0, 0, 734, 465});
    auto* tabs = find_widget<nk::TabBar>(*workspace);
    REQUIRE(tabs != nullptr);
    REQUIRE(tabs->tab_count() == 5);
    auto* ticket_scroll = dynamic_cast<nk::ScrollArea*>(tabs->tab_page(2));
    REQUIRE(ticket_scroll != nullptr);
    REQUIRE(ticket_scroll->content() == ticket.widget().get());
    auto* buy = find_widget<nk::Button>(*ticket.widget());
    REQUIRE(buy != nullptr);
    ticket_scroll->reveal_child(*buy);
    CHECK(buy->allocation().y >= ticket_scroll->allocation().y);
    CHECK(buy->allocation().right() <= workspace->allocation().right());
    CHECK(buy->allocation().bottom() <= workspace->allocation().bottom());
    tabs->set_selected_index(3);
    workspace->allocate({0, 0, 734, 465});
    auto* table = find_widget<nk::DataTable>(*orders.widget());
    REQUIRE(table != nullptr);
    CHECK(table->allocation().height > 0);
    CHECK(table->allocation().bottom() <= workspace->allocation().bottom());
    workspace->allocate({0, 0, 1440, 780});
    CHECK(ticket.widget()->is_visible());
    CHECK(orders.widget()->is_visible());
    CHECK(ticket.request().quantity == 25);
    auto* wide = find_widget<nk::TabBar>(*workspace);
    REQUIRE(wide != nullptr);
    wide->move_tab(0, 1);
    workspace->allocate({0, 0, 734, 465});
    CHECK(tabs->tab_page(tabs->selected_index()) == orders.widget().get());
    tabs->set_selected_index(2);
    tabs->move_tab(2, 0);
    buy->grab_focus();
    workspace->allocate({0, 0, 1440, 780});
    CHECK(wide->tab_label(1) == "Orders");
    CHECK(wide->tab_page(1) == orders.widget().get());
    workspace->allocate({0, 0, 734, 465});
    CHECK(tabs->tab_label(0) == "Order ticket");
    CHECK(tabs->selected_index() == 0);
    CHECK(tabs->tab_page(0) == ticket_scroll);
    CHECK(nk::has_flag(buy->state_flags(), nk::StateFlags::Focused));
    CHECK(ticket.request().quantity == 25);
}

TEST_CASE("Paper equity follows fractional fills, reductions and reversals", "[trading_terminal]") {
    using namespace trading;
    TradingModel model(true);
    REQUIRE(model.equity() == 100000);
    auto* btc = model.find_instrument_mut("BTC");
    REQUIRE(btc);
    const OrderRequest buy{"BTC", OrderSide::Buy, OrderType::Market, 0.25};
    CHECK_FALSE(model.submit_order(buy));
    model.quote(*btc, 99 * Dollar, 100 * Dollar, 10, 0);
    CHECK_FALSE(model.submit_order({"BTC", OrderSide::Buy, OrderType::Market, 1001}));
    CHECK_FALSE(model.submit_order({"BTC", OrderSide::Buy, OrderType::Market, 0.000001}));
    CHECK_FALSE(model.submit_order(
        {"BTC", OrderSide::Buy, OrderType::Market, std::numeric_limits<double>::quiet_NaN()}));
    REQUIRE(model.orders().empty());
    REQUIRE(model.submit_order(buy));
    CHECK(model.floating() == -0.25);
    model.quote(*btc, 110 * Dollar, 111 * Dollar, 11, 100);
    CHECK(model.equity() == 100002.5);
    REQUIRE(model.submit_order({"BTC", OrderSide::Sell, OrderType::Market, 0.10}));
    CHECK(model.realized() == 1);
    CHECK(model.floating() == 1.5);
    REQUIRE(model.submit_order({"BTC", OrderSide::Sell, OrderType::Market, 0.40}));
    CHECK(model.realized() == 2.5);
    CHECK(model.floating() == -0.25);
    CHECK(model.find_position("BTC")->quantity == -0.25);
    REQUIRE(model.submit_order(buy));
    CHECK(model.find_position("BTC")->quantity == 0);
    CHECK(model.equity() == 100002.25);
    CHECK(format_price(60521 * 100) == "$60.521");
    CHECK(format_quantity(0.00001) == "0.00001");
}

TEST_CASE("Paper limits wait for a fresh crossing quote after reconnect", "[trading_terminal]") {
    using namespace trading;
    TradingModel model(true);
    auto& sol = *model.find_instrument_mut("SOL");
    model.quote(sol, 60521 * 100, 60522 * 100, 500, 0);
    REQUIRE(model.submit_order({"SOL", OrderSide::Buy, OrderType::Limit, 0.011, 60521 * 100}));
    model.expire_quotes(5001);
    CHECK_FALSE(sol.tradable);
    CHECK_FALSE(model.submit_order({"SOL", OrderSide::Buy, OrderType::Market, 0.1}));
    model.quote(sol, 60519 * 100, 60520 * 100, 499, 5002);
    CHECK_FALSE(sol.tradable);
    CHECK(model.orders().back().status == OrderStatus::Working);
    model.disconnect();
    model.quote(sol, 60519 * 100, 60520 * 100, 501, 6000);
    CHECK(model.orders().back().status == OrderStatus::Filled);
    CHECK(model.orders().back().average_fill_price == 60520 * 100);
    OrderTicket ticket;
    ticket.set_instrument(sol, true);
    ticket.set_quantity(0.00012);
    ticket.set_order_type(OrderType::Limit);
    ticket.set_limit_price(60521 * 100);
    ticket.set_instrument(sol, false);
    CHECK(ticket.request().quantity == 0.00012);
    CHECK(ticket.request().limit_price == 60521 * 100);
}

TEST_CASE("Working orders recheck buying power when they cross", "[trading_terminal]") {
    using namespace trading;
    TradingModel model(true);
    auto& btc = *model.find_instrument_mut("BTC");
    model.quote(btc, 50000 * Dollar, 50001 * Dollar, 1, 1);
    REQUIRE(model.submit_order({"BTC", OrderSide::Buy, OrderType::Limit, 1.5, 49999 * Dollar}));
    REQUIRE(model.submit_order({"BTC", OrderSide::Buy, OrderType::Market, 1.0}));
    model.quote(btc, 49998 * Dollar, 49999 * Dollar, 2, 2);
    CHECK(model.orders().front().status == OrderStatus::Cancelled);
    CHECK(model.find_position("BTC")->quantity == 1);
}

#ifdef TRADING_FEED
TEST_CASE("Hyperliquid updates quotes, depth, timeframes and recent trades", "[trading_terminal]") {
    using namespace trading;
    auto model = std::make_shared<TradingModel>(true);
    const auto& item = *model->selected_instrument();
    REQUIRE(apply_message(
        *model,
        R"({"channel":"l2Book","data":{"coin":"BTC","time":10,"levels":[[{"px":"100","sz":"0.02"}],[{"px":"101","sz":"0.01"}]]}})",
        5));
    CHECK(item.bid == 100 * Dollar);
    CHECK(item.asks.front().size == 0.01);
    REQUIRE(apply_message(
        *model,
        R"({"channel":"bbo","data":{"coin":"BTC","time":11,"bbo":[{"px":"101.01"},{"px":"102"}]}})",
        6));
    CHECK(item.bid == 101 * Dollar + Cent);
    REQUIRE(apply_message(
        *model,
        R"({"channel":"activeAssetCtx","data":{"coin":"BTC","ctx":{"prevDayPx":"95.5","dayNtlVlm":"12000.2"}}})",
        7));
    CHECK(item.previous_close == 9550 * Cent);
    CHECK(item.volume == 12000.2);
    const auto trades =
        R"({"channel":"trades","data":[{"coin":"BTC","px":"101.01","sz":"0.0001","time":12,"tid":33,"side":"B"}]})";
    REQUIRE(apply_message(*model, trades, 8));
    REQUIRE(apply_message(*model, trades, 9));
    REQUIRE(item.trades.size() == 1);
    CHECK(item.trades.front().buy);
    CHECK(item.last == item.bid);
    REQUIRE(apply_message(
        *model,
        R"({"channel":"candle","data":{"s":"BTC","i":"5m","t":120,"o":"100","h":"102","l":"99","c":"102","v":"0.2"}})",
        10));
    REQUIRE(apply_message(
        *model,
        R"({"channel":"post","data":{"response":{"payload":{"type":"candleSnapshot","data":[{"s":"BTC","i":"5m","t":120,"o":"100","h":"101","l":"99","c":"101","v":"0.1"}]}}}})",
        11));
    REQUIRE(item.series(1).size() == 1);
    CHECK(item.series(1).back().close == 102 * Dollar);
    CHECK(item.candles.empty());
    InstrumentChartPanel panel;
    panel.set_instrument(item);
    auto* interval = find_widget<nk::ComboBox>(*panel.widget());
    auto* chart = find_widget<CandlestickChart>(*panel.widget());
    REQUIRE(interval);
    REQUIRE(chart);
    CHECK(chart->visible_candle_count() == 0);
    interval->set_selected_index(1);
    panel.set_instrument(item);
    CHECK(chart->visible_candle_count() == 1);
    CHECK(chart->accessible()->value().find("1970-01-01  00:00 UTC") != std::string::npos);
    WatchlistView watchlist(model);
    watchlist.refresh();
    auto* tabs = find_widget<nk::TabBar>(*watchlist.widget());
    REQUIRE(tabs);
    watchlist.show_trades();
    CHECK(tabs->selected_index() == 1);
    auto* table = dynamic_cast<nk::ListView*>(tabs->tab_page(1));
    REQUIRE(table);
    CHECK(table->model()->display_text(0).starts_with("Buy 0.0001 at $101.01"));
    REQUIRE(model->select_instrument(1));
    watchlist.refresh();
    CHECK(table->model()->row_count() == 0);
}

TEST_CASE("Malformed and crossed books never fill orders", "[trading_terminal]") {
    trading::TradingModel model(true);
    CHECK_FALSE(trading::apply_message(model, "{", 0));
    CHECK_FALSE(trading::apply_message(
        model, R"({"channel":"bbo","data":{"coin":"BTC","time":1,"bbo":[null,null]}})", 0));
    CHECK_FALSE(trading::apply_message(
        model,
        R"({"channel":"l2Book","data":{"coin":"BTC","time":1,"levels":[[{"px":"101","sz":"1"}],[{"px":"99","sz":"1"}]]}})",
        0));
    CHECK_FALSE(model.selected_instrument()->tradable);
}

TEST_CASE("Replay reads recorded quotes locally and pauses at EOF", "[trading_terminal]") {
    using namespace trading;
    const auto path = std::filesystem::temp_directory_path() /
                      ("nk-replay-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    {
        std::ofstream file(path);
        file
            << "100\t"
            << R"({"channel":"bbo","data":{"coin":"BTC","time":1,"bbo":[{"px":"99"},{"px":"100"}]}})"
            << '\n';
    }
    {
        TradingModel model(true);
        MarketFeed feed({Mode::Replay, path});
        feed.tick(model);
        CHECK(model.selected_instrument()->tradable);
        CHECK(model.selected_instrument()->ask == 100 * Dollar);
        feed.tick(model);
        CHECK(feed.finished());
        CHECK_FALSE(model.selected_instrument()->tradable);
        CHECK_THROWS_AS(MarketFeed(FeedOptions{Mode::Live, path}), std::runtime_error);
    }
    std::filesystem::remove(path);
}

TEST_CASE("Hyperliquid maintains all subscriptions across heartbeats",
          "[.live][trading_terminal]") {
    using namespace std::chrono_literals;
    using namespace trading;
    TradingModel model(true);
    MarketFeed feed({Mode::Live, {}});
    const auto start = std::chrono::steady_clock::now();
    std::uint64_t initial_revision = 0;
    while (std::chrono::steady_clock::now() - start < 15s) {
        feed.tick(model);
        if (!initial_revision && std::chrono::steady_clock::now() - start > 5s) {
            initial_revision = model.market_revision();
        }
        std::this_thread::sleep_for(100ms);
    }
    INFO(feed.status());
    REQUIRE(initial_revision > 0);
    REQUIRE(model.market_revision() > initial_revision);
    REQUIRE(feed.connected());
    for (const auto& item : model.instruments()) {
        INFO(item.symbol);
        CHECK(item.tradable);
        CHECK(item.ask > item.bid);
        CHECK(item.previous_close > 0);
        CHECK_FALSE(item.bids.empty());
        CHECK_FALSE(item.asks.empty());
        CHECK_FALSE(item.trades.empty());
        for (std::size_t interval = 0; interval < Intervals.size(); ++interval) {
            CHECK(item.series(interval).size() == 96);
        }
    }
}
#endif
