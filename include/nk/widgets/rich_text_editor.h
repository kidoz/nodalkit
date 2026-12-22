#pragma once
/// @file rich_text_editor.h
/// @brief Multiline text with undoable inline emphasis.
#include <nk/widgets/text_area.h>

namespace nk {
enum class TextEmphasis : unsigned char { Bold = 1, Italic = 2, Underline = 4 };

class RichTextEditor final : public TextArea {
public:
    static std::shared_ptr<RichTextEditor> create();
    /// Half-open UTF-8 byte range. Rejects split graphemes and empty ranges.
    bool toggle_format(std::size_t start, std::size_t end, TextEmphasis style);
    bool toggle_selection(TextEmphasis style);
    [[nodiscard]] bool has_format(std::size_t offset, TextEmphasis style) const;
    bool handle_key_event(const KeyEvent& e) override;

private:
    RichTextEditor();
};
} // namespace nk
