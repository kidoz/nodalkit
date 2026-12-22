#pragma once
/// @file property_grid.h
/// @brief Grouped editors for a typed set of object properties.
#include <nk/foundation/signal.h>
#include <nk/ui_core/widget.h>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace nk {
using PropertyValue = std::variant<std::string, bool, double>;

struct PropertySpec {
    std::string key;
    std::string title;
    PropertyValue value;
    std::string group{};
    /// Nonempty choices restrict a string to a drop-down list.
    std::vector<std::string> choices{};
    double minimum = 0;
    double maximum = 100;
    double step = 1;
    int precision = 0;
};

class PropertyGrid final : public Widget {
public:
    [[nodiscard]] static std::shared_ptr<PropertyGrid> create();
    ~PropertyGrid() override;
    /// Reject duplicate or empty keys, missing titles and invalid values.
    bool add_property(PropertySpec property);
    [[nodiscard]] std::optional<PropertyValue> value(std::string_view key) const;
    /// Returns false for unknown keys, mismatched types or out-of-range values.
    bool set_value(std::string_view key, PropertyValue value);
    /// Emitted once per change, including programmatic edits.
    Signal<std::string, PropertyValue>& on_changed();

private:
    PropertyGrid();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace nk
