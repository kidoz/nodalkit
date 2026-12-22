#pragma once
/// @file undo_stack.h
/// @brief Shared command history for application actions.
#include <functional>
#include <nk/foundation/signal.h>
#include <string>
#include <vector>

namespace nk {
struct UndoCommand {
    std::string label;
    std::function<void()> apply;
    std::function<void()> revert;
};

/// UI-thread command history. Callbacks own their captures and must either
/// succeed or throw before changing the document. Nested edits are rejected.
class UndoStack {
public:
    explicit UndoStack(std::size_t limit = 100);
    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;
    /// Apply immediately. On success discard any redo branch.
    bool push(UndoCommand command);
    bool undo();
    bool redo();
    void clear();
    [[nodiscard]] bool can_undo() const;
    [[nodiscard]] bool can_redo() const;
    [[nodiscard]] std::string_view undo_label() const;
    [[nodiscard]] std::string_view redo_label() const;
    Signal<>& on_changed();

private:
    std::vector<UndoCommand> commands_;
    std::size_t limit_, cursor_ = 0;
    bool executing_ = false;
    Signal<> changed_;
};
} // namespace nk
