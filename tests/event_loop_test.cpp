/// @file event_loop_test.cpp
/// @brief Tests for EventLoop timers, posted tasks, and reentrancy safety.

#include "../src/runtime/loop_run.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <future>
#include <nk/runtime/event_loop.h>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

TEST_CASE("The standalone pump resets its state after a failed task", "[event_loop]") {
    nk::EventLoop loop;
    loop.post([] { throw std::runtime_error("task failed"); });
    CHECK_THROWS_AS(loop.run(), std::runtime_error);
    CHECK_FALSE(loop.is_running());
    loop.post([&] {
        CHECK(loop.is_running());
        CHECK_THROWS_AS(loop.run(), std::logic_error);
        loop.quit(5);
    });
    CHECK(loop.run() == 5);
    CHECK_FALSE(loop.is_running());
}

TEST_CASE("Native pump deadlines follow work and worker shutdown across runs", "[event_loop]") {
    nk::EventLoop loop;
    nk::detail::NativeLoop binding;
    for (int code : {4, 17}) {
        {
            nk::detail::LoopRun run(loop, &binding);
            REQUIRE(binding.get() == &loop);
            CHECK(run.wait_timeout() == 8ms);
            loop.post([] {});
            CHECK(run.wait_timeout() == 0ms);
            CHECK(loop.poll());
            const auto deadline = loop.set_timeout(2ms, [] {});
            CHECK(run.wait_timeout() <= 2ms);
            loop.cancel(deadline);
            CHECK(run.wait_timeout() == 8ms);
            std::thread worker([&] { binding.request_quit(code); });
            worker.join();
            CHECK_FALSE(loop.is_running());
            CHECK(run.wait_timeout() == 0ms);
            CHECK_THROWS_AS(loop.run(), std::logic_error);
        }
        CHECK(binding.get() == nullptr);
        binding.request_quit(99);
        CHECK(loop.exit_code() == code);
    }
}

TEST_CASE("A native pump leaves new work queued after shutdown and detaches on exceptions",
          "[event_loop]") {
    nk::EventLoop loop;
    nk::detail::NativeLoop native;
    bool called = false;
    {
        nk::detail::LoopRun run(loop, &native);
        native.request_quit(3);
        loop.post([&] { called = true; });
        CHECK_FALSE(native.poll_if_running());
    }
    CHECK_FALSE(native.poll_if_running());
    CHECK_FALSE(called);
    const auto pump = [&] {
        nk::detail::LoopRun run(loop, &native);
        native.poll_if_running();
    };
    pump();
    REQUIRE(called);
    loop.post([] { throw std::runtime_error("task"); });
    CHECK_THROWS_AS(pump(), std::runtime_error);
    CHECK(native.get() == nullptr);
    CHECK_FALSE(loop.is_running());
    CHECK_NOTHROW(pump());
}

TEST_CASE("One-shot timers fire once per schedule", "[event_loop]") {
    nk::EventLoop loop;
    int fired = 0;

    (void)loop.set_timeout(0ms, [&] { ++fired; }, "test-timeout");
    loop.poll();
    loop.poll();
    REQUIRE(fired == 1);
}

TEST_CASE("Interval timers re-arm after each fire and stop when cancelled", "[event_loop]") {
    nk::EventLoop loop;
    int ticks = 0;

    // Scheduling can take longer than the interval. Poll only after each
    // deadline and check that each poll delivers exactly one tick.
    const auto handle = loop.set_interval(1ms, [&] { ++ticks; }, "test-interval");
    for (int expected = 1; expected <= 2; ++expected) {
        std::this_thread::sleep_for(2ms);
        REQUIRE(loop.poll());
        REQUIRE(ticks == expected);
    }

    loop.cancel(handle);
    std::this_thread::sleep_for(2ms);
    CHECK_FALSE(loop.poll());
    CHECK(ticks == 2);
}

TEST_CASE("Scheduling timers from a timer callback does not corrupt the timer list",
          "[event_loop]") {
    nk::EventLoop loop;
    std::vector<int> fired;

    // Pad the list with far-future timers so the callbacks appending timers
    // are likely to cross a vector growth boundary mid-poll.
    for (int i = 0; i < 100; ++i) {
        (void)loop.set_timeout(1h, [] {}, "pad");
    }
    (void)loop.set_timeout(
        0ms,
        [&] {
            fired.push_back(1);
            for (int i = 0; i < 200; ++i) {
                (void)loop.set_timeout(1h, [] {}, "scheduled-from-callback");
            }
            (void)loop.set_timeout(0ms, [&] { fired.push_back(2); }, "chained");
        },
        "scheduling");

    loop.poll();
    // Timers scheduled from a callback must not fire within the same poll.
    REQUIRE(fired == std::vector<int>{1});

    std::this_thread::sleep_for(2ms);
    loop.poll();
    REQUIRE(fired == std::vector<int>{1, 2});
}

TEST_CASE("Cancelling a pending timer from another timer's callback is honored", "[event_loop]") {
    nk::EventLoop loop;
    int canceller_ran = 0;
    int victim_ran = 0;
    nk::CallbackHandle victim{};

    (void)loop.set_timeout(
        0ms,
        [&] {
            ++canceller_ran;
            loop.cancel(victim);
        },
        "canceller");
    victim = loop.set_timeout(0ms, [&] { ++victim_ran; }, "victim");

    loop.poll();
    loop.poll();
    REQUIRE(canceller_ran == 1);
    REQUIRE(victim_ran == 0);
}

TEST_CASE("Cancelling the running interval from inside its callback stops re-arming",
          "[event_loop]") {
    nk::EventLoop loop;
    int ticks = 0;
    nk::CallbackHandle self{};

    self = loop.set_interval(
        1ms,
        [&] {
            ++ticks;
            loop.cancel(self);
        },
        "self-cancelling");
    loop.poll();
    std::this_thread::sleep_for(2ms);
    loop.poll();
    REQUIRE(ticks == 1);
}

TEST_CASE("Nested poll from a timer callback runs posted tasks without refiring the timer",
          "[event_loop]") {
    nk::EventLoop loop;
    int timer_ran = 0;
    int posted_ran = 0;

    (void)loop.set_timeout(
        0ms,
        [&] {
            ++timer_ran;
            loop.post([&] { ++posted_ran; }, "nested-post");
            loop.poll();
        },
        "nesting");

    loop.poll();
    REQUIRE(timer_ran == 1);
    REQUIRE(posted_ran == 1);
}

TEST_CASE("Posted tasks run before timers within a poll", "[event_loop]") {
    nk::EventLoop loop;
    std::vector<int> order;

    (void)loop.set_timeout(0ms, [&] { order.push_back(2); }, "timer");
    loop.post([&] { order.push_back(1); }, "task");
    loop.poll();

    REQUIRE(order == std::vector<int>{1, 2});
}

TEST_CASE("Task posters survive loop destruction and concurrent shutdown", "[event_loop][thread]") {
    auto loop = std::make_unique<nk::EventLoop>();
    const auto post = loop->task_poster("lifetime-test");
    int calls = 0;
    post([&] { ++calls; });
    loop->poll();
    REQUIRE(calls == 1);
    std::thread worker([post] {
        for (int i = 0; i < 1000; ++i) {
            post([] {});
        }
    });
    loop.reset();
    worker.join();
    post([&] { ++calls; });
    REQUIRE(calls == 1);
}

TEST_CASE("Both posting APIs invoke the registered wake handler", "[event_loop]") {
    nk::EventLoop loop;
    int wake_count = 0;
    loop.set_wake_handler([&] { ++wake_count; });

    loop.post([] {});
    REQUIRE(wake_count == 1);
    const auto post = loop.task_poster("wake-test");
    post([] {});
    REQUIRE(wake_count == 2);

    loop.set_wake_handler({});
    post([] {});
    REQUIRE(wake_count == 2);
    loop.poll();
}

TEST_CASE("Fallback run wakes for a task-poster callback and exits", "[event_loop][thread]") {
    nk::EventLoop loop;
    const auto post = loop.task_poster("fallback-wake-test");
    std::thread worker([post, &loop] {
        std::this_thread::sleep_for(10ms);
        post([&loop] { loop.quit(7); });
    });

    const int exit_code = loop.run();
    worker.join();
    REQUIRE(exit_code == 7);
}

TEST_CASE("Native wait respects ready work and timer cancellation", "[event_loop]") {
    nk::EventLoop loop;
    REQUIRE(loop.poll_timeout(8ms) == 8ms);
    REQUIRE(loop.poll_timeout(-1ms) == 0ms);

    const auto distant = loop.set_timeout(1h, [] {});
    REQUIRE(loop.poll_timeout(8ms) == 8ms);
    const auto due = loop.set_timeout(0ms, [] {});
    REQUIRE(loop.poll_timeout(8ms) == 0ms);
    loop.cancel(due);
    REQUIRE(loop.poll_timeout(8ms) == 8ms);

    const auto idle = loop.add_idle([] {});
    REQUIRE(loop.poll_timeout(8ms) == 0ms);
    loop.cancel(idle);
    REQUIRE(loop.poll_timeout(8ms) == 8ms);

    std::thread worker([post = loop.task_poster()] { post([] {}); });
    worker.join();
    REQUIRE(loop.poll_timeout(8ms) == 0ms);
    REQUIRE(loop.poll());
    REQUIRE(loop.poll_timeout(8ms) == 8ms);
    loop.cancel(distant);
}

TEST_CASE("Native wait shortens for the next timer without dispatching it", "[event_loop]") {
    nk::EventLoop loop;
    bool fired = false;
    const auto timer = loop.set_timeout(20ms, [&] { fired = true; });
    const auto timeout = loop.poll_timeout(1h);
    REQUIRE(timeout >= 0ms);
    REQUIRE(timeout <= 20ms);
    CHECK_FALSE(fired);
    loop.cancel(timer);
    REQUIRE(loop.poll_timeout(1h) == 1h);
}

TEST_CASE("A running interval is parked while a native wait is queried", "[event_loop]") {
    nk::EventLoop loop;
    int calls = 0;
    nk::CallbackHandle timer;
    timer = loop.set_interval(1ms, [&] {
        ++calls;
        CHECK(loop.poll_timeout(8ms) == 8ms);
        loop.cancel(timer);
    });
    std::this_thread::sleep_for(2ms);
    REQUIRE(loop.poll());
    CHECK(calls == 1);
    CHECK(loop.poll_timeout(8ms) == 8ms);
}

TEST_CASE("Fallback run dispatches idles queued by a posted task", "[event_loop]") {
    nk::EventLoop loop;
    loop.post([&] { (void)loop.add_idle([&] { loop.quit(7); }); });
    (void)loop.set_timeout(1s, [&] { loop.quit(99); });
    REQUIRE(loop.run() == 7);
}

TEST_CASE("A worker can stop a sleeping fallback loop directly", "[event_loop][thread]") {
    nk::EventLoop loop;
    std::promise<void> started;
    std::promise<void> returned;
    auto done = returned.get_future();
    loop.post([&] { started.set_value(); });
    bool needed_rescue = false;
    std::thread worker([&] {
        started.get_future().wait();
        std::this_thread::sleep_for(20ms);
        loop.quit(7);
        if (done.wait_for(1s) != std::future_status::ready) {
            needed_rescue = true;
            loop.post([] {});
        }
    });
    const int result = loop.run();
    returned.set_value();
    worker.join();
    CHECK(result == 7);
    CHECK_FALSE(needed_rescue);
}

TEST_CASE("Nested poll consumes another due interval only once", "[event_loop]") {
    nk::EventLoop loop;
    int calls = 0;
    (void)loop.set_timeout(0ms, [&] { loop.poll(); });
    (void)loop.set_interval(1ms, [&] { ++calls; });
    std::this_thread::sleep_for(3ms);
    loop.poll();
    REQUIRE(calls == 1);
}

TEST_CASE("Idles can cancel later callbacks in their batch", "[event_loop]") {
    nk::EventLoop loop;
    nk::CallbackHandle victim;
    std::vector<int> calls;
    (void)loop.add_idle([&] {
        calls.push_back(1);
        loop.cancel(victim);
        (void)loop.add_idle([&] { calls.push_back(3); });
        CHECK(loop.poll());
    });
    victim = loop.add_idle([&] { calls.push_back(2); });
    CHECK(loop.poll());
    CHECK(calls == std::vector<int>{1, 3});
    CHECK_FALSE(loop.poll());
}

TEST_CASE("An interval retains its registered callable", "[event_loop]") {
    nk::EventLoop loop;
    int count = 0;
    auto timer = loop.set_interval(1ms, [i = 0, &count]() mutable { count = ++i; });
    for (int tick = 1; tick <= 3; ++tick) {
        std::this_thread::sleep_for(3ms);
        REQUIRE(loop.poll());
        CHECK(count == tick);
    }
    loop.cancel(timer);
}

TEST_CASE("Trace history keeps the newest events in order across wraps", "[event_loop]") {
    nk::EventLoop loop;
    const auto post_batch = [&](int first, int end) {
        for (int i = first; i < end; ++i) {
            REQUIRE(loop.post([] {}, std::to_string(i)));
        }
        REQUIRE(loop.poll());
    };
    post_batch(0, 600);
    const auto events = loop.debug_trace_events();
    REQUIRE(events.size() == 256);
    for (std::size_t i = 0; i < events.size(); ++i) {
        CHECK(events[i].source_label == std::to_string(344 + i));
    }
    CHECK(loop.debug_trace_events().data() == events.data());
    post_batch(600, 603);
    CHECK(loop.debug_trace_events().front().source_label == "347");
    CHECK(loop.debug_trace_events().back().source_label == "602");
    post_batch(603, 605);
    loop.clear_debug_trace_events();
    CHECK(loop.debug_trace_events().empty());
    post_batch(605, 606);
    REQUIRE(loop.debug_trace_events().size() == 1);
    CHECK(loop.debug_trace_events().front().source_label == "605");
}
