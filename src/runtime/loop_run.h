#pragma once

#include <functional>
#include <mutex>
#include <nk/runtime/event_loop.h>

namespace nk::detail {

/// The backend owns this binding. Only the pump thread reads get(); worker
/// quit requests synchronize with attachment and teardown of the borrowed loop.
class NativeLoop {
public:
    [[nodiscard]] EventLoop* get() const { return loop_; }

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

    LoopRun(const LoopRun&) = delete;
    LoopRun& operator=(const LoopRun&) = delete;

private:
    EventLoop& loop_;
    NativeLoop* native_;
};

} // namespace nk::detail
