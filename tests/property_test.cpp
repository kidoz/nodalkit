/// @file property_test.cpp
/// @brief Tests for Property<T> and bindings.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <nk/foundation/property.h>
#include <string>
#include <thread>

TEST_CASE("Property get and set update the value", "[property]") {
    nk::Property<int> prop{10};
    REQUIRE(prop.get() == 10);

    prop.set(20);
    REQUIRE(prop.get() == 20);
}

TEST_CASE("Property emits only when the value changes", "[property]") {
    nk::Property<std::string> prop{"hello"};
    std::string last;

    auto conn = prop.on_changed().connect([&](const std::string& v) { last = v; });

    prop.set("world");
    REQUIRE(last == "world");

    last.clear();
    prop.set("world");
    REQUIRE(last.empty());
}

TEST_CASE("Property supports implicit read access", "[property]") {
    nk::Property<int> prop{42};
    int v = prop;
    REQUIRE(v == 42);
}

TEST_CASE("Property one-way binding tracks the source", "[property]") {
    nk::Property<int> source{1};
    nk::Property<int> target{0};

    auto binding = target.bind_to(source);

    REQUIRE(target.get() == 1);

    source.set(99);
    REQUIRE(target.get() == 99);

    binding.disconnect();
    source.set(200);
    REQUIRE(target.get() == 99);
}

TEST_CASE("Property two-way binding synchronizes both ways", "[property]") {
    nk::Property<int> a{10};
    nk::Property<int> b{20};

    auto binding = a.bind_bidirectional(b);

    // Initial state: a should be updated to b's value
    REQUIRE(a.get() == 20);
    REQUIRE(b.get() == 20);

    // Change a -> b should update
    a.set(30);
    REQUIRE(b.get() == 30);
    REQUIRE(a.get() == 30);

    // Change b -> a should update
    b.set(40);
    REQUIRE(a.get() == 40);
    REQUIRE(b.get() == 40);
}

TEST_CASE("Property two-way binding terminates on self-unequal values", "[property]") {
    nk::Property<double> a{0.0};
    nk::Property<double> b{0.0};

    auto binding = a.bind_bidirectional(b);

    int emit_count = 0;
    auto conn = a.on_changed().connect([&](const double&) { emit_count++; });

    // Without the self-unequal guard this recursed forever: NaN != NaN keeps
    // both sides emitting until the stack overflows.
    a.set(std::numeric_limits<double>::quiet_NaN());
    REQUIRE(std::isnan(a.get()));
    REQUIRE(std::isnan(b.get()));
    REQUIRE(emit_count == 1);

    // Setting NaN over NaN is treated as unchanged.
    a.set(std::numeric_limits<double>::quiet_NaN());
    REQUIRE(emit_count == 1);

    // A real value still propagates after the NaN episode.
    a.set(1.5);
    REQUIRE(b.get() == 1.5);
    REQUIRE(emit_count == 2);
}

TEST_CASE("Bindings expire with either endpoint and follow moves", "[property]") {
    nk::Property<int> source{3};
    nk::ScopedConnection binding;
    {
        nk::Property<int> target;
        binding = target.bind_to(source);
        auto moved = std::move(target);
        source.set(7);
        CHECK(moved.get() == 7);
    }
    CHECK_FALSE(binding.connected());
    source.set(8);

    std::pair<nk::ScopedConnection, nk::ScopedConnection> both;
    {
        nk::Property<int> other{9};
        both = source.bind_bidirectional(other);
        CHECK(source.get() == 9);
    }
    CHECK_FALSE(both.first.connected());
    CHECK_FALSE(both.second.connected());
    source.set(10);
}

TEST_CASE("Destroying a property cancels queued binding updates", "[property]") {
    nk::EventLoop loop;
    nk::Property<int> source;
    nk::ScopedConnection handle;
    {
        nk::Property<int> target;
        handle = target.bind_to(source);
        std::thread worker([&] { source.on_changed().emit(5); });
        worker.join();
        CHECK(target.get() == 0);
    }
    CHECK_FALSE(handle.connected());
    CHECK(loop.poll());
}

TEST_CASE("Initial binding observes nested source changes", "[property]") {
    nk::Property<int> source{1}, target{0};
    nk::ScopedConnection listener(target.on_changed().connect([&](int value) {
        if (value == 1) {
            source.set(2);
        }
    }));
    SECTION("one way") {
        auto binding = target.bind_to(source);
        CHECK(target.get() == 2);
        source.set(3);
        CHECK(target.get() == 3);
    }
    SECTION("both directions") {
        auto binding = target.bind_bidirectional(source);
        CHECK(source.get() == 2);
        CHECK(target.get() == 2);
        target.set(3);
        CHECK(source.get() == 3);
    }
}
