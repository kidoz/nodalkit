#pragma once
#include <nk/widgets/color_well.h>
#include <optional>
#include <string>
#include <string_view>

namespace nk {
/// Color well with a modal RGBA editor, swatches, hex input and live preview.
class ColorPicker final : public ColorWell {
public:
    static std::shared_ptr<ColorPicker> create(Color initial = {});
    /// Accept RRGGBB or RRGGBBAA, optionally prefixed by #.
    static std::optional<Color> parse_hex(std::string_view text);
    static std::string hex(Color color);
    /// Emitted on Apply when the user chose a different color.
    Signal<Color>& on_color_changed();

private:
    explicit ColorPicker(Color initial);
    void open();
    Signal<Color> changed_;
    ScopedConnection click_;
};
} // namespace nk
