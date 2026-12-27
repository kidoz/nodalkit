#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace nk::detail {

struct StringHash {
    using is_transparent = void;

    std::size_t operator()(std::string_view key) const {
        return std::hash<std::string_view>{}(key);
    }
};

template <typename T>
using StringMap = std::unordered_map<std::string, T, StringHash, std::equal_to<>>;

} // namespace nk::detail
