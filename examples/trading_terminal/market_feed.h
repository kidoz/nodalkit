#pragma once

#include "trading_model.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#ifdef TRADING_FEED
#include <stop_token>
#include <thread>
#endif
#include <vector>

namespace trading {

enum class Mode : std::uint8_t { Simulation, Live, Replay };

struct FeedOptions {
    Mode mode = Mode::Simulation;
    std::filesystem::path file;
};

class MarketFeed {
public:
    explicit MarketFeed(FeedOptions options);
    void tick(TradingModel& model);

    [[nodiscard]] Mode mode() const { return options_.mode; }

    [[nodiscard]] const std::string& status() const { return status_; }

    [[nodiscard]] bool connected() const { return connected_; }

    [[nodiscard]] bool finished() const { return finished_; }

private:
    struct Message {
        std::int64_t elapsed = 0;
        std::string payload;
    };

    using Clock = std::chrono::steady_clock;
    [[nodiscard]] std::int64_t elapsed() const;
    FeedOptions options_;
    Clock::time_point start_ = Clock::now();
    std::string status_;
    bool finished_ = false;
    bool connected_ = false;
#ifdef TRADING_FEED
    void read_next();
    void receive(std::stop_token stop);
    void enqueue(std::string payload);
    std::ifstream replay_;
    std::vector<char> line_;
    std::ofstream record_;
    Message next_;
    bool recording_failed_ = false;
    std::mutex mutex_;
    std::deque<Message> pending_;
    // Join the producer before destroying its queue and mutex.
    std::jthread worker_;
#endif
};

#ifdef TRADING_FEED
bool apply_message(TradingModel& model, std::string_view payload, std::int64_t elapsed);
#endif

} // namespace trading
