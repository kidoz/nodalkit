#include "trading_model.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace trading {

namespace {

std::uint32_t next_random(std::uint32_t& state) {
    state = (state * 1664525U) + 1013904223U;
    return state;
}

Instrument make_instrument(std::string symbol,
                           std::string name,
                           Price starting_price,
                           Price previous_close,
                           std::uint32_t seed) {
    Instrument instrument;
    instrument.symbol = std::move(symbol);
    instrument.name = std::move(name);
    instrument.previous_close = previous_close * Cent;
    instrument.tradable = true;
    Price price = starting_price * Cent;
    for (int index = 0; index < 64; ++index) {
        const Price open = price;
        const Price movement = static_cast<Price>(next_random(seed) % 61U) - 30;
        const Price close = std::max<Price>(Dollar, open + movement * Cent);
        const Price high =
            std::max(open, close) + static_cast<Price>(next_random(seed) % 17U) * Cent;
        const Price low = std::max<Price>(
            Cent, std::min(open, close) - static_cast<Price>(next_random(seed) % 17U) * Cent);
        const double volume = 1000 + (next_random(seed) % 9000U);
        instrument.candles.push_back({open, high, low, close, volume});
        price = close;
    }

    instrument.last = price;
    instrument.bid = price - 2 * Cent;
    instrument.ask = price + 2 * Cent;
    instrument.volume = 250000 + (next_random(seed) % 500000U);
    return instrument;
}

std::uint64_t price_magnitude(Price price) {
    if (price >= 0) {
        return static_cast<std::uint64_t>(price);
    }
    return static_cast<std::uint64_t>(-(price + 1)) + 1;
}

} // namespace

const std::vector<Candle>& Instrument::series(std::size_t interval) const {
    return interval == 0 ? candles : history.at(interval - 1);
}

TradingModel::TradingModel(bool crypto) {
    if (crypto) {
        for (auto symbol : Symbols) {
            auto& instrument = instruments_.emplace_back();
            instrument.symbol = symbol;
            instrument.name = "Perpetual";
            instrument.crypto = true;
        }
        return;
    }
    instruments_.push_back(make_instrument("NODA", "Nodal Systems", 18450, 18320, 0x11111111U));
    instruments_.push_back(make_instrument("ORBT", "Orbit Networks", 9275, 9340, 0x22222222U));
    instruments_.push_back(make_instrument("LUMN", "Lumenworks", 14620, 14480, 0x33333333U));
    instruments_.push_back(
        make_instrument("ATLS", "Atlas Semiconductor", 23890, 24010, 0x44444444U));
}

std::span<const Instrument> TradingModel::instruments() const {
    return instruments_;
}

std::span<const Order> TradingModel::orders() const {
    return orders_;
}

std::span<const Position> TradingModel::positions() const {
    return positions_;
}

std::size_t TradingModel::selected_index() const {
    return selected_index_;
}

const Instrument* TradingModel::selected_instrument() const {
    return selected_index_ < instruments_.size() ? &instruments_[selected_index_] : nullptr;
}

const Instrument* TradingModel::find_instrument(std::string_view symbol) const {
    const auto iterator = std::ranges::find(instruments_, symbol, &Instrument::symbol);
    return iterator == instruments_.end() ? nullptr : &*iterator;
}

Instrument* TradingModel::find_instrument_mut(std::string_view symbol) {
    const auto iterator = std::ranges::find(instruments_, symbol, &Instrument::symbol);
    return iterator == instruments_.end() ? nullptr : &*iterator;
}

const Position* TradingModel::find_position(std::string_view symbol) const {
    const auto iterator = std::ranges::find(positions_, symbol, &Position::symbol);
    return iterator == positions_.end() ? nullptr : &*iterator;
}

bool TradingModel::select_instrument(std::size_t index) {
    if (index >= instruments_.size()) {
        return false;
    }
    selected_index_ = index;
    return true;
}

void TradingModel::disconnect() {
    for (auto& item : instruments_) {
        item.tradable = false;
        item.bids.clear();
        item.asks.clear();
    }
}

void TradingModel::begin_tick(std::int64_t now) {
    expire_quotes(now);
    for (auto& item : instruments_) {
        item.movement = 0;
    }
}

void TradingModel::expire_quotes(std::int64_t now) {
    for (auto& item : instruments_) {
        if (item.crypto && now - item.received > 5000) {
            item.tradable = false;
        }
    }
}

void TradingModel::quote(
    Instrument& item, Price bid, Price ask, std::int64_t time, std::int64_t received) {
    if (time <= item.quote_time || bid <= 0 || ask <= bid) {
        return;
    }
    item.quote_time = time;
    item.received = received;
    item.bid = bid;
    item.ask = ask;
    item.tradable = true;
    ++market_revision_;
    match_orders();
}

void TradingModel::advance_market() {
    if (instruments_.front().crypto) {
        return;
    }
    ++market_revision_;
    for (auto& instrument : instruments_) {
        const Price movement = static_cast<Price>(next_random(random_state_) % 15U) - 7;
        instrument.movement = static_cast<int>(movement > 0) - static_cast<int>(movement < 0);
        instrument.last = std::max<Price>(Dollar, instrument.last + movement * Cent);
        instrument.bid = instrument.last - 2 * Cent;
        instrument.ask = instrument.last + 2 * Cent;
        const auto trade_volume = 10 + (next_random(random_state_) % 190U);
        instrument.volume += trade_volume;

        auto& candle = instrument.candles.back();
        candle.close = instrument.last;
        candle.high = std::max(candle.high, instrument.last);
        candle.low = std::min(candle.low, instrument.last);
        candle.volume += trade_volume;

        if (market_revision_ % 8 == 0) {
            instrument.candles.push_back(
                {instrument.last, instrument.last, instrument.last, instrument.last, 0});
            if (instrument.candles.size() > 96) {
                instrument.candles.erase(instrument.candles.begin());
            }
        }
    }

    match_orders();
}

void TradingModel::match_orders() {
    bool order_changed = false;
    for (auto& order : orders_) {
        if (order.status != OrderStatus::Working || order.type != OrderType::Limit) {
            continue;
        }
        const auto* instrument = find_instrument(order.symbol);
        if (instrument == nullptr || !instrument->tradable) {
            continue;
        }
        if (order.side == OrderSide::Buy && order.limit_price >= instrument->ask) {
            fill_order(order, instrument->ask);
            order_changed = true;
        } else if (order.side == OrderSide::Sell && order.limit_price <= instrument->bid) {
            fill_order(order, instrument->bid);
            order_changed = true;
        }
    }
    if (order_changed) {
        ++order_revision_;
    }
}

nk::Result<std::uint64_t> TradingModel::submit_order(const OrderRequest& request) {
    auto* instrument = find_instrument_mut(request.symbol);
    if (instrument == nullptr) {
        return nk::Unexpected<std::string>("Unknown instrument: " + request.symbol);
    }
    if (!instrument->tradable) {
        return nk::Unexpected<std::string>("Waiting for a fresh quote.");
    }
    if (!std::isfinite(request.quantity) || request.quantity < 0.00001 ||
        request.quantity > 1000000 ||
        std::round(request.quantity * 100000) / 100000 != request.quantity) {
        return nk::Unexpected<std::string>(
            "Use a positive quantity with at most five decimal places.");
    }
    if (request.type == OrderType::Limit &&
        (request.limit_price <= 0 || request.limit_price > 1000000 * Dollar)) {
        return nk::Unexpected<std::string>("Limit price must be positive and at most $1,000,000.");
    }

    Order order{
        .id = next_order_id_,
        .symbol = request.symbol,
        .side = request.side,
        .type = request.type,
        .quantity = request.quantity,
        .limit_price = request.type == OrderType::Limit ? request.limit_price : 0,
    };
    const auto quote_price = order.side == OrderSide::Buy ? instrument->ask : instrument->bid;
    const bool crosses = order.side == OrderSide::Buy ? order.limit_price >= quote_price
                                                      : order.limit_price <= quote_price;
    const bool immediate = order.type == OrderType::Market || crosses;
    if (!affordable(order, immediate ? quote_price : order.limit_price)) {
        return nk::Unexpected<std::string>("Insufficient paper buying power.");
    }
    ++next_order_id_;
    orders_.push_back(order);
    auto& submitted = orders_.back();

    if (immediate) {
        fill_order(submitted, quote_price);
    }
    ++order_revision_;
    return submitted.id;
}

bool TradingModel::cancel_order(std::uint64_t id) {
    const auto iterator = std::ranges::find(orders_, id, &Order::id);
    if (iterator == orders_.end() || iterator->status != OrderStatus::Working) {
        return false;
    }
    iterator->status = OrderStatus::Cancelled;
    ++order_revision_;
    return true;
}

std::uint64_t TradingModel::market_revision() const {
    return market_revision_;
}

std::uint64_t TradingModel::order_revision() const {
    return order_revision_;
}

std::uint64_t TradingModel::position_revision() const {
    return position_revision_;
}

double TradingModel::unrealized(const Position& position) const {
    const auto* item = find_instrument(position.symbol);
    if (!item || position.quantity == 0) {
        return 0;
    }
    const auto mark = position.quantity > 0 ? item->bid : item->ask;
    return static_cast<double>(mark - position.average_price) * position.quantity / Dollar;
}

double TradingModel::realized() const {
    double sum = 0;
    for (const auto& position : positions_) {
        sum += position.realized;
    }
    return sum;
}

double TradingModel::floating() const {
    double sum = 0;
    for (const auto& position : positions_) {
        sum += unrealized(position);
    }
    return sum;
}

double TradingModel::equity() const {
    return 100000.0 + realized() + floating();
}

bool TradingModel::affordable(const Order& order, Price price) const {
    double net = order.side == OrderSide::Buy ? order.quantity : -order.quantity;
    double exposure = 0;
    for (const auto& position : positions_) {
        if (position.symbol == order.symbol) {
            net += position.quantity;
            if (std::abs(net) <= std::abs(position.quantity)) {
                return true;
            }
        } else {
            const auto* item = find_instrument(position.symbol);
            exposure += std::abs(position.quantity) *
                        static_cast<double>(position.quantity > 0 ? item->bid : item->ask);
        }
    }
    return exposure + std::abs(net) * static_cast<double>(price) <= equity() * Dollar;
}

void TradingModel::fill_order(Order& order, Price execution_price) {
    if (!affordable(order, execution_price)) {
        order.status = OrderStatus::Cancelled;
        return;
    }
    order.average_fill_price = execution_price;
    order.status = OrderStatus::Filled;

    const double delta = order.side == OrderSide::Buy ? order.quantity : -order.quantity;
    auto iterator = std::ranges::find(positions_, order.symbol, &Position::symbol);
    if (iterator == positions_.end()) {
        positions_.push_back({order.symbol, delta, execution_price});
        ++position_revision_;
        return;
    }

    auto& position = *iterator;
    const double previous = position.quantity;
    const double net = std::round((previous + delta) * 100000) / 100000;
    if (previous == 0 || ((previous > 0) == (delta > 0))) {
        position.average_price =
            std::llround(((static_cast<double>(position.average_price) * previous) +
                          (static_cast<double>(execution_price) * delta)) /
                         net);
    } else {
        const double closed = std::min(std::abs(previous), order.quantity);
        position.realized += static_cast<double>(execution_price - position.average_price) *
                             std::copysign(closed, previous) / Dollar;
        if (net == 0) {
            position.average_price = 0;
        } else if ((net > 0) != (previous > 0)) {
            position.average_price = execution_price;
        }
    }
    position.quantity = net;
    ++position_revision_;
}

std::string format_percent(Price current, Price previous) {
    if (previous == 0) {
        return "0.00%";
    }
    const double change =
        (static_cast<double>(current - previous) * 100.0) / static_cast<double>(previous);
    std::ostringstream stream;
    stream << (change >= 0.0 ? "+" : "") << std::fixed << std::setprecision(2) << change << '%';
    return stream.str();
}

std::string format_quantity(double quantity) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(5) << quantity;
    auto text = stream.str();
    text.erase(text.find_last_not_of('0') + 1);
    if (text.back() == '.') {
        text.pop_back();
    }
    return text;
}

std::string format_money(double amount, bool sign) {
    std::ostringstream stream;
    stream << (amount < 0 ? "-$"
               : sign     ? "+$"
                          : "$")
           << std::fixed << std::setprecision(2) << std::abs(amount);
    return stream.str();
}

std::string format_volume(double volume) {
    std::ostringstream stream;
    if (volume >= 1000000) {
        stream << std::fixed << std::setprecision(2) << volume / 1000000.0 << "M";
    } else if (volume >= 1000) {
        stream << std::fixed << std::setprecision(1) << volume / 1000.0 << "K";
    } else {
        return format_quantity(volume);
    }
    return stream.str();
}

std::string format_price(Price price) {
    const auto magnitude = price_magnitude(price);
    std::ostringstream stream;
    stream << (price < 0 ? "-$" : "$") << (magnitude / Dollar) << '.' << std::setw(5)
           << std::setfill('0') << (magnitude % Dollar);
    auto text = stream.str();
    while (text.back() == '0' && text.size() - text.find('.') > 3) {
        text.pop_back();
    }
    return text;
}

std::string format_signed_price(Price price) {
    return price >= 0 ? "+" + format_price(price) : format_price(price);
}

std::string_view order_side_name(OrderSide side) {
    return side == OrderSide::Buy ? "Buy" : "Sell";
}

std::string_view order_type_name(OrderType type) {
    return type == OrderType::Market ? "Market" : "Limit";
}

std::string_view order_status_name(OrderStatus status) {
    switch (status) {
    case OrderStatus::Working:
        return "Working";
    case OrderStatus::Filled:
        return "Filled";
    case OrderStatus::Cancelled:
        return "Cancelled";
    }
    return "Unknown";
}

} // namespace trading
