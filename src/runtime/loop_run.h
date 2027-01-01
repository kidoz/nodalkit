#pragma once

#include <chrono>
#include <functional>
#include <mutex>
#include <nk/runtime/event_loop.h>

namespace nk::detail {

/// The backend owns this binding. Only the pump thread reads get(); worker
/// quit requests synchronize with attachment and teardown of the borrowed loop.
class NativeLoop {
public:
    [[nodiscard]] EventLoop* get() const { return loop_; }

    // Native input may request shutdown after a wait has already begun.
    // Leave queued work for the next run when the pump is stopping.
    bool poll_if_running() const { return loop_ && loop_->is_running() && loop_->poll(); }

    void request_quit(int code) {
        std::lock_guard lock(mutex_);
        if (loop_) {
            loop_->quit(code);
        }
    }

private:
    friend class LoopRun;
    std::mutex mutex_;
    EventLoop* loop_ = nullptr;
};

/// One lifecycle for the standalone pump and all native pumps.
class LoopRun {
public:
    explicit LoopRun(EventLoop& loop,
                     NativeLoop* native = nullptr,
                     std::function<void()> wake = {});
    ~LoopRun();

    // Both polling backends need a bounded native housekeeping interval.
    // Posted work and earlier timer deadlines take priority.
    [[nodiscard]] std::chrono::milliseconds wait_timeout() const {
        return loop_.is_running() ? loop_.poll_timeout(std::chrono::milliseconds(8))
                                  : std::chrono::milliseconds::zero();
    }

    LoopRun(const LoopRun&) = delete;
    LoopRun& operator=(const LoopRun&) = delete;

private:
    EventLoop& loop_;
    NativeLoop* native_;
};

} // namespace nk::detail
