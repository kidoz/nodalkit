#pragma once
#include <functional>
#include <nk/platform/native_menu.h>
#include <nk/widgets/button.h>

namespace nk {
/// Click or activate to record one shortcut. Escape cancels. Conflicts keep capture active.
class ShortcutRecorder final : public Button {
public:
    static std::shared_ptr<ShortcutRecorder> create(NativeMenuShortcut initial = {});
    void begin_recording();
    void cancel();
    bool recording() const;
    NativeMenuShortcut shortcut() const;
    /// Return true if a candidate conflicts with an existing binding.
    void set_conflict_check(std::function<bool(NativeMenuShortcut)> check);
    Signal<NativeMenuShortcut>& on_recorded();
    bool capture_key_event(const KeyEvent& event) override;
    void on_focus_changed(bool focused) override;

private:
    explicit ShortcutRecorder(NativeMenuShortcut initial);
    NativeMenuShortcut shortcut_;
    bool recording_ = false;
    std::function<bool(NativeMenuShortcut)> conflict_;
    Signal<NativeMenuShortcut> recorded_;
    ScopedConnection click_;
};
} // namespace nk
