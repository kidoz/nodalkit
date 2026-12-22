#include <nk/platform/events.h>
#include <nk/widgets/shortcut_label.h>
#include <nk/widgets/shortcut_recorder.h>

namespace nk {
std::shared_ptr<ShortcutRecorder> ShortcutRecorder::create(NativeMenuShortcut initial) {
    return std::shared_ptr<ShortcutRecorder>(new ShortcutRecorder(initial));
}

ShortcutRecorder::ShortcutRecorder(NativeMenuShortcut initial) : Button({}), shortcut_(initial) {
    cancel();
    click_ = ScopedConnection(on_clicked().connect([this] {
        if (recording_) {
            cancel();
        } else {
            begin_recording();
        }
    }));
}

void ShortcutRecorder::begin_recording() {
    if (!is_sensitive() || !is_visible()) {
        return;
    }
    grab_focus();
    if (!has_flag(state_flags(), StateFlags::Focused)) {
        return;
    }
    recording_ = true;
    set_label("Press shortcut");
}

void ShortcutRecorder::cancel() {
    recording_ = false;
    auto label = ShortcutLabel::format(shortcut_);
    set_label(label.empty() ? "Record shortcut" : label);
}

bool ShortcutRecorder::recording() const {
    return recording_;
}

NativeMenuShortcut ShortcutRecorder::shortcut() const {
    return shortcut_;
}

void ShortcutRecorder::set_conflict_check(std::function<bool(NativeMenuShortcut)> check) {
    conflict_ = std::move(check);
}

Signal<NativeMenuShortcut>& ShortcutRecorder::on_recorded() {
    return recorded_;
}

void ShortcutRecorder::on_focus_changed(bool focused) {
    if (!focused) {
        cancel();
    }
}

bool ShortcutRecorder::capture_key_event(const KeyEvent& event) {
    if (!recording_) {
        return false;
    }
    if (event.type != KeyEvent::Type::Press || event.is_repeat || event.key >= KeyCode::LeftCtrl) {
        return true;
    }
    if (event.key == KeyCode::Escape || event.key == KeyCode::Tab) {
        cancel();
        return event.key != KeyCode::Tab;
    }
    NativeMenuShortcut candidate{event.key, static_cast<NativeMenuModifier>(event.modifiers)};
    if (ShortcutLabel::format(candidate).empty()) {
        set_label("Unsupported key");
        return true;
    }
    if (conflict_ && conflict_(candidate)) {
        set_label("Already assigned");
        return true;
    }
    shortcut_ = candidate;
    cancel();
    recorded_.emit(candidate);
    return true;
}
} // namespace nk
