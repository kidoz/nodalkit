#pragma once
/// @file auto_complete_box.h
/// @brief Text entry with local or asynchronous suggestions.
#include <functional>
#include <nk/runtime/event_loop.h>
#include <nk/widgets/text_field.h>
#include <span>
#include <vector>

namespace nk {
/// A free-text editor with optional suggestions. Unselected text remains a valid submission.
class AutoCompleteBox final : public TextField {
public:
    using Items = std::vector<std::string>;
    using Completion = std::function<void(Items)>;
    using Provider = std::function<void(std::string, Completion)>;

    [[nodiscard]] static std::shared_ptr<AutoCompleteBox> create(std::string placeholder = {});
    ~AutoCompleteBox() override;
    /// Use a local list. Matching is substring-based with ASCII case folding.
    void set_items(Items items);
    /// Called on the UI thread after committed edits. Complete once from any thread.
    /// The loop marshals results back to the UI and obsolete responses are ignored.
    void set_provider(EventLoop& loop, Provider provider);
    [[nodiscard]] std::span<const std::string> suggestions() const;
    [[nodiscard]] bool pending() const;
    void dismiss();
    /// Accepting a suggestion does not emit TextField::on_activate().
    bool accept(std::size_t index);
    Signal<std::string>& on_suggestion_accepted();

    void allocate(const Rect&) override;
    bool hit_test(Point) const override;
    std::vector<Rect> damage_regions() const override;
    bool handle_key_event(const KeyEvent&) override;
    bool handle_mouse_event(const MouseEvent&) override;
    void on_focus_changed(bool focused) override;

protected:
    void snapshot(SnapshotContext&) const override;

private:
    explicit AutoCompleteBox(std::string);
    void request();
    void show(Items items);
    void sync_options();
    Rect popup() const;
    std::size_t visible_count() const;
    struct Impl;
    std::unique_ptr<Impl> data_;
};
} // namespace nk
