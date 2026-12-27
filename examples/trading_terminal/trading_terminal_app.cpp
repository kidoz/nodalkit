#include "trading_terminal_app.h"

#include "instrument_chart_panel.h"
#include "market_feed.h"
#include "order_ticket.h"
#include "orders_view.h"
#include "positions_view.h"
#include "trading_model.h"
#include "watchlist_view.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <nk/foundation/types.h>
#include <nk/layout/breakpoint.h>
#include <nk/layout/wrap_layout.h>
#include <nk/platform/application.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/runtime/event_loop.h>
#include <nk/widgets/box.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/label.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/split_view.h>
#include <nk/widgets/status_bar.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/toast_overlay.h>
#include <nk/widgets/toolbar_view.h>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace trading {
namespace {
// Keep page identity while a breakpoint lends the widgets to the other layout.
using Pages = std::vector<std::shared_ptr<nk::Widget>>;

std::shared_ptr<Pages> track_pages(nk::TabBar& tabs, Pages initial) {
    auto pages = std::make_shared<Pages>(std::move(initial));
    (void)tabs.on_tab_moved().connect([pages](std::size_t from, std::size_t to) {
        auto page = std::move(pages->at(from));
        pages->erase(pages->begin() + static_cast<std::ptrdiff_t>(from));
        pages->insert(pages->begin() + static_cast<std::ptrdiff_t>(to), std::move(page));
    });
    return pages;
}

std::shared_ptr<nk::Widget> focused_descendant(const std::shared_ptr<nk::Widget>& widget) {
    if (nk::has_flag(widget->state_flags(), nk::StateFlags::Focused)) {
        return widget;
    }
    for (const auto& child : widget->children()) {
        if (auto focused = focused_descendant(child)) {
            return focused;
        }
    }
    return {};
}

void attach_pages(nk::TabBar& tabs,
                  const Pages& pages,
                  const std::shared_ptr<nk::Widget>& selected) {
    for (std::size_t i = 0; i < pages.size(); ++i) {
        tabs.set_tab_page(i, pages[i]);
        if (pages[i] == selected) {
            tabs.set_selected_index(static_cast<int>(i));
        }
    }
}
} // namespace

std::shared_ptr<nk::Widget> build_workspace(std::shared_ptr<nk::Widget> watchlist,
                                            std::shared_ptr<nk::Widget> chart,
                                            std::shared_ptr<nk::Widget> ticket,
                                            std::shared_ptr<nk::Widget> orders,
                                            std::shared_ptr<nk::Widget> positions) {
    auto ticket_scroll = nk::ScrollArea::create();
    ticket_scroll->set_h_scroll_policy(nk::ScrollPolicy::Never);
    ticket_scroll->set_content(ticket);
    auto activity = nk::TabBar::create();
    activity->append_tab("Orders");
    activity->set_tab_page(0, orders);
    activity->append_tab("Positions");
    activity->set_tab_page(1, positions);

    auto center_right = nk::SplitView::create(nk::Orientation::Horizontal);
    center_right->set_start_child(chart);
    center_right->set_end_child(ticket_scroll);
    center_right->set_position(0.70F);
    center_right->set_min_start_size(460.0F);
    center_right->set_min_end_size(280.0F);

    auto workspace = nk::SplitView::create(nk::Orientation::Horizontal);
    workspace->set_start_child(watchlist);
    workspace->set_end_child(center_right);
    workspace->set_position(0.31F);
    workspace->set_min_start_size(330.0F);
    workspace->set_min_end_size(740.0F);

    auto main_split = nk::SplitView::create(nk::Orientation::Vertical);
    main_split->set_start_child(workspace);
    main_split->set_end_child(activity);
    main_split->set_position(0.68F);
    main_split->set_min_start_size(390.0F);
    main_split->set_min_end_size(180.0F);

    auto compact = nk::TabBar::create();
    auto compact_pages =
        track_pages(*compact, {watchlist, chart, ticket_scroll, orders, positions});
    auto activity_pages = track_pages(*activity, {orders, positions});
    for (const auto* label : {"Watchlist", "Chart", "Order ticket", "Orders", "Positions"}) {
        compact->append_tab(label);
    }
    compact->set_selected_index(2);
    auto bin = nk::BreakpointBin::create();
    bin->set_child(main_split);
    // The three side-by-side panes require 330, 460, and 280 points plus dividers.
    auto narrow = nk::Breakpoint::create(
        {.min_width = {}, .max_width = 1086.0F, .min_height = {}, .max_height = {}});
    bin->add_breakpoint(narrow);
    (void)narrow->on_active_changed().connect([weak_bin = std::weak_ptr{bin},
                                               compact_pages,
                                               activity_pages,
                                               watchlist,
                                               chart,
                                               ticket_scroll,
                                               compact,
                                               main_split,
                                               workspace,
                                               center_right,
                                               activity](bool active) {
        auto host = weak_bin.lock();
        if (!host) {
            return;
        }
        const auto selected = compact_pages->at(compact->selected_index());
        std::shared_ptr<nk::Widget> focused;
        std::shared_ptr<nk::Widget> focused_page;
        for (const auto& page : *compact_pages) {
            if ((focused = focused_descendant(page))) {
                focused_page = page;
                break;
            }
        }
        const bool tab_focused =
            nk::has_flag((active ? activity : compact)->state_flags(), nk::StateFlags::Focused);
        if (active) {
            const bool showing_activity =
                std::ranges::find(*activity_pages, selected) != activity_pages->end();
            auto target = (showing_activity || tab_focused)
                              ? activity_pages->at(activity->selected_index())
                              : selected;
            if (focused_page) {
                target = focused_page;
            }
            workspace->set_start_child(nullptr);
            center_right->set_start_child(nullptr);
            center_right->set_end_child(nullptr);
            for (std::size_t i = 0; i < activity->tab_count(); ++i) {
                activity->set_tab_page(i, nullptr);
            }
            attach_pages(*compact, *compact_pages, target);
            host->set_child(compact);
        } else {
            for (std::size_t i = 0; i < compact->tab_count(); ++i) {
                compact->set_tab_page(i, nullptr);
            }
            for (const auto& page : *compact_pages) {
                page->set_visible(true);
            }
            workspace->set_start_child(watchlist);
            center_right->set_start_child(chart);
            center_right->set_end_child(ticket_scroll);
            attach_pages(*activity, *activity_pages, selected);
            host->set_child(main_split);
        }
        if (focused) {
            focused->grab_focus();
        } else if (tab_focused) {
            (active ? compact : activity)->grab_focus();
        }
    });
    return bin;
}
} // namespace trading

namespace {

using trading::Mode;
using trading::OrderType;
using trading::TradingModel;

trading::FeedOptions feed_options(int argc, char** argv) {
    trading::FeedOptions options;
    bool live = false;
    bool replay = false;
    bool record = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--live") {
            live = true;
        } else if (argument.starts_with("--replay=") || argument.starts_with("--record=")) {
            if (record || replay || argument.size() == 9) {
                throw std::invalid_argument("Provide one nonempty recording or replay path.");
            }
            record = argument.starts_with("--record=");
            replay = !record;
            options.file = argument.substr(9);
        } else if (!argument.starts_with("--screenshot-dir=")) {
            throw std::invalid_argument("Usage: trading_terminal [--live [--record=FILE] | "
                                        "--replay=FILE] [--screenshot-dir=DIR]");
        }
    }
    if ((live && replay) || (record && !live)) {
        throw std::invalid_argument("Use --live [--record=FILE] or --replay=FILE.");
    }
    if (live) {
        options.mode = Mode::Live;
    } else if (replay) {
        options.mode = Mode::Replay;
    }
    return options;
}

std::optional<std::filesystem::path> screenshot_directory(int argc, char** argv) {
    constexpr std::string_view Prefix = "--screenshot-dir=";
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index] != nullptr ? argv[index] : "";
        if (argument.starts_with(Prefix)) {
            return std::filesystem::path(argument.substr(Prefix.size()));
        }
    }
    return std::nullopt;
}

class TradingTerminalUI {
public:
    TradingTerminalUI(nk::Application& app,
                      trading::FeedOptions options,
                      std::optional<std::filesystem::path> screenshot_dir)
        : app_(app)
        , window_({
              .title = "Nodal Trade — Paper trading",
              .width = 1440,
              .height = 900,
          })
        , model_(std::make_shared<TradingModel>(options.mode != Mode::Simulation))
        , feed_(std::move(options))
        , screenshot_dir_(std::move(screenshot_dir)) {
        build_ui();
    }

    ~TradingTerminalUI() {
        if (market_timer_.valid()) {
            app_.event_loop().cancel(market_timer_);
        }
        window_.set_child(nullptr);
    }

    int run() {
        window_.present();
        refresh_all();
        market_timer_ = app_.event_loop().set_interval(
            std::chrono::milliseconds(250),
            [this] {
                if (capturing_) {
                    return;
                }
                feed_.tick(*model_);
                refresh_market();
                if (screenshot_dir_ && feed_.mode() != Mode::Simulation) {
                    const bool ready =
                        std::ranges::all_of(model_->instruments(), [](const auto& item) {
                            return item.tradable && !item.trades.empty() && !item.bids.empty() &&
                                   item.candles.size() >= 48 &&
                                   std::ranges::all_of(item.history, [](const auto& bars) {
                                       return bars.size() >= 48;
                                   });
                        });
                    if (ready && (feed_.mode() == Mode::Replay || feed_.connected())) {
                        run_scripted_capture();
                    } else if (feed_.finished() || ++attempts_ >= 100) {
                        std::cerr << "Market data unavailable: " << feed_.status() << '\n';
                        app_.quit(1);
                    }
                }
            },
            "trading-terminal-market-tick");
        if (screenshot_dir_ && feed_.mode() == Mode::Simulation) {
            (void)app_.event_loop().set_timeout(std::chrono::milliseconds(100),
                                                [this] { run_scripted_capture(); });
        }
        return app_.run();
    }

private:
    void build_ui() {
        auto root = nk::Box::create(nk::Orientation::Vertical, 10.0F);
        root->set_padding(nk::Insets::uniform(12.0F));

        auto top_bar = nk::WrapBox::create(12.0F, 8.0F);
        top_bar->append(nk::Label::create("Nodal Trade"));
        const auto mode = feed_.mode();
        auto source = nk::Label::create(mode == Mode::Live     ? "LIVE  •  Hyperliquid"
                                        : mode == Mode::Replay ? "REPLAY"
                                                               : "SIMULATION");
        source->set_tooltip("Market data source. All orders stay in the local paper account.");
        top_bar->append(source);

        symbol_selector_ = nk::ComboBox::create();
        symbol_selector_->set_searchable(true);
        symbol_selector_->ensure_accessible().set_name("Instrument");
        std::vector<std::string> symbols;
        for (const auto& instrument : model_->instruments()) {
            symbols.push_back(instrument.symbol + "  •  " + instrument.name);
        }
        symbol_selector_->set_items(std::move(symbols));
        symbol_selector_->set_selected_index(0);
        top_bar->append(symbol_selector_);

        account_ = nk::Label::create();
        top_bar->append(account_);
        root->append(top_bar);

        watchlist_ = std::make_unique<trading::WatchlistView>(model_);
        chart_panel_ = std::make_unique<trading::InstrumentChartPanel>();
        ticket_ = std::make_unique<trading::OrderTicket>();
        orders_ = std::make_unique<trading::OrdersView>(model_);
        positions_ = std::make_unique<trading::PositionsView>(model_);
        auto workspace = trading::build_workspace(watchlist_->widget(),
                                                  chart_panel_->widget(),
                                                  ticket_->widget(),
                                                  orders_->widget(),
                                                  positions_->widget());
        workspace->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        workspace->set_vertical_size_policy(nk::SizePolicy::Expanding);
        workspace->set_vertical_stretch(1);
        root->append(workspace);

        status_bar_ = nk::StatusBar::create();
        status_bar_->set_segments({feed_.status(), "", ""});
        status_bar_->set_trailing("No real orders");
        root->append(status_bar_);

        toasts_ = nk::ToastOverlay::create();
        auto scroll = nk::ScrollArea::create();
        scroll->set_h_scroll_policy(nk::ScrollPolicy::Never);
        scroll->set_content(root);
        auto surface = nk::ToolbarView::create();
        surface->set_content(scroll);
        toasts_->set_child(surface);
        window_.set_child(toasts_);

        connections_.emplace_back(
            symbol_selector_->on_selection_changed().connect([this](int index) {
                if (!syncing_selection_ && index >= 0) {
                    select_instrument(static_cast<std::size_t>(index));
                }
            }));
        connections_.emplace_back(ticket_->on_submit_requested().connect(
            [this](const trading::OrderRequest& request) { (void)submit_order(request); }));
        connections_.emplace_back(watchlist_->on_instrument_selected().connect(
            [this](std::size_t index) { select_instrument(index); }));
        connections_.emplace_back(
            orders_->on_cancel_requested().connect([this] { cancel_selected_order(); }));
    }

    void select_instrument(std::size_t index) {
        if (!model_->select_instrument(index)) {
            return;
        }
        syncing_selection_ = true;
        symbol_selector_->set_selected_index(static_cast<int>(index));
        watchlist_->set_selected_instrument(index);
        syncing_selection_ = false;
        refresh_selected_instrument(true);
        watchlist_->refresh();
    }

    void refresh_all() {
        refresh_selected_instrument(true);
        refresh_market();
    }

    void refresh_market() {
        const auto& instrument = *model_->selected_instrument();
        account_->set_text("Paper equity  " + trading::format_money(model_->equity()));
        status_bar_->set_segment(
            0, feed_.status() + (instrument.tradable ? "" : "  •  Trading paused"));
        status_bar_->set_segment(1, "Realized  " + trading::format_money(model_->realized(), true));
        status_bar_->set_segment(2,
                                 "Unrealized  " + trading::format_money(model_->floating(), true));
        watchlist_->refresh();
        orders_->refresh();
        positions_->refresh();
        refresh_selected_instrument(false);
    }

    void refresh_selected_instrument(bool reset_limit_price) {
        const auto* instrument = model_->selected_instrument();
        if (instrument == nullptr) {
            return;
        }
        chart_panel_->set_instrument(*instrument);
        ticket_->set_instrument(*instrument, reset_limit_price);
    }

    std::uint64_t submit_order(const trading::OrderRequest& request) {
        auto result = model_->submit_order(request);
        if (!result) {
            show_feedback(result.error(), true);
            return 0;
        }

        const auto& order = model_->orders().back();
        const std::string message = "Order " + std::to_string(result.value()) + " " +
                                    std::string(trading::order_status_name(order.status)) +
                                    "  •  " + std::string(trading::order_side_name(order.side)) +
                                    " " + trading::format_quantity(order.quantity) + " " +
                                    order.symbol;
        show_feedback(message, false);
        refresh_market();
        orders_->reveal_order(result.value());
        return result.value();
    }

    void cancel_selected_order() {
        const auto id = orders_->selected_order_id();
        if (!id) {
            show_feedback("Select an order to cancel.", true);
            return;
        }
        cancel_order_by_id(*id);
    }

    void cancel_order_by_id(std::uint64_t id) {
        if (!model_->cancel_order(id)) {
            show_feedback("Order " + std::to_string(id) + " is not a working order.", true);
            return;
        }
        show_feedback("Order " + std::to_string(id) + " cancelled in the simulation.", false);
        refresh_market();
        orders_->reveal_order(id);
    }

    void show_feedback(const std::string& message, bool error) {
        ticket_->set_feedback(message);
        toasts_->dismiss_all();
        toasts_->add_toast({
            .title = message,
            .action_label = {},
            .priority = error ? nk::ToastPriority::High : nk::ToastPriority::Normal,
            .timeout = std::chrono::milliseconds(5000),
        });
    }

    void save_screenshot(const std::filesystem::path& path) {
        (void)app_.event_loop().poll();
        (void)app_.event_loop().poll();
        auto result = window_.inspector().save_debug_screenshot_ppm_file(path.string());
        if (!result) {
            std::cerr << "trading_terminal: " << result.error() << '\n';
            screenshot_failed_ = true;
        }
    }

    void run_scripted_capture() {
        capturing_ = true;
        std::error_code error;
        std::filesystem::create_directories(*screenshot_dir_, error);
        if (error) {
            std::cerr << "trading_terminal: cannot create screenshot directory: " << error.message()
                      << '\n';
            app_.quit(1);
            return;
        }

        save_screenshot(*screenshot_dir_ / "terminal-initial.ppm");
        const std::uint64_t filled_order = submit_order(ticket_->request());
        ticket_->set_order_type(OrderType::Limit);
        const auto* instrument = model_->selected_instrument();
        ticket_->set_limit_price(instrument->ask / 2);
        const std::uint64_t working_order = submit_order(ticket_->request());
        cancel_order_by_id(working_order);
        save_screenshot(*screenshot_dir_ / "terminal-orders.ppm");

        if (feed_.mode() != Mode::Simulation) {
            watchlist_->show_trades();
            save_screenshot(*screenshot_dir_ / "terminal-trades.ppm");
        }

        if (filled_order == 0 || working_order == 0 || screenshot_failed_ ||
            orders_->selected_order_id() != working_order || !toasts_->current_toast() ||
            toasts_->current_toast()->title.find("Order " + std::to_string(working_order) +
                                                 " cancelled") == std::string::npos ||
            model_->orders().front().status != trading::OrderStatus::Filled ||
            model_->orders().back().status != trading::OrderStatus::Cancelled) {
            std::cerr << "trading_terminal smoke: FAILED\n";
            app_.quit(1);
            return;
        }
        std::cout << "trading_terminal smoke: filled order " << filled_order
                  << ", cancelled working order " << working_order << ", screenshots saved\n";
        app_.quit(0);
    }

    nk::Application& app_;
    nk::Window window_;
    std::shared_ptr<TradingModel> model_;
    trading::MarketFeed feed_;
    std::shared_ptr<nk::Label> account_;
    int attempts_ = 0;
    bool capturing_ = false;
    std::optional<std::filesystem::path> screenshot_dir_;
    nk::CallbackHandle market_timer_;
    bool screenshot_failed_ = false;
    bool syncing_selection_ = false;
    std::shared_ptr<nk::ComboBox> symbol_selector_;
    std::unique_ptr<trading::WatchlistView> watchlist_;
    std::unique_ptr<trading::InstrumentChartPanel> chart_panel_;
    std::unique_ptr<trading::OrderTicket> ticket_;
    std::unique_ptr<trading::OrdersView> orders_;
    std::unique_ptr<trading::PositionsView> positions_;
    std::shared_ptr<nk::StatusBar> status_bar_;
    std::shared_ptr<nk::ToastOverlay> toasts_;
    std::vector<nk::ScopedConnection> connections_;
};

} // namespace

int run_trading_terminal(int argc, char** argv) {
    try {
        auto options = feed_options(argc, argv);
        nk::Application app(argc, argv);
        TradingTerminalUI terminal(app, std::move(options), screenshot_directory(argc, argv));
        return terminal.run();
    } catch (const std::exception& error) {
        std::cerr << "trading_terminal: " << error.what() << '\n';
        return 1;
    }
}
