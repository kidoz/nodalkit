#include "loop_run.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <nk/debug/diagnostics.h>
#include <nk/runtime/event_loop.h>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace nk {

namespace {

class TraceHistory {
public:
    void append(TraceEvent event) {
        if (events_.size() < Capacity) {
            events_.push_back(std::move(event));
            return;
        }
        events_.at(oldest_) = std::move(event);
        oldest_ = (oldest_ + 1) % Capacity;
    }

    std::span<const TraceEvent> events() {
        // Only pay for a contiguous chronological view when diagnostics are read.
        if (oldest_ != 0) {
            std::ranges::rotate(events_, events_.begin() + static_cast<std::ptrdiff_t>(oldest_));
            oldest_ = 0;
        }
        return events_;
    }

    void clear() {
        events_.clear();
        oldest_ = 0;
    }

private:
    static constexpr std::size_t Capacity = 256;
    std::vector<TraceEvent> events_;
    std::size_t oldest_ = 0;
};

} // namespace

struct EventLoop::Impl {
    struct PostedTask {
        std::chrono::steady_clock::time_point queued_at;
        std::function<void()> callback;
        std::string source_label;
    };

    bool pumping = false; // Protected by task_queue->mutex through the final iteration.
    std::atomic<bool> running{false};
    std::atomic<int> exit_code{0};
    uint64_t next_handle_id = 1;

    std::chrono::steady_clock::time_point diagnostics_origin = std::chrono::steady_clock::now();

    // Posting handles share only this queue. Timers and idles stay owned and
    // destroyed by the EventLoop thread even when a worker is posting at exit.
    struct TaskQueue {
        std::deque<PostedTask> posted_tasks;
        std::mutex mutex;
        std::condition_variable work_available;
        bool accepting_tasks = true;
        std::function<void()> wake_handler;
    };

    std::shared_ptr<TaskQueue> task_queue = std::make_shared<TaskQueue>();

    struct TimerEntry {
        CallbackHandle handle;
        std::chrono::steady_clock::time_point fire_at;
        std::chrono::milliseconds interval; // 0 for one-shot
        std::shared_ptr<std::function<void()>> callback;
        std::string source_label;
        bool cancelled = false;
    };

    std::vector<TimerEntry> timers;

    struct IdleEntry {
        CallbackHandle handle;
        std::chrono::steady_clock::time_point queued_at;
        std::function<void()> callback;
        std::string source_label;
        bool cancelled = false;
    };

    std::deque<IdleEntry> idle_callbacks;
    TraceHistory trace_events;

    [[nodiscard]] CallbackHandle next_handle() { return {next_handle_id++}; }
};

namespace {

thread_local EventLoop* current_event_loop = nullptr;

double elapsed_ms(std::chrono::steady_clock::time_point start,
                  std::chrono::steady_clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

void append_trace_event(TraceHistory& trace_events,
                        std::chrono::steady_clock::time_point diagnostics_origin,
                        std::string name,
                        std::string category,
                        std::chrono::steady_clock::time_point start,
                        std::chrono::steady_clock::time_point end,
                        std::string detail = {},
                        std::string source_label = {}) {
    trace_events.append({
        .name = std::move(name),
        .category = std::move(category),
        .timestamp_ms = elapsed_ms(diagnostics_origin, start),
        .duration_ms = elapsed_ms(start, end),
        .detail = std::move(detail),
        .source_label = std::move(source_label),
    });
}

} // namespace

EventLoop::EventLoop() : impl_(std::make_unique<Impl>()) {
    if (!current_event_loop) {
        current_event_loop = this;
    }
}

EventLoop::~EventLoop() {
    std::deque<Impl::PostedTask> discarded;
    {
        std::lock_guard lock(impl_->task_queue->mutex);
        impl_->task_queue->accepting_tasks = false;
        impl_->task_queue->wake_handler = {};
        discarded.swap(impl_->task_queue->posted_tasks);
    }
    impl_->task_queue->work_available.notify_all();
    if (current_event_loop == this) {
        current_event_loop = nullptr;
    }
}

EventLoop* EventLoop::current() {
    return current_event_loop;
}

detail::LoopRun::LoopRun(EventLoop& loop, NativeLoop* native, std::function<void()> wake)
    : loop_(loop), native_(native) {
    std::unique_lock<std::mutex> binding;
    if (native_) {
        binding = std::unique_lock(native_->mutex_);
    }
    auto& state = *loop_.impl_;
    std::lock_guard lock(state.task_queue->mutex);
    if (state.pumping || (native_ && native_->loop_)) {
        throw std::logic_error("Event loop is already running");
    }
    if (native_) {
        native_->loop_ = &loop_;
        state.task_queue->wake_handler = std::move(wake);
    }
    state.exit_code = 0;
    state.pumping = true;
    state.running = true;
}

detail::LoopRun::~LoopRun() {
    if (native_) {
        std::lock_guard lock(native_->mutex_);
        native_->loop_ = nullptr;
    }
    auto& state = *loop_.impl_;
    std::lock_guard lock(state.task_queue->mutex);
    if (native_) {
        state.task_queue->wake_handler = {};
    }
    state.running = false;
    state.pumping = false;
}

int EventLoop::run() {
    detail::LoopRun run(*this);

    while (impl_->running) {
        poll();
        if (!impl_->running) {
            break;
        }

        std::unique_lock lock(impl_->task_queue->mutex);
        if (std::ranges::any_of(impl_->idle_callbacks,
                                [](const auto& idle) { return !idle.cancelled; })) {
            continue;
        }

        auto next_fire = std::chrono::steady_clock::time_point::max();
        for (const auto& timer : impl_->timers) {
            if (!timer.cancelled) {
                next_fire = std::min(next_fire, timer.fire_at);
            }
        }
        const auto has_work = [this] {
            return !impl_->running || !impl_->task_queue->posted_tasks.empty() ||
                   !impl_->task_queue->accepting_tasks;
        };
        if (next_fire == std::chrono::steady_clock::time_point::max()) {
            impl_->task_queue->work_available.wait(lock, has_work);
        } else {
            (void)impl_->task_queue->work_available.wait_until(lock, next_fire, has_work);
        }
    }

    return impl_->exit_code;
}

void EventLoop::quit(int exit_code) {
    {
        std::lock_guard lock(impl_->task_queue->mutex);
        impl_->exit_code = exit_code;
        impl_->running = false;
    }
    impl_->task_queue->work_available.notify_all();
    wake();
}

bool EventLoop::post(std::function<void()> task, std::string_view source_label) {
    {
        std::lock_guard lock(impl_->task_queue->mutex);
        if (!impl_->task_queue->accepting_tasks) {
            return false;
        }
        impl_->task_queue->posted_tasks.push_back({
            .queued_at = std::chrono::steady_clock::now(),
            .callback = std::move(task),
            .source_label = std::string(source_label),
        });
    }
    impl_->task_queue->work_available.notify_all();
    wake();
    return true;
}

EventLoop::TaskPoster EventLoop::task_poster(std::string_view source_label) const {
    return [weak = std::weak_ptr<Impl::TaskQueue>(impl_->task_queue),
            label = std::string(source_label)](std::function<void()> task) {
        if (auto impl = weak.lock()) {
            std::lock_guard lock(impl->mutex);
            if (impl->accepting_tasks) {
                impl->posted_tasks.push_back(
                    {std::chrono::steady_clock::now(), std::move(task), label});
                impl->work_available.notify_all();
                if (impl->wake_handler) {
                    impl->wake_handler();
                }
            }
        }
    };
}

void EventLoop::wake() {
    std::lock_guard lock(impl_->task_queue->mutex);
    if (impl_->task_queue->wake_handler) {
        impl_->task_queue->wake_handler();
    }
}

void EventLoop::set_wake_handler(std::function<void()> handler) {
    std::lock_guard lock(impl_->task_queue->mutex);
    impl_->task_queue->wake_handler = std::move(handler);
}

bool EventLoop::is_running() const {
    return impl_->running;
}

int EventLoop::exit_code() const {
    return impl_->exit_code;
}

CallbackHandle EventLoop::set_timeout(std::chrono::milliseconds delay,
                                      std::function<void()> callback,
                                      std::string_view source_label) {
    auto h = impl_->next_handle();
    impl_->timers.push_back({
        h,
        std::chrono::steady_clock::now() + delay,
        std::chrono::milliseconds{0},
        std::make_shared<std::function<void()>>(std::move(callback)),
        std::string(source_label),
        false,
    });
    return h;
}

CallbackHandle EventLoop::set_interval(std::chrono::milliseconds interval,
                                       std::function<void()> callback,
                                       std::string_view source_label) {
    auto h = impl_->next_handle();
    impl_->timers.push_back({
        h,
        std::chrono::steady_clock::now() + interval,
        interval,
        std::make_shared<std::function<void()>>(std::move(callback)),
        std::string(source_label),
        false,
    });
    return h;
}

void EventLoop::cancel(CallbackHandle handle) {
    for (auto& t : impl_->timers) {
        if (t.handle.id == handle.id) {
            t.cancelled = true;
        }
    }
    for (auto& idle : impl_->idle_callbacks) {
        if (idle.handle.id == handle.id) {
            idle.cancelled = true;
        }
    }
}

CallbackHandle EventLoop::add_idle(std::function<void()> callback, std::string_view source_label) {
    auto h = impl_->next_handle();
    impl_->idle_callbacks.push_back({
        h,
        std::chrono::steady_clock::now(),
        std::move(callback),
        std::string(source_label),
        false,
    });
    return h;
}

std::chrono::milliseconds EventLoop::poll_timeout(std::chrono::milliseconds maximum) const {
    using namespace std::chrono;
    auto timeout = std::max(maximum, milliseconds::zero());
    {
        std::lock_guard lock(impl_->task_queue->mutex);
        if (!impl_->task_queue->posted_tasks.empty()) {
            return milliseconds::zero();
        }
    }
    if (std::ranges::any_of(impl_->idle_callbacks,
                            [](const auto& idle) { return !idle.cancelled; })) {
        return milliseconds::zero();
    }
    const auto now = steady_clock::now();
    for (const auto& timer : impl_->timers) {
        if (timer.cancelled) {
            continue;
        }
        if (timer.fire_at <= now) {
            return milliseconds::zero();
        }
        timeout = std::min(timeout, ceil<milliseconds>(timer.fire_at - now));
    }
    return timeout;
}

bool EventLoop::poll() {
    bool did_work = false;
    const auto now = std::chrono::steady_clock::now();

    // Drain posted tasks.
    std::deque<Impl::PostedTask> tasks;
    {
        std::lock_guard lock(impl_->task_queue->mutex);
        tasks.swap(impl_->task_queue->posted_tasks);
    }
    for (auto& task : tasks) {
        const auto started_at = std::chrono::steady_clock::now();
        task.callback();
        const auto finished_at = std::chrono::steady_clock::now();
        append_trace_event(impl_->trace_events,
                           impl_->diagnostics_origin,
                           "posted-task",
                           "event-loop-task",
                           started_at,
                           finished_at,
                           "queued_ms=" + std::to_string(elapsed_ms(task.queued_at, started_at)),
                           task.source_label);
        did_work = true;
    }

    // Fire ready timers. Iterate a snapshot of the due timers: a callback may
    // schedule or cancel timers, or run a nested poll(), all of which mutate
    // impl_->timers and would invalidate live iterators. Each entry is
    // fenced (one-shots consumed, intervals parked at a far-future fire_at)
    // so a nested poll() cannot fire it again, then re-found by handle after
    // the callback so cancellation from inside a callback is honored.
    const auto find_timer = [](std::vector<Impl::TimerEntry>& timers, uint64_t id) {
        for (auto& t : timers) {
            if (t.handle.id == id) {
                return &t;
            }
        }
        return static_cast<Impl::TimerEntry*>(nullptr);
    };
    std::vector<Impl::TimerEntry> due;
    due.reserve(impl_->timers.size());
    for (const auto& t : impl_->timers) {
        if (!t.cancelled && now >= t.fire_at) {
            due.push_back(t);
        }
    }
    for (auto& firing : due) {
        auto* live = find_timer(impl_->timers, firing.handle.id);
        if (live == nullptr || live->cancelled || live->fire_at != firing.fire_at) {
            continue;
        }
        const bool is_interval = live->interval.count() > 0;
        live->fire_at = std::chrono::steady_clock::time_point::max();
        if (!is_interval) {
            live->cancelled = true;
        }
        const auto started_at = std::chrono::steady_clock::now();
        (*firing.callback)();
        const auto finished_at = std::chrono::steady_clock::now();
        append_trace_event(impl_->trace_events,
                           impl_->diagnostics_origin,
                           is_interval ? "interval" : "timeout",
                           "event-loop-timer",
                           started_at,
                           finished_at,
                           "lateness_ms=" + std::to_string(elapsed_ms(firing.fire_at, started_at)),
                           firing.source_label);
        did_work = true;
        if (auto* rearmed = find_timer(impl_->timers, firing.handle.id);
            rearmed != nullptr && is_interval && !rearmed->cancelled) {
            rearmed->fire_at = now + rearmed->interval;
        }
    }

    // Purge cancelled timers.
    std::erase_if(impl_->timers, [](const auto& t) { return t.cancelled; });

    // Run idle callbacks if nothing else happened.
    if (!did_work && !impl_->idle_callbacks.empty()) {
        // Leave unstarted entries visible to cancel(), including during nested
        // polls. Idles added by this batch wait for a later poll.
        auto& pending = impl_->idle_callbacks;
        const auto last_id = pending.back().handle.id;
        while (!pending.empty() && pending.front().handle.id <= last_id) {
            auto idle = std::move(pending.front());
            pending.pop_front();
            if (idle.cancelled) {
                continue;
            }
            const auto started_at = std::chrono::steady_clock::now();
            idle.callback();
            const auto finished_at = std::chrono::steady_clock::now();
            append_trace_event(impl_->trace_events,
                               impl_->diagnostics_origin,
                               "idle",
                               "event-loop-idle",
                               started_at,
                               finished_at,
                               "queued_ms=" +
                                   std::to_string(elapsed_ms(idle.queued_at, started_at)),
                               idle.source_label);
            did_work = true;
        }
    }

    return did_work;
}

std::span<const TraceEvent> EventLoop::debug_trace_events() const {
    return impl_->trace_events.events();
}

void EventLoop::clear_debug_trace_events() {
    impl_->trace_events.clear();
}

} // namespace nk
