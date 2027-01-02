#pragma once

/// @file widget.h
/// @brief Base class for all visual elements in the widget tree.

#include <nk/accessibility/accessible.h>
#include <nk/debug/diagnostics.h>
#include <nk/foundation/signal.h>
#include <nk/foundation/types.h>
#include <nk/layout/constraints.h>
#include <nk/platform/drag_drop.h>
#include <nk/ui_core/cursor_shape.h>
#include <nk/ui_core/state_flags.h>

// Forward declarations for snapshot pipeline.
namespace nk {
class SnapshotContext;
}

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nk {

class EventController;
struct FontDescriptor;
class LayoutManager;
struct KeyEvent;
struct MouseEvent;
struct TextInputEvent;
class Window;

/// Child layout policy for each axis.
enum class SizePolicy {
    Fixed,
    Preferred,
    Expanding,
};

/// Active text-input session a focused widget exposes to platform backends
/// for IME activation, composition, and candidate-window placement.
///
/// `text`, `cursor`, and `anchor` describe committed text only. Secure-entry
/// editors leave them empty so secrets are not sent as surrounding text.
struct WidgetTextInputState {
    std::string text;
    std::size_t cursor = 0;
    std::size_t anchor = 0;
    /// Caret rectangle in window coordinates.
    Rect caret_rect{};
    /// True while uncommitted composition text is shown in place of the
    /// selection. Backends discard native composition state once it ends.
    bool composing = false;
    /// Password input: suppress surrounding text and request platform privacy protections.
    bool secure = false;
};

/// Base class for all widgets. Parents retain shared ownership of their children;
/// a child has one non-owning parent link, cleared when it is detached.
///
/// ### Core Contracts
///
/// **Focus Ownership:** Focus is tracked per `Window`. A Widget must be sensitive
/// and mapped to acquire focus. Setting focus on a widget automatically removes it
/// from the previous owner, triggering appropriate focus out/in controller events.
///
/// **Event Dispatch Order:**
/// 1. **Pointer:** Hit-tested top-down to find the deepest visible, sensitive
///    target. Controllers on that target evaluate it first, then it bubbles up.
/// 2. **Keyboard:** Routed directly to the focused widget (or Window root if none),
///    then bubbles up through the parent chain until handled by a controller.
///
/// **Invalidation Rules:**
/// - `mark_dirty()`: Invalidates the visual region for damage tracking. Safe to call
///   anytime. Does *not* trigger a relayout.
/// - `mark_layout_dirty()`: Invalidates geometry. Triggers a `measure`/`allocate`
///   cycle on the next frame. Always implies `mark_dirty()`.
///
/// **Layout Measure/Allocate Expectations:**
/// - `measure()`: Must be purely functional without side effects. The layout system
///   may call this multiple times per frame with different constraints (e.g., to
///   determine flex tracks). Do not mutate widget state here.
/// - `allocate()`: Finalizes the geometry. This is the only place a widget should
///   update its internal bounds or explicitly re-layout its own children.
///
/// Key responsibilities:
/// - Tree structure (parent / children)
/// - Layout (measure / allocate)
/// - State flags (hovered, pressed, focused, disabled, ...)
/// - Style class management
/// - Invalidation (redraw / layout)
/// - Controller attachment
///
/// Widgets are created via factory functions returning shared_ptr so that
/// both the parent tree and the caller can hold a reference during setup.
/// Keep widget access and destruction on the owning UI thread. A detached
/// child can outlive its parent when another owner retains it.
class Widget : public std::enable_shared_from_this<Widget> {
public:
    virtual ~Widget();

    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    // --- Tree ---

    /// Borrowed until detachment. Null for a root or a detached widget.
    [[nodiscard]] Widget* parent() const;

    /// Borrowed view of the ordered children. Reacquire after a tree mutation.
    /// Copy a shared pointer before calling code that may remove a child.
    [[nodiscard]] std::span<const std::shared_ptr<Widget>> children() const;

    // --- Visibility / Sensitivity ---

    [[nodiscard]] bool is_visible() const;
    void set_visible(bool visible);

    [[nodiscard]] bool is_sensitive() const;
    void set_sensitive(bool sensitive);

    // --- State ---

    [[nodiscard]] StateFlags state_flags() const;

    // --- Style classes ---

    void add_style_class(std::string_view name);
    void remove_style_class(std::string_view name);
    [[nodiscard]] bool has_style_class(std::string_view name) const;
    [[nodiscard]] std::span<const std::string> style_classes() const;
    void set_debug_name(std::string_view name);
    [[nodiscard]] std::string_view debug_name() const;

    /// Text shown beside the widget, and stored as its accessible description.
    /// A hover shows it after a short delay. Keyboard focus shows it
    /// immediately. An empty string clears the tooltip and the description.
    void set_tooltip(std::string text);
    [[nodiscard]] std::string_view tooltip() const;

    // --- Layout ---

    /// Whether this widget's height depends on its allocated width.
    [[nodiscard]] virtual bool has_height_for_width() const;

    /// The required height for a given width.
    [[nodiscard]] virtual float height_for_width(float width) const;

    /// Measure this widget under the given constraints.
    [[nodiscard]] virtual SizeRequest measure(const Constraints& constraints) const;

    /// Measure this widget and record the call in per-frame debug hotspot
    /// counters when diagnostics are active.
    [[nodiscard]] SizeRequest measure_for_diagnostics(const Constraints& constraints) const;

    /// Allocate a position and size for this widget.
    virtual void allocate(const Rect& allocation);

    /// The rectangle allocated by the parent.
    [[nodiscard]] const Rect& allocation() const;

    /// Set a layout manager that controls how children are arranged.
    void set_layout_manager(std::unique_ptr<LayoutManager> lm);
    /// Borrowed until replacement or widget destruction. May be null.
    [[nodiscard]] LayoutManager* layout_manager() const;

    /// Preferred sizing policy on the horizontal axis.
    [[nodiscard]] SizePolicy horizontal_size_policy() const;
    void set_horizontal_size_policy(SizePolicy policy);

    /// Preferred sizing policy on the vertical axis.
    [[nodiscard]] SizePolicy vertical_size_policy() const;
    void set_vertical_size_policy(SizePolicy policy);

    /// Stretch factor used by layouts that distribute surplus space.
    [[nodiscard]] uint8_t horizontal_stretch() const;
    void set_horizontal_stretch(uint8_t stretch);

    /// Stretch factor used by layouts that distribute surplus space.
    [[nodiscard]] uint8_t vertical_stretch() const;
    void set_vertical_stretch(uint8_t stretch);

    /// Whether hidden widgets should continue reserving layout space.
    [[nodiscard]] bool retain_size_when_hidden() const;
    void set_retain_size_when_hidden(bool retain);

    // --- Margin and padding ---

    /// Outer spacing reserved by layout managers around this widget.
    /// Layout managers subtract the child's margin from the available
    /// space before computing the child's allocation rect.
    [[nodiscard]] Insets margin() const;
    void set_margin(Insets margin);

    /// Inner spacing between the widget's allocation edge and its
    /// content area. Widgets that use padding should draw and lay out
    /// their content inside content_rect() rather than allocation().
    [[nodiscard]] Insets padding() const;
    void set_padding(Insets padding);

    /// The content rect: allocation() inset by padding(). This is where
    /// a widget should place its text, children, or other content.
    [[nodiscard]] Rect content_rect() const;

    // --- Focus ---

    [[nodiscard]] bool is_focusable() const;
    void set_focusable(bool focusable);
    void grab_focus();

    // --- Accessibility ---

    /// Returns the attached accessibility object when one exists.
    [[nodiscard]] Accessible* accessible();
    [[nodiscard]] const Accessible* accessible() const;

    /// Creates the accessibility object on demand and synchronizes it with the
    /// widget's current visible/state flags.
    [[nodiscard]] Accessible& ensure_accessible();

    /// Per-widget debug counters for measure/allocate/snapshot activity.
    [[nodiscard]] WidgetHotspotCounters debug_hotspot_counters() const;
    [[nodiscard]] bool debug_pending_redraw() const;
    [[nodiscard]] bool debug_pending_layout() const;
    [[nodiscard]] bool debug_has_last_measure() const;
    [[nodiscard]] Constraints debug_last_measure_constraints() const;
    [[nodiscard]] SizeRequest debug_last_size_request() const;
    [[nodiscard]] std::vector<Rect> debug_damage_regions() const;
    [[nodiscard]] std::span<const Rect> debug_preserved_damage_regions() const;
    [[nodiscard]] bool debug_has_previous_allocation() const;
    [[nodiscard]] Rect debug_previous_allocation() const;

    // --- Invalidation ---

    void queue_redraw();
    /// Queue redraw of a widget-local damage rect in logical coordinates
    /// relative to the widget allocation origin.
    void queue_redraw(Rect damage);
    void queue_layout();

    // --- Controllers ---

    /// Attach an unowned controller. Null and already attached controllers
    /// (including duplicate attachments) throw std::invalid_argument.
    void add_controller(std::shared_ptr<EventController> controller);

    // --- Signals ---

    Signal<>& on_map();
    Signal<>& on_unmap();
    Signal<>& on_destroy();
    Signal<DragDropEvent&>& on_drag_enter();
    Signal<DragDropEvent&>& on_drag_motion();
    Signal<DragDropEvent&>& on_drag_leave();
    Signal<DragDropEvent&>& on_drop();

    /// Produce render nodes into the snapshot context.
    /// Default implementation recursively snapshots children.
    /// Subclasses override to produce their own render nodes.
    virtual void snapshot(SnapshotContext& ctx) const;

    /// Handle a mouse event targeted at this widget.
    /// Returns true if the event was consumed.
    virtual bool handle_mouse_event(const MouseEvent& event);

    /// Handle a key event targeted at this widget.
    /// Returns true if the event was consumed.
    virtual bool handle_key_event(const KeyEvent& event);

    /// Focused key recorders may consume events before window shortcuts and traversal.
    virtual bool capture_key_event(const KeyEvent&) { return false; }

    /// Handle a platform text-input event targeted at this widget.
    /// Returns true if the event was consumed.
    virtual bool handle_text_input_event(const TextInputEvent& event);

    /// The active text-input session, or nullopt when the widget does not
    /// accept text input. While the focused widget returns a value, platform
    /// backends route keystrokes through IME composition and deliver
    /// TextInputEvents instead of raw character key events.
    [[nodiscard]] virtual std::optional<WidgetTextInputState> text_input_state() const;

    /// Handle a drag/drop event targeted at this widget.
    /// Returns true when the event was accepted by the widget or one of its
    /// drag/drop signal handlers.
    virtual bool handle_drag_drop_event(DragDropEvent& event);

    /// Whether the widget wants to receive pointer events at the given point.
    /// Widgets with transient popup content may override this to extend the
    /// interactive region beyond their base allocation.
    [[nodiscard]] virtual bool hit_test(Point point) const;

    /// Widgets with transient popup or overlay content may override this to
    /// describe redraw regions that extend beyond the base allocation.
    [[nodiscard]] virtual std::vector<Rect> damage_regions() const;

    /// Cursor shape hint to use while the pointer is over this widget.
    [[nodiscard]] virtual CursorShape cursor_shape() const;

    /// Called when window focus routing changes this widget's focus state.
    virtual void on_focus_changed(bool focused);

protected:
    Widget();

    /// Resolve a themed color for the widget from style rules or semantic
    /// tokens. Falls back when the property is unset or has a different type.
    [[nodiscard]] Color theme_color(std::string_view property_name, Color fallback) const;

    /// Resolve a themed color using the central fallback table
    /// (nk/style/theme_defaults.h). The property must be listed there; use the
    /// two-argument overload for properties with per-widget defaults.
    [[nodiscard]] Color theme_color(std::string_view property_name) const;

    /// Resolve a themed numeric metric for the widget from style rules or
    /// semantic tokens. Falls back when the property is unset or has a
    /// different type.
    [[nodiscard]] float theme_number(std::string_view property_name, float fallback) const;

    /// Resolve a themed string policy value (e.g. "scrollbar-mode",
    /// "chevron-style") from style rules or semantic tokens. A string value
    /// that names an existing token is dereferenced; otherwise the string is
    /// the value itself. Falls back when the property is unset.
    [[nodiscard]] std::string theme_string(std::string_view property_name,
                                           std::string_view fallback) const;

    /// The window this widget is currently attached to, or nullptr. Widgets
    /// use it for window-level state such as activation-aware selection.
    [[nodiscard]] Window* host_window() const;

    /// The widget that currently holds keyboard focus in the host window, or
    /// nullptr when this widget is not attached.
    [[nodiscard]] Widget* host_focused_widget() const;

    /// Called when the host window pointer changes, and when that window is
    /// shown or hidden. host_window() already reports the new pointer. The
    /// default implementation does nothing.
    virtual void on_host_window_changed(Window* window);

    /// Measure text using the host window's active text shaper when
    /// available. Falls back to a simple estimate otherwise. Applies the same
    /// accessibility text scale as SnapshotContext to nominal logical fonts.
    [[nodiscard]] Size measure_text(std::string_view text, const FontDescriptor& font) const;

    /// Find a UTF-8 editing boundary at a horizontal position in logical pixels.
    [[nodiscard]] std::size_t
    hit_test_text(std::string_view text, const FontDescriptor& font, float x) const;

    /// Measure wrapped text using the host window's active text shaper.
    [[nodiscard]] Size
    measure_text_wrapped(std::string_view text, const FontDescriptor& font, float max_width) const;

    /// Draw text at `origin`, replacing the overflowing tail with an ellipsis
    /// when it is wider than `max_width`. Text must never paint past its
    /// widget's bounds; use this instead of a raw `add_text` wherever the
    /// available width is not derived from the measured text.
    void add_text_elided(SnapshotContext& ctx,
                         Point origin,
                         std::string_view text,
                         float max_width,
                         Color color,
                         const FontDescriptor& font) const;

    /// Overload for call sites that already measured the text; skips the
    /// extra measurement when the text fits.
    void add_text_elided(SnapshotContext& ctx,
                         Point origin,
                         std::string_view text,
                         Size measured,
                         float max_width,
                         Color color,
                         const FontDescriptor& font) const;

    /// Record a text-measure hotspot on this widget for the current frame.
    void note_text_measure_for_diagnostics() const;

    /// Record that this widget emitted image content during snapshot.
    void note_image_snapshot_for_diagnostics() const;

    /// Record model/view churn owned by this widget for the current frame.
    void note_model_view_sync_for_diagnostics(std::size_t materialized_rows,
                                              std::size_t reused_rows,
                                              std::size_t disposed_rows) const;

    /// Preserve the widget's current damage regions for the next redraw. This
    /// is used by widgets whose transient visual footprint changes without a
    /// layout pass, such as popup menus and combo drop-downs.
    void preserve_damage_regions_for_next_redraw();

    /// Throw std::invalid_argument if this widget already belongs to a parent or window.
    void require_detached() const;

    /// Check ownership and cycles before changing a container's own state.
    void validate_child(const std::shared_ptr<Widget>& child) const;

    /// Container widgets call these to manage children.
    void append_child(std::shared_ptr<Widget> child);
    void insert_child(std::size_t index, std::shared_ptr<Widget> child);
    /// Replace a container's stored child, appending by default. A null replacement clears it.
    /// Throws std::invalid_argument for an attached or cyclic replacement before removing the old
    /// child.
    void replace_child(std::shared_ptr<Widget>& slot,
                       std::shared_ptr<Widget> child,
                       std::optional<std::size_t> index = std::nullopt);
    void remove_child(Widget& child);
    void clear_children();

    /// Set state flags (called by controllers).
    void set_state_flag(StateFlags flag, bool active);

private:
    friend class Window;
    friend class WindowInspector;

    [[nodiscard]] std::vector<std::size_t> debug_tree_path() const;
    [[nodiscard]] std::string debug_snapshot_label() const;
    void reset_debug_hotspot_counters_recursive();
    void snapshot_subtree(SnapshotContext& ctx) const;
    void set_host_window(Window* window);
    void dispatch_host_window_notice();
    void sync_tooltip();
    void cancel_tooltip_timer();
    [[nodiscard]] bool tooltip_trigger_active() const;
    [[nodiscard]] Rect tooltip_bounds() const;
    void paint_tooltip(SnapshotContext& ctx) const;
    void dispatch_pointer_controllers(const MouseEvent& event);
    void dispatch_keyboard_controllers(const KeyEvent& event);
    void dispatch_focus_controllers(bool focused);
    void clear_queued_redraw_regions();
    void clear_preserved_damage_regions();
    void sync_accessible_state();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace nk
