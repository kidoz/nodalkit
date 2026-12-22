#pragma once
/// @file code_editor.h
/// @brief Multiline source editor with line numbers, C++ tokens and folding.
#include <nk/widgets/text_area.h>

namespace nk {
class CodeEditor final : public TextArea {
public:
    static std::shared_ptr<CodeEditor> create();
    /// Toggle a brace block on a zero-based line. Editing expands all blocks.
    bool toggle_fold(std::size_t line);
    void unfold_all();
    [[nodiscard]] bool folded(std::size_t line) const;
    [[nodiscard]] std::size_t visible_line_count() const;
    bool handle_key_event(const KeyEvent& e) override;
    bool handle_mouse_event(const MouseEvent& e) override;

private:
    CodeEditor();
};
} // namespace nk
