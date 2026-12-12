#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace nk {

class Widget;
class Window;

namespace detail {

struct InspectorEntry {
    Widget* widget = nullptr;
    std::size_t depth = 0;
    std::string label;
};

struct InspectorEntries {
    [[nodiscard]] static std::vector<InspectorEntry> build(Window& window);
    [[nodiscard]] static std::size_t build_count(const Window& window);
};

} // namespace detail
} // namespace nk
