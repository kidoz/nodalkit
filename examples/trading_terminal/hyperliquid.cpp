#include "market_feed.h"
#include "trading_model.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <curl/curl.h>
#include <curl/easy.h>
#include <curl/system.h>
#include <curl/websockets.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace trading {
namespace {
using Json = nlohmann::json;
using namespace std::chrono_literals;

double number(const Json& value) {
    const auto& text = value.get_ref<const std::string&>();
    double amount = 0;
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, amount);
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(amount) || amount < 0 ||
        amount > 1e15) {
        throw std::invalid_argument("Invalid decimal");
    }
    return amount;
}

Price price(const Json& value) {
    const auto amount = number(value);
    if (amount < 0.00001 || amount > 1000000) {
        throw std::invalid_argument("Invalid quote");
    }
    return std::llround(amount * Dollar);
}

Level level(const Json& data) {
    const auto size = number(data.at("sz"));
    if (size == 0) {
        throw std::invalid_argument("Empty level");
    }
    return {.price = price(data.at("px")), .size = size};
}

Instrument& instrument(TradingModel& model, const Json& symbol) {
    auto* item = model.find_instrument_mut(symbol.get_ref<const std::string&>());
    if (!item || !item->crypto) {
        throw std::invalid_argument("Unknown symbol");
    }
    return *item;
}

void candle(TradingModel& model, const Json& data, bool snapshot) {
    auto& item = instrument(model, data.at("s"));
    const auto interval = std::ranges::find(Intervals, data.at("i").get<std::string>());
    if (interval == Intervals.end()) {
        throw std::invalid_argument("Unknown timeframe");
    }
    const Candle bar{
        .open = price(data.at("o")),
        .high = price(data.at("h")),
        .low = price(data.at("l")),
        .close = price(data.at("c")),
        .volume = number(data.at("v")),
        .time = data.at("t").get<std::int64_t>(),
    };
    if (bar.low > std::min(bar.open, bar.close) || bar.high < std::max(bar.open, bar.close) ||
        bar.time <= 0) {
        throw std::invalid_argument("Invalid candle");
    }
    auto& bars = interval == Intervals.begin()
                     ? item.candles
                     : item.history.at(static_cast<std::size_t>(interval - Intervals.begin() - 1));
    const auto found = std::ranges::lower_bound(bars, bar.time, {}, &Candle::time);
    if (found != bars.end() && found->time == bar.time) {
        if (!snapshot || bar.volume > found->volume) {
            *found = bar;
        }
    } else {
        bars.insert(found, bar);
        if (bars.size() > 96) {
            bars.erase(bars.begin());
        }
    }
}

std::vector<Level> levels(const Json& side, bool bids) {
    if (!side.is_array() || side.empty() || side.size() > 20) {
        throw std::invalid_argument("Invalid book");
    }
    std::vector<Level> result;
    for (const auto& entry : side) {
        const auto row = level(entry);
        if (!result.empty() &&
            (bids ? row.price >= result.back().price : row.price <= result.back().price)) {
            throw std::invalid_argument("Unsorted book");
        }
        result.push_back(row);
    }
    return result;
}

void trades(TradingModel& model, const Json& data) {
    if (!data.is_array()) {
        throw std::invalid_argument("Invalid trade list");
    }
    for (const auto& entry : data) {
        auto& item = instrument(model, entry.at("coin"));
        const auto& side = entry.at("side");
        if (side != "B" && side != "A") {
            throw std::invalid_argument("Invalid trade side");
        }
        const Trade trade{
            .fill = level(entry),
            .buy = side == "B",
            .time = entry.at("time").get<std::int64_t>(),
            .id = entry.at("tid").get<std::uint64_t>(),
        };
        if (trade.time <= 0 || (!item.trades.empty() && trade.time < item.trades.back().time) ||
            std::ranges::any_of(item.trades, [&](const Trade& previous) {
                return previous.time == trade.time && previous.id == trade.id;
            })) {
            continue;
        }
        if (item.last != 0 && item.last != trade.fill.price) {
            item.movement = trade.fill.price > item.last ? 1 : -1;
        }
        item.last = trade.fill.price;
        item.trades.push_back(trade);
        if (item.trades.size() > 100) {
            item.trades.erase(item.trades.begin());
        }
    }
}
} // namespace

bool apply_message(TradingModel& model, std::string_view payload, std::int64_t elapsed) {
    try {
        const auto frame = Json::parse(payload);
        const auto& channel = frame.at("channel");
        const auto& data = frame.at("data");
        if (channel == "post") {
            const auto& result = data.at("response").at("payload");
            if (result.at("type") != "candleSnapshot") {
                return false;
            }
            for (const auto& bar : result.at("data")) {
                candle(model, bar, true);
            }
        } else if (channel == "candle") {
            candle(model, data, false);
        } else if (channel == "trades") {
            trades(model, data);
        } else if (channel == "activeAssetCtx") {
            auto& item = instrument(model, data.at("coin"));
            const auto previous = price(data.at("ctx").at("prevDayPx"));
            item.volume = number(data.at("ctx").at("dayNtlVlm"));
            item.previous_close = previous;
        } else if (channel == "bbo" || channel == "l2Book") {
            auto& item = instrument(model, data.at("coin"));
            const auto time = data.at("time").get<std::int64_t>();
            if (time <= 0) {
                return false;
            }
            if (channel == "l2Book") {
                auto bids = levels(data.at("levels").at(0), true);
                auto asks = levels(data.at("levels").at(1), false);
                if (bids.front().price >= asks.front().price) {
                    return false;
                }
                model.quote(item, bids.front().price, asks.front().price, time, elapsed);
                item.bids = std::move(bids);
                item.asks = std::move(asks);
            } else {
                const auto& quotes = data.at("bbo");
                const auto bid = price(quotes.at(0).at("px"));
                const auto ask = price(quotes.at(1).at("px"));
                if (bid >= ask) {
                    return false;
                }
                model.quote(item, bid, ask, time, elapsed);
            }
        } else {
            return channel == "subscriptionResponse";
        }
        return true;
    } catch (const Json::exception&) {
        return false;
    } catch (const std::invalid_argument&) {
        return false;
    }
}

namespace {
bool send_json(CURL* socket, const Json& value) {
    const auto message = value.dump();
    std::size_t sent = 0;
    return curl_ws_send(socket, message.data(), message.size(), &sent, 0, CURLWS_TEXT) ==
               CURLE_OK &&
           sent == message.size();
}

bool subscribe(CURL* socket) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    constexpr std::array Minutes{1, 5, 15, 60, 240, 1440};
    static_assert(Minutes.size() == Intervals.size());
    int id = 0;
    for (const auto* symbol : Symbols) {
        for (const auto* type : {"bbo", "l2Book", "activeAssetCtx", "trades"}) {
            if (!send_json(socket,
                           {
                               {"method", "subscribe"},
                               {"subscription", {{"type", type}, {"coin", symbol}}},
                           })) {
                return false;
            }
        }
        for (std::size_t index = 0; index < Intervals.size(); ++index) {
            const Json subscription{
                {"type", "candle"},
                {"coin", symbol},
                {"interval", Intervals.at(index)},
            };
            const Json request{
                {"coin", symbol},
                {"interval", Intervals.at(index)},
                {"startTime", now - (96LL * 60000 * Minutes.at(index))},
                {"endTime", now},
            };
            const Json info{
                {"type", "info"},
                {"payload", {{"type", "candleSnapshot"}, {"req", request}}},
            };
            if (!send_json(socket, {{"method", "subscribe"}, {"subscription", subscription}}) ||
                !send_json(socket, {{"method", "post"}, {"id", ++id}, {"request", info}})) {
                return false;
            }
        }
    }
    return true;
}

int cancelled(void* data,
              curl_off_t /*download_total*/,
              curl_off_t /*downloaded*/,
              curl_off_t /*upload_total*/,
              curl_off_t /*uploaded*/) {
    return static_cast<std::stop_token*>(data)->stop_requested() ? 1 : 0;
}
} // namespace

void MarketFeed::receive(std::stop_token stop) {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        enqueue("unsupported");
        return;
    }
    auto delay = 1s;
    while (!stop.stop_requested()) {
        std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> socket(curl_easy_init(),
                                                                   curl_easy_cleanup);
        auto* handle = socket.get();
        if (!handle) {
            enqueue("unsupported");
            break;
        }
        curl_easy_setopt(handle, CURLOPT_URL, "wss://api.hyperliquid.xyz/ws");
        curl_easy_setopt(handle, CURLOPT_CONNECT_ONLY, 2L);
        curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, 7000L);
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, cancelled);
        curl_easy_setopt(handle, CURLOPT_XFERINFODATA, &stop);
        const auto connected = curl_easy_perform(handle);
        if (connected == CURLE_UNSUPPORTED_PROTOCOL) {
            enqueue("unsupported");
            break;
        }
        if (connected == CURLE_OK && subscribe(handle)) {
            std::array<char, 16384> buffer{};
            std::string message;
            auto ping = Clock::now() - 10s;
            bool waiting = false;
            while (!stop.stop_requested()) {
                const auto now = Clock::now();
                if (now - ping >= 10s) {
                    if (waiting || !send_json(handle, {{"method", "ping"}})) {
                        break;
                    }
                    ping = now;
                    waiting = true;
                }
                std::size_t count = 0;
                const curl_ws_frame* frame = nullptr;
                const auto code =
                    curl_ws_recv(handle, buffer.data(), buffer.size(), &count, &frame);
                if (code == CURLE_AGAIN) {
                    std::this_thread::sleep_for(20ms);
                    continue;
                }
                if (code != CURLE_OK || !frame ||
                    (static_cast<unsigned>(frame->flags) & CURLWS_CLOSE) != 0 ||
                    message.size() + count > 512000) {
                    break;
                }
                if ((static_cast<unsigned>(frame->flags) & CURLWS_TEXT) == 0) {
                    continue;
                }
                message.append(buffer.data(), count);
                if (frame->bytesleft != 0 ||
                    (static_cast<unsigned>(frame->flags) & CURLWS_CONT) != 0) {
                    continue;
                }
                // The application heartbeat is separate from WebSocket control frames.
                const auto heartbeat =
                    message.size() < 128 ? Json::parse(message, nullptr, false) : Json{};
                if (heartbeat.contains("channel") && heartbeat.at("channel") == "pong") {
                    enqueue("ping " +
                            std::to_string(
                                std::chrono::duration_cast<std::chrono::milliseconds>(now - ping)
                                    .count()));
                    waiting = false;
                    delay = 1s;
                } else if (message.find_first_of("\r\n") == std::string::npos) {
                    enqueue(std::move(message));
                }
                message.clear();
            }
            std::size_t sent = 0;
            (void)curl_ws_send(handle, nullptr, 0, &sent, 0, CURLWS_CLOSE);
        }
        socket.reset();
        enqueue("disconnect");
        const auto retry = Clock::now() + delay;
        while (!stop.stop_requested() && Clock::now() < retry) {
            std::this_thread::sleep_for(50ms);
        }
        delay = std::min(delay * 2, 30s);
    }
    curl_global_cleanup();
}
} // namespace trading
