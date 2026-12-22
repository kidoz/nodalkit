#pragma once

/// @file dialog.h
/// @brief Async dialog abstraction.

#include <functional>
#include <memory>
#include <nk/foundation/signal.h>
#include <nk/ui_core/widget.h>
#include <string>
#include <vector>

namespace nk {

class Window;

/// Standard dialog response codes.
enum class DialogResponse {
    None,
    Accept,
    Cancel,
    Close,
    Custom, ///< Application-defined response.
};

/// Visual presentation policy for dialogs.
enum class DialogPresentationStyle {
    Default,
    Sheet,
};

/// Visual style of a dialog response button. The style does not change which
/// key closes the dialog.
enum class DialogButtonStyle {
    Normal,
    Destructive,
};

/// Async toolkit-level modal dialog.
///
/// Dialogs are **toolkit-level modal overlays** composited into the parent
/// window — not native OS dialogs. `present()` returns immediately; the
/// response arrives asynchronously via `on_response()`. There is no
/// blocking show() call.
///
/// Usage:
/// @code
///   auto dlg = nk::Dialog::create("Confirm", "Save changes?");
///   dlg->add_button("Cancel", nk::DialogResponse::Cancel);
///   dlg->add_button("Save",   nk::DialogResponse::Accept);
///   dlg->on_response().connect([](nk::DialogResponse r) { ... });
///   dlg->present(parent_window);
/// @endcode
class Dialog : public Widget {
public:
    [[nodiscard]] static std::shared_ptr<Dialog> create(std::string title,
                                                        std::string message = {});

    ~Dialog() override;

    /// Add a response button. Buttons are real child widgets laid out in
    /// insertion order after any content, so they take focus, Tab traversal,
    /// and assistive-technology activation like other buttons. Activating one
    /// closes the dialog with its response. Keys that reach the dialog itself
    /// use the response kind: Escape picks the first Cancel button (fallback
    /// Close), Return/Space uses set_default_response() (fallback: the first
    /// button, or Close if none). Buttons wrap within narrow allocations.
    /// `Destructive` paints the button as a destructive action and does not
    /// change those keys.
    void add_button(std::string label, DialogResponse response);
    void add_button(std::string label, DialogResponse response, DialogButtonStyle style);

    /// Add a `DialogResponse::Custom` button distinguished by `id`.
    /// While `on_response()` runs for that button, `custom_response_id()`
    /// returns `id`. Any other response leaves the id at -1.
    void add_custom_button(std::string label,
                           int id,
                           DialogButtonStyle style = DialogButtonStyle::Normal);

    /// Replace the default message label with a custom content widget.
    /// The dialog continues to render its title and button row around it.
    void set_content(std::shared_ptr<Widget> content);

    /// Set the visual presentation style (Default or Sheet). Takes effect
    /// at the next layout.
    void set_presentation_style(DialogPresentationStyle style);

    /// Set the minimum panel width in logical pixels. Clamped to at least
    /// 120 by the implementation. Defaults to 280.
    void set_minimum_panel_width(float width);

    /// Choose the response focused on presentation and used for unhandled
    /// Return/Space. Defaults to Accept; use Cancel for destructive confirmations.
    /// If that response has no button, the first button is used.
    void set_default_response(DialogResponse response);
    /// Change all matching buttons and their default key action. Explicit close() still works.
    void set_response_enabled(DialogResponse response, bool enabled);

    /// Present the dialog as a modal overlay on the given parent window.
    /// Idempotent for the same parent — repeated calls with the same
    /// window are a no-op. Re-presenting on a different parent dismisses
    /// from the old parent first. Focus moves to the default response (else the
    /// first button) and the parent's previous focus is restored on close.
    /// Returns immediately; the response arrives via on_response().
    /// Throws std::invalid_argument if the dialog is attached as a regular widget.
    void present(Window& parent);
    [[nodiscard]] bool is_presented() const;

    /// Close the dialog, dismissing the overlay and emitting `response`
    /// via on_response(). Safe to call when not presented — in that case
    /// no overlay is dismissed but on_response still fires.
    void close(DialogResponse response = DialogResponse::Close);

    /// Emitted from close() with the chosen DialogResponse. Slots are
    /// invoked synchronously from the event loop during key/mouse dispatch
    /// (or from the caller's thread when close() is called directly).
    /// For `DialogResponse::Custom`, read `custom_response_id()` inside the
    /// slot. For every other response that id is -1.
    Signal<DialogResponse>& on_response();

    /// Id of the custom button that closed the dialog. -1 when the response
    /// is not `DialogResponse::Custom`.
    [[nodiscard]] int custom_response_id() const;

    [[nodiscard]] SizeRequest measure(const Constraints& constraints) const override;
    void allocate(const Rect& allocation) override;
    bool handle_mouse_event(const MouseEvent& event) override;
    bool handle_key_event(const KeyEvent& event) override;
    [[nodiscard]] bool hit_test(Point point) const override;
    [[nodiscard]] std::vector<Rect> damage_regions() const override;

protected:
    Dialog(std::string title, std::string message);
    void snapshot(SnapshotContext& ctx) const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    void on_host_window_changed(Window* window) override;
    void append_response_button(std::string label,
                                DialogResponse response,
                                int custom_id,
                                DialogButtonStyle style);
};

} // namespace nk
