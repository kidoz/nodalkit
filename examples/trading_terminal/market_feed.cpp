#include "market_feed.h"

#include "trading_model.h"

#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <ios>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#ifdef TRADING_FEED
#include <stop_token>
#endif
#include <system_error>
#include <utility>

namespace trading {

MarketFeed::MarketFeed(FeedOptions options) : options_(std::move(options)) {
    if (mode() == Mode::Simulation) {
        status_ = "Deterministic simulation";
        return;
    }
#ifndef TRADING_FEED
    throw std::runtime_error("Live and replay require a build with -Dtrading_feed=enabled.");
#else
    if (mode() == Mode::Replay) {
        replay_.open(options_.file, std::ios::binary);
        if (!replay_) {
            throw std::runtime_error("Cannot open replay file.");
        }
        line_.resize(524288);
        read_next();
        if (next_.payload.empty()) {
            throw std::runtime_error("Empty or invalid replay file.");
        }
        // Begin at the first event rather than replaying the connection delay.
        start_ -= std::chrono::milliseconds(next_.elapsed);
        status_ = "Replay";
        return;
    }
    if (!options_.file.empty()) {
        if (std::filesystem::exists(options_.file)) {
            throw std::runtime_error("Recording already exists. Choose a new filename.");
        }
        record_.open(options_.file, std::ios::binary);
        if (!record_) {
            throw std::runtime_error("Cannot open recording for writing.");
        }
    }
    status_ = "Connecting to Hyperliquid";
    worker_ = std::jthread([this](std::stop_token stop) { receive(std::move(stop)); });
#endif
}

std::int64_t MarketFeed::elapsed() const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_).count();
}

#ifdef TRADING_FEED
void MarketFeed::read_next() {
    next_.payload.clear();
    if (!replay_.getline(line_.data(), static_cast<std::streamsize>(line_.size()))) {
        status_ =
            replay_.eof() && replay_.gcount() == 0 ? "Replay complete" : "Invalid replay file";
        return;
    }
    // getline counts a consumed delimiter but does not store it.
    const auto length = replay_.gcount() - (replay_.eof() ? 0 : 1);
    const std::string_view line(line_.data(), static_cast<std::size_t>(length));
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos || tab + 1 == line.size()) {
        status_ = "Invalid replay file";
        return;
    }
    std::int64_t time = 0;
    const auto result = std::from_chars(line_.data(), line_.data() + tab, time);
    if (result.ec != std::errc{} || result.ptr != line_.data() + tab || time < next_.elapsed ||
        time > 31536000000LL) {
        status_ = "Invalid replay file";
        return;
    }
    next_ = {.elapsed = time, .payload = std::string(line.substr(tab + 1))};
}

void MarketFeed::enqueue(std::string payload) {
    const std::scoped_lock lock(mutex_);
    if (pending_.size() >= 1024) {
        pending_.clear();
        pending_.push_back({.elapsed = elapsed(), .payload = "disconnect"});
    }
    pending_.push_back({.elapsed = elapsed(), .payload = std::move(payload)});
}
#endif

void MarketFeed::tick(TradingModel& model) {
    if (mode() == Mode::Simulation) {
        model.advance_market();
        return;
    }
#ifdef TRADING_FEED
    if (finished_) {
        return;
    }
    const auto now = elapsed();
    model.begin_tick(now);
    std::deque<Message> messages;
    if (mode() == Mode::Replay) {
        if (next_.payload.empty()) {
            model.disconnect();
            finished_ = true;
            return;
        }
        while (!next_.payload.empty() && next_.elapsed <= now && messages.size() < 512) {
            messages.push_back(std::move(next_));
            read_next();
        }
    } else {
        const std::scoped_lock lock(mutex_);
        messages.swap(pending_);
    }
    for (const auto& message : messages) {
        // Do not execute or record a backlog of old prices after UI suspension.
        if (mode() == Mode::Live && now - message.elapsed > 5000 &&
            message.payload != "disconnect" && message.payload != "unsupported") {
            continue;
        }
        if (record_.is_open()) {
            record_ << message.elapsed << '\t' << message.payload << '\n';
        }
        if (message.payload == "disconnect") {
            model.disconnect();
            connected_ = false;
            status_ =
                mode() == Mode::Live ? "Disconnected — reconnecting" : "Replay • disconnected";
        } else if (message.payload.starts_with("ping ")) {
            if (mode() == Mode::Live) {
                connected_ = true;
                status_ = "Hyperliquid • " + message.payload.substr(5) + " ms RTT";
            }
        } else if (message.payload == "unsupported") {
            status_ = "libcurl requires WSS support";
            finished_ = true;
            model.disconnect();
            return;
        } else {
            if (!apply_message(model, message.payload, message.elapsed)) {
                if (mode() == Mode::Replay) {
                    status_ = "Invalid replay data";
                    model.disconnect();
                    finished_ = true;
                    return;
                }
            } else if (mode() == Mode::Replay && !next_.payload.empty()) {
                status_ = "Replaying market data";
            }
        }
    }
    if (record_.is_open() && !record_.flush()) {
        recording_failed_ = true;
        record_.close();
    }
    if (recording_failed_) {
        status_ = "Recording failed";
    }
    model.expire_quotes(now);
#endif
}

} // namespace trading
