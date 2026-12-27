#include "watchlist_view.h"

#include "trading_model.h"
#include "view_list_model.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iomanip>
#include <memory>
#include <nk/accessibility/role.h>
#include <nk/foundation/types.h>
#include <nk/model/abstract_list_model.h>
#include <nk/model/selection_model.h>
#include <nk/render/snapshot_context.h>
#include <nk/text/font.h>
#include <nk/ui_core/widget.h>
#include <nk/widgets/box.h>
#include <nk/widgets/data_table.h>
#include <nk/widgets/label.h>
#include <nk/widgets/list_view.h>
#include <nk/widgets/tab_bar.h>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace trading {
namespace {
class DepthView final : public nk::CanvasWidget {
public:
    explicit DepthView(std::shared_ptr<TradingModel> model) : model_(std::move(model)) {
        auto& accessible = ensure_accessible();
        accessible.set_role(nk::AccessibleRole::Image);
        accessible.set_name("Order book depth");
        draw_ = nk::ScopedConnection(on_draw().connect(
            [this](nk::SnapshotContext& ctx, nk::Rect rect) { draw(ctx, rect); }));
    }

    nk::SizeRequest measure(const nk::Constraints&) const override { return {260, 120, 340, 260}; }

private:
    void draw(nk::SnapshotContext& ctx, nk::Rect rect) const {
        const auto& item = *model_->selected_instrument();
        const auto text = theme_color("text-color");
        const auto muted = theme_color("muted-text-color");
        const nk::FontDescriptor font{.family = {}, .size = 12};
        if (!item.tradable || item.bids.empty() || item.asks.empty()) {
            ctx.add_text({rect.x + 10, rect.y + 8}, "Waiting for depth", muted, font);
            return;
        }
        const int rows = std::clamp(static_cast<int>((rect.height - 32) / 40), 0, 20);
        const auto count =
            std::min({static_cast<std::size_t>(rows), item.bids.size(), item.asks.size()});
        double maximum = 0;
        for (std::size_t i = 0; i < count; ++i) {
            maximum = std::max({maximum, item.asks.at(i).size, item.bids.at(i).size});
        }
        const auto middle = rect.y + static_cast<float>(count) * 20;
        ctx.add_text({rect.x + 10, middle + 6},
                     item.symbol + "    Spread   " +
                         format_price(item.asks.front().price - item.bids.front().price),
                     muted,
                     font);
        for (const bool bid : {false, true}) {
            const auto color =
                bid ? nk::Color::from_rgb(16, 164, 119) : nk::Color::from_rgb(228, 75, 92);
            for (std::size_t i = 0; i < count; ++i) {
                const auto& level = (bid ? item.bids : item.asks).at(i);
                const auto offset = static_cast<float>(i) * 20;
                const auto y = bid ? middle + 28 + offset : middle - 20 - offset;
                const auto width = static_cast<float>(level.size / maximum) * rect.width;
                ctx.add_color_rect({rect.right() - width, y, width, 19},
                                   {color.r, color.g, color.b, 0.19F});
                ctx.add_color_rect({rect.x, y, 3, 19}, color);
                ctx.add_text({rect.x + 10, y + 2}, bid ? "Bid" : "Ask", text, font);
                ctx.add_text(
                    {rect.x + rect.width * 0.25F, y + 2}, format_price(level.price), text, font);
                ctx.add_text(
                    {rect.x + rect.width * 0.66F, y + 2}, format_quantity(level.size), text, font);
            }
        }
    }

    std::shared_ptr<TradingModel> model_;
    nk::ScopedConnection draw_;
};

std::string trade_time(std::int64_t time) {
    const auto utc = std::chrono::hh_mm_ss(std::chrono::seconds(time / 1000 % 86400));
    std::ostringstream stream;
    stream << std::setfill('0') << std::setw(2) << utc.hours().count() << ':' << std::setw(2)
           << utc.minutes().count() << ':' << std::setw(2) << utc.seconds().count();
    return stream.str();
}

class TradeRow final : public nk::Widget {
public:
    explicit TradeRow(const Trade& trade) : trade_(trade) {}

    void snapshot(nk::SnapshotContext& ctx) const override {
        const auto rect = allocation();
        const auto text = theme_color("text-color");
        const auto color =
            trade_.buy ? nk::Color::from_rgb(16, 164, 119) : nk::Color::from_rgb(228, 75, 92);
        const nk::FontDescriptor font{.family = {}, .size = 12};
        ctx.add_color_rect({rect.x, rect.y, 3, rect.height}, color);
        ctx.add_color_rect({rect.x + 4, rect.y, 42, rect.height},
                           {color.r, color.g, color.b, 0.17F});
        ctx.add_text({rect.x + 11, rect.y + 2}, trade_.buy ? "Buy" : "Sell", text, font);
        ctx.add_text({rect.x + 54, rect.y + 2}, format_price(trade_.fill.price), text, font);
        ctx.add_text({rect.x + (rect.width * 0.49F), rect.y + 2},
                     format_quantity(trade_.fill.size),
                     text,
                     font);
        ctx.add_text({rect.right() - 58, rect.y + 2},
                     trade_time(trade_.time),
                     theme_color("muted-text-color"),
                     font);
    }

private:
    Trade trade_;
};

std::shared_ptr<nk::Box> make_panel(std::string_view title, std::shared_ptr<nk::Widget> child) {
    auto panel = nk::Box::create(nk::Orientation::Vertical, 7.0F);
    panel->append(nk::Label::create(std::string(title)));
    child->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    child->set_vertical_size_policy(nk::SizePolicy::Expanding);
    child->set_vertical_stretch(1);
    panel->append(std::move(child));
    return panel;
}

} // namespace

WatchlistView::WatchlistView(std::shared_ptr<TradingModel> model) : model_(std::move(model)) {
    instrument_rows_ = std::make_shared<ViewListModel>(
        [model = model_] { return model->instruments().size(); },
        [model = model_](std::size_t row) { return model->instruments()[row].symbol; });
    watchlist_table_ = nk::DataTable::create();
    watchlist_table_->ensure_accessible().set_name("Watchlist");
    watchlist_table_->set_model(instrument_rows_);
    watchlist_selection_ = std::make_shared<nk::SelectionModel>();
    watchlist_table_->set_selection_model(watchlist_selection_);
    watchlist_table_->set_row_height(29.0F);
    watchlist_table_->set_columns({
        {.id = "symbol",
         .title = "Symbol",
         .width = 64.0F,
         .text = [model = model_](const nk::AbstractListModel&,
                                  std::size_t row) { return model->instruments()[row].symbol; },
         .expand = 1.0F},
        {.id = "last",
         .title = "Last",
         .width = 96.0F,
         .text =
             [model = model_](const nk::AbstractListModel&, std::size_t row) {
                 const auto& item = model->instruments()[row];
                 if (!item.tradable || item.last == 0) {
                     return std::string("—");
                 }
                 return (item.movement > 0   ? "▲ "
                         : item.movement < 0 ? "▼ "
                                             : "  ") +
                        trading::format_price(item.last);
             },
         .less =
             [model = model_](const nk::AbstractListModel&, std::size_t a, std::size_t b) {
                 return model->instruments()[a].last < model->instruments()[b].last;
             }},
        {.id = "change",
         .title = "Change",
         .width = 74.0F,
         .text =
             [model = model_](const nk::AbstractListModel&, std::size_t row) {
                 const auto& item = model->instruments()[row];
                 return item.tradable && item.previous_close != 0 && item.last != 0
                            ? format_percent(item.last, item.previous_close)
                            : std::string("—");
             },
         .less =
             [model = model_](const nk::AbstractListModel&, std::size_t a, std::size_t b) {
                 const auto change = [](const Instrument& item) {
                     return item.previous_close == 0
                                ? 0.0
                                : static_cast<double>(item.last - item.previous_close) /
                                      static_cast<double>(item.previous_close);
                 };
                 return change(model->instruments()[a]) < change(model->instruments()[b]);
             }},
        {.id = "bid",
         .title = "Bid",
         .width = 84.0F,
         .text =
             [model = model_](const nk::AbstractListModel&, std::size_t row) {
                 const auto& item = model->instruments()[row];
                 return item.tradable ? format_price(item.bid) : std::string("—");
             },
         .less =
             [model = model_](const nk::AbstractListModel&, std::size_t a, std::size_t b) {
                 return model->instruments()[a].bid < model->instruments()[b].bid;
             }},
        {.id = "ask",
         .title = "Ask",
         .width = 84.0F,
         .text =
             [model = model_](const nk::AbstractListModel&, std::size_t row) {
                 const auto& item = model->instruments()[row];
                 return item.tradable ? format_price(item.ask) : std::string("—");
             },
         .less =
             [model = model_](const nk::AbstractListModel&, std::size_t a, std::size_t b) {
                 return model->instruments()[a].ask < model->instruments()[b].ask;
             }},
    });
    watchlist_selection_->set_current_row(0);
    watchlist_selection_->select(0);
    connections_.emplace_back(
        watchlist_selection_->on_current_changed().connect([this](std::size_t row) {
            if (!syncing_selection_ && row < model_->instruments().size()) {
                instrument_selected_.emit(row);
            }
        }));
    root_ = make_panel(model_->selected_instrument()->crypto ? "Watchlist  •  24h change"
                                                             : "Watchlist  •  SIM",
                       watchlist_table_);
    if (!model_->selected_instrument()->crypto) {
        return;
    }
    tabs_ = nk::TabBar::create();
    tabs_->append_tab("Order book");
    depth_ = std::make_shared<DepthView>(model_);
    tabs_->set_tab_page(0, depth_);
    const auto tape = nk::ListView::create();
    tape->ensure_accessible().set_name("Recent trades in UTC");
    tape->set_selection_model(std::make_shared<nk::SelectionModel>());
    const auto trade = [model = model_](std::size_t row) -> const Trade& {
        const auto& trades = model->selected_instrument()->trades;
        return trades.at(trades.size() - 1 - row);
    };
    trades_ = std::make_shared<ViewListModel>(
        [model = model_] { return model->selected_instrument()->trades.size(); },
        [trade](std::size_t row) {
            const auto& print = trade(row);
            return (print.buy ? "Buy " : "Sell ") + format_quantity(print.fill.size) + " at " +
                   format_price(print.fill.price) + ", " + trade_time(print.time) + " UTC";
        });
    tape->set_model(trades_);
    tape->set_row_height(27);
    tape->set_item_factory(
        [trade](std::size_t row) { return std::make_shared<TradeRow>(trade(row)); });
    tabs_->append_tab("Recent trades  •  UTC");
    tabs_->set_tab_page(1, tape);
    tabs_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    tabs_->set_vertical_stretch(1);
    tabs_->set_vertical_size_policy(nk::SizePolicy::Expanding);
    watchlist_table_->set_vertical_stretch(0);
    watchlist_table_->set_vertical_size_policy(nk::SizePolicy::Fixed);
    root_->append(tabs_);
}

void WatchlistView::refresh() {
    instrument_rows_->data_changed();
    if (depth_) {
        const auto& item = *model_->selected_instrument();
        depth_->ensure_accessible().set_value(item.tradable
                                                  ? item.symbol + " bid " + format_price(item.bid) +
                                                        ", ask " + format_price(item.ask)
                                                  : "Waiting for quotes");
        depth_->queue_canvas_redraw();
        if (item.trades.size() != trade_count_ || symbol_ != item.symbol) {
            trade_count_ = item.trades.size();
            symbol_ = item.symbol;
            trades_->rows_changed();
        } else if (!item.trades.empty() && item.trades.back().id != last_trade_id_) {
            trades_->data_changed();
        }
        last_trade_id_ = item.trades.empty() ? 0 : item.trades.back().id;
    }
}

void WatchlistView::show_trades() {
    if (tabs_) {
        tabs_->set_selected_index(1);
    }
}

void WatchlistView::set_selected_instrument(std::size_t index) {
    syncing_selection_ = true;
    watchlist_selection_->set_current_row(index);
    watchlist_selection_->select(index);
    syncing_selection_ = false;
}
} // namespace trading
