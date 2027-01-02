#pragma once

/// @file event_loop.h
/// @brief Main event loop for the NodalKit application runtime.

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <nk/debug/diagnostics.h>
#include <span>
#include <string_view>

namespace nk {

namespace detail {
class LoopRun;
} // namespace detail

/// Opaque handle for a scheduled timer or idle callback.
struct CallbackHandle {
    uint64_t id = 0;

    [[nodiscard]] bool valid() const { return id != 0; }
};

/// The central event loop. Processes platform events, timers, idle
/// callbacks, and posted tasks. One EventLoop per Application.
/// Create, dispatch, schedule timers and destroy the loop on its owning thread.
/// Use a TaskPoster for work that may outlive the loop.
class EventLoop {
public:
    using TaskPoster = std::function<void(std::function<void()>)>;

    /// Return the EventLoop bound to the current thread, if any.
    [[nodiscard]] static EventLoop* current();

    EventLoop();
    ~EventLoop();

    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    /// Run the loop until quit() is called. Returns the exit code.
    /// Throws std::logic_error on a nested run. Use poll() for nested dispatch.
    int run();

    /// Request the loop to stop, including when driven by Application::run().
    /// Thread-safe. The current iteration finishes first.
    void quit(int exit_code = 0);

    /// Thread-safe while the loop is alive. True means the queue accepted
    /// the task. Shutdown can still prevent delivery.
    /// Returns false when the loop is no longer accepting tasks.
    bool post(std::function<void()> task, std::string_view source_label = {});

    /// A thread-safe posting handle that becomes a no-op after loop destruction.
    /// The handle returns void and drops work if the queue has closed.
    /// Capture a weak receiver if the target may disappear before dispatch.
    [[nodiscard]] TaskPoster task_poster(std::string_view source_label = {}) const;

    /// Schedule a one-shot timer.
    [[nodiscard]] CallbackHandle set_timeout(std::chrono::milliseconds delay,
                                             std::function<void()> callback,
                                             std::string_view source_label = {});

    /// Schedule a repeating timer.
    [[nodiscard]] CallbackHandle set_interval(std::chrono::milliseconds interval,
                                              std::function<void()> callback,
                                              std::string_view source_label = {});

    /// Cancel a previously scheduled timer or idle callback.
    void cancel(CallbackHandle handle);

    /// Schedule a callback to run when the loop is idle.
    [[nodiscard]] CallbackHandle add_idle(std::function<void()> callback,
                                          std::string_view source_label = {});

    /// Dispatch pending loop work on the owning thread without blocking.
    /// Returns true if work ran. Native window-system events still require
    /// Application::run() or dispatch by the embedding application.
    bool poll();

    /// Bound a native event wait by the next scheduled work, up to maximum.
    /// Returns zero for queued tasks, uncancelled idles, or due timers.
    /// Positive waits round up to milliseconds; negative maximums become zero.
    /// Call on the owning loop thread. Does not dispatch callbacks.
    [[nodiscard]] std::chrono::milliseconds poll_timeout(std::chrono::milliseconds maximum) const;

    /// Wake the event loop from another thread. Thread-safe.
    /// Used by EventLoop::post() and platform backends.
    void wake();

    /// Install the platform backend's wake callback. The callback is invoked
    /// after work is queued and is cleared when the native loop exits. It must
    /// return without calling back into this EventLoop.
    void set_wake_handler(std::function<void()> handler);

    /// Whether run() or a native application loop is running and has not been asked to quit.
    [[nodiscard]] bool is_running() const;

    /// The exit code set by quit().
    [[nodiscard]] int exit_code() const;

    /// Up to 256 recent task, timer, and idle events, oldest first.
    /// The view is valid until the loop records another event or clears its history.
    [[nodiscard]] std::span<const TraceEvent> debug_trace_events() const;

    /// Clear retained runtime trace events.
    void clear_debug_trace_events();

private:
    friend class detail::LoopRun;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace nk
