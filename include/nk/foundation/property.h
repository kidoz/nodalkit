#pragma once

/// @file property.h
/// @brief Observable property with change notification and one-way binding.

#include <algorithm>
#include <memory>
#include <nk/foundation/signal.h>
#include <utility>
#include <vector>

namespace nk {

/// An observable value that emits a signal when changed.
///
/// Usage:
/// @code
///   nk::Property<int> counter{0};
///   nk::ScopedConnection connection{counter.on_changed().connect([](const int& v) {
///       std::cout << "counter = " << v << '\n';
///   })};
///   counter.set(42);  // prints: counter = 42
/// @endcode
template <typename T> class Property {
public:
    explicit Property(T initial = T{}) : state_(std::make_shared<State>(std::move(initial))) {}

    Property(const Property&) = delete;
    Property& operator=(const Property&) = delete;

    /// Bindings follow the value when moved. A moved-from property may be reassigned.
    Property(Property&&) noexcept = default;
    Property& operator=(Property&&) noexcept = default;

    /// Get the current value.
    [[nodiscard]] const T& get() const { return state_->value; }

    /// Implicit conversion to the underlying type.
    [[nodiscard]] operator const T&() const {
        return state_->value;
    } // NOLINT(google-explicit-constructor)

    /// Set a new value. Emits on_changed() if the value actually differs.
    ///
    /// Values that compare unequal to themselves (e.g. floating-point NaN) are
    /// treated as unchanged relative to each other, so two-way bindings cannot
    /// ping-pong forever. For composite types, change detection is only exact
    /// when operator== is an equivalence relation.
    void set(T value) { update(state_, std::move(value)); }

    /// Signal emitted after the value changes.
    [[nodiscard]] Signal<T>& on_changed() { return state_->changed; }

    /// Track source until either endpoint or the returned handle is destroyed.
    /// Create bindings and mutate properties on the owning thread.
    [[nodiscard]] ScopedConnection bind_to(Property<T>& source) {
        auto target = state_;
        auto origin = source.state_;
        // The initial notification can itself mutate the source.
        auto binding = subscribe(target, origin);
        update(target, origin->value);
        return binding;
    }

    /// Synchronize both ways, starting with the other property's value.
    /// Each handle controls one direction and expires with either endpoint.
    [[nodiscard]] std::pair<ScopedConnection, ScopedConnection>
    bind_bidirectional(Property<T>& other) {
        auto target = state_;
        auto origin = other.state_;
        auto bindings = std::pair{subscribe(target, origin), subscribe(origin, target)};
        update(target, origin->value);
        return bindings;
    }

private:
    struct State {
        explicit State(T initial) : value(std::move(initial)) {}

        T value;
        Signal<T> changed;
        std::vector<ScopedConnection> incoming;
    };

    // Retain the state through emission, even if a listener removes its owner.
    static void update(std::shared_ptr<State> state, T value) {
        if (has_changed(state->value, value)) {
            state->value = std::move(value);
            state->changed.emit(state->value);
        }
    }

    static ScopedConnection subscribe(const std::shared_ptr<State>& target,
                                      const std::shared_ptr<State>& source) {
        std::erase_if(target->incoming, [](const auto& c) { return !c.connected(); });
        auto connection =
            source->changed.connect([weak = std::weak_ptr<State>(target)](const T& v) {
                if (auto receiver = weak.lock()) {
                    update(std::move(receiver), v);
                }
            });
        ScopedConnection handle(connection);
        target->incoming.emplace_back(std::move(connection));
        return handle;
    }

    /// Change check that tolerates self-unequal values such as NaN: when both
    /// the stored and the incoming value compare unequal to themselves, the
    /// property is considered unchanged.
    [[nodiscard]] static bool has_changed(const T& current, const T& incoming) {
        if (current == incoming) {
            return false;
        }
        // Changed, unless both values are self-unequal (NaN-like).
        return (current == current) || (incoming == incoming); // NOLINT(misc-redundant-expression)
    }

    std::shared_ptr<State> state_;
};

} // namespace nk
