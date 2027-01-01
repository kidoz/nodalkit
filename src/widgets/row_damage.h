#pragma once

#include <algorithm>
#include <cstddef>
#include <nk/foundation/types.h>

namespace nk::detail {

// Data notifications describe an inclusive range. Compute one clipped strip in
// widget-local coordinates even for a range spanning millions of offscreen rows.
inline Rect row_damage(Rect allocation,
                       Rect viewport,
                       float scroll,
                       float height,
                       std::size_t first,
                       std::size_t last,
                       float gap = 0.0F) {
    if (first > last || viewport.width <= 0.0F || height <= 0.0F) {
        return {};
    }
    const float origin = viewport.y - scroll;
    const auto top = std::max(viewport.y, origin + static_cast<float>(first) * (height + gap));
    const auto bottom =
        std::min(viewport.bottom(), origin + static_cast<float>(last) * (height + gap) + height);
    if (bottom <= top) {
        return {};
    }
    return {viewport.x - allocation.x, top - allocation.y, viewport.width, bottom - top};
}

} // namespace nk::detail
