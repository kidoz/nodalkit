#include <nk/model/undo_stack.h>
#include <stdexcept>

namespace nk {
namespace {
struct Guard {
    bool& busy;

    explicit Guard(bool& flag) : busy(flag) { busy = true; }

    ~Guard() { busy = false; }
};
} // namespace

UndoStack::UndoStack(std::size_t limit) : limit_(limit) {
    if (!limit) {
        throw std::invalid_argument("History must hold at least one command");
    }
}

bool UndoStack::can_undo() const {
    return !executing_ && cursor_ != 0;
}

bool UndoStack::can_redo() const {
    return !executing_ && cursor_ < commands_.size();
}

std::string_view UndoStack::undo_label() const {
    return can_undo() ? std::string_view(commands_[cursor_ - 1].label) : std::string_view{};
}

std::string_view UndoStack::redo_label() const {
    return can_redo() ? std::string_view(commands_[cursor_].label) : std::string_view{};
}

Signal<>& UndoStack::on_changed() {
    return changed_;
}

bool UndoStack::push(UndoCommand command) {
    if (executing_ || !command.apply || !command.revert) {
        return false;
    }
    commands_.reserve(cursor_ + 1);
    {
        Guard guard(executing_);
        command.apply();
        commands_.resize(cursor_);
        commands_.push_back(std::move(command));
        if (commands_.size() > limit_) {
            commands_.erase(commands_.begin());
        }
        cursor_ = commands_.size();
    }
    changed_.emit();
    return true;
}

bool UndoStack::undo() {
    if (!can_undo()) {
        return false;
    }
    {
        Guard guard(executing_);
        commands_[cursor_ - 1].revert();
        --cursor_;
    }
    changed_.emit();
    return true;
}

bool UndoStack::redo() {
    if (!can_redo()) {
        return false;
    }
    {
        Guard guard(executing_);
        commands_[cursor_].apply();
        ++cursor_;
    }
    changed_.emit();
    return true;
}

void UndoStack::clear() {
    if (executing_ || commands_.empty()) {
        return;
    }
    commands_.clear();
    cursor_ = 0;
    changed_.emit();
}
} // namespace nk
