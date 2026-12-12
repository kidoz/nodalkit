/// @file wayland_input.cpp
/// @brief Wayland seat / pointer / keyboard input implementation.

#include "wayland_input.h"

#include "../../text/text_boundaries.h"
#include "cursor-shape-v1-client-protocol.h"
#include "primary-selection-unstable-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "wayland_backend.h"
#include "wayland_drop.h"
#include "wayland_surface.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <memory>
#include <nk/foundation/logging.h>
#include <nk/platform/application.h>
#include <nk/platform/drag_drop.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <optional>
#include <poll.h>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <utility>
#include <wayland-client-protocol.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

namespace nk {

// ---------------------------------------------------------------------------
// XKB keysym → nk::KeyCode
// ---------------------------------------------------------------------------

static KeyCode xkb_keysym_to_nk(xkb_keysym_t sym) {
    // Lowercase letters.
    if (sym >= XKB_KEY_a && sym <= XKB_KEY_z) {
        return static_cast<KeyCode>(static_cast<uint16_t>(KeyCode::A) + (sym - XKB_KEY_a));
    }
    // Uppercase letters.
    if (sym >= XKB_KEY_A && sym <= XKB_KEY_Z) {
        return static_cast<KeyCode>(static_cast<uint16_t>(KeyCode::A) + (sym - XKB_KEY_A));
    }

    switch (sym) {
    // Numbers
    case XKB_KEY_1:
        return KeyCode::Num1;
    case XKB_KEY_2:
        return KeyCode::Num2;
    case XKB_KEY_3:
        return KeyCode::Num3;
    case XKB_KEY_4:
        return KeyCode::Num4;
    case XKB_KEY_5:
        return KeyCode::Num5;
    case XKB_KEY_6:
        return KeyCode::Num6;
    case XKB_KEY_7:
        return KeyCode::Num7;
    case XKB_KEY_8:
        return KeyCode::Num8;
    case XKB_KEY_9:
        return KeyCode::Num9;
    case XKB_KEY_0:
        return KeyCode::Num0;

    // Control
    case XKB_KEY_Return:
        return KeyCode::Return;
    case XKB_KEY_Escape:
        return KeyCode::Escape;
    case XKB_KEY_BackSpace:
        return KeyCode::Backspace;
    case XKB_KEY_Tab:
        return KeyCode::Tab;
    case XKB_KEY_space:
        return KeyCode::Space;

    // Punctuation
    case XKB_KEY_minus:
        return KeyCode::Minus;
    case XKB_KEY_equal:
        return KeyCode::Equals;
    case XKB_KEY_bracketleft:
        return KeyCode::LeftBracket;
    case XKB_KEY_bracketright:
        return KeyCode::RightBracket;
    case XKB_KEY_backslash:
        return KeyCode::Backslash;
    case XKB_KEY_semicolon:
        return KeyCode::Semicolon;
    case XKB_KEY_apostrophe:
        return KeyCode::Apostrophe;
    case XKB_KEY_grave:
        return KeyCode::Grave;
    case XKB_KEY_comma:
        return KeyCode::Comma;
    case XKB_KEY_period:
        return KeyCode::Period;
    case XKB_KEY_slash:
        return KeyCode::Slash;

    case XKB_KEY_Caps_Lock:
        return KeyCode::CapsLock;

    // Function keys
    case XKB_KEY_F1:
        return KeyCode::F1;
    case XKB_KEY_F2:
        return KeyCode::F2;
    case XKB_KEY_F3:
        return KeyCode::F3;
    case XKB_KEY_F4:
        return KeyCode::F4;
    case XKB_KEY_F5:
        return KeyCode::F5;
    case XKB_KEY_F6:
        return KeyCode::F6;
    case XKB_KEY_F7:
        return KeyCode::F7;
    case XKB_KEY_F8:
        return KeyCode::F8;
    case XKB_KEY_F9:
        return KeyCode::F9;
    case XKB_KEY_F10:
        return KeyCode::F10;
    case XKB_KEY_F11:
        return KeyCode::F11;
    case XKB_KEY_F12:
        return KeyCode::F12;

    // Navigation
    case XKB_KEY_Print:
        return KeyCode::PrintScreen;
    case XKB_KEY_Scroll_Lock:
        return KeyCode::ScrollLock;
    case XKB_KEY_Pause:
        return KeyCode::Pause;
    case XKB_KEY_Insert:
        return KeyCode::Insert;
    case XKB_KEY_Home:
        return KeyCode::Home;
    case XKB_KEY_Page_Up:
        return KeyCode::PageUp;
    case XKB_KEY_Delete:
        return KeyCode::Delete;
    case XKB_KEY_End:
        return KeyCode::End;
    case XKB_KEY_Page_Down:
        return KeyCode::PageDown;

    // Arrows
    case XKB_KEY_Right:
        return KeyCode::Right;
    case XKB_KEY_Left:
        return KeyCode::Left;
    case XKB_KEY_Down:
        return KeyCode::Down;
    case XKB_KEY_Up:
        return KeyCode::Up;

    // Numpad
    case XKB_KEY_Num_Lock:
        return KeyCode::NumLock;
    case XKB_KEY_KP_Divide:
        return KeyCode::NumpadDivide;
    case XKB_KEY_KP_Multiply:
        return KeyCode::NumpadMultiply;
    case XKB_KEY_KP_Subtract:
        return KeyCode::NumpadMinus;
    case XKB_KEY_KP_Add:
        return KeyCode::NumpadPlus;
    case XKB_KEY_KP_Enter:
        return KeyCode::NumpadEnter;
    case XKB_KEY_KP_1:
        return KeyCode::Numpad1;
    case XKB_KEY_KP_2:
        return KeyCode::Numpad2;
    case XKB_KEY_KP_3:
        return KeyCode::Numpad3;
    case XKB_KEY_KP_4:
        return KeyCode::Numpad4;
    case XKB_KEY_KP_5:
        return KeyCode::Numpad5;
    case XKB_KEY_KP_6:
        return KeyCode::Numpad6;
    case XKB_KEY_KP_7:
        return KeyCode::Numpad7;
    case XKB_KEY_KP_8:
        return KeyCode::Numpad8;
    case XKB_KEY_KP_9:
        return KeyCode::Numpad9;
    case XKB_KEY_KP_0:
        return KeyCode::Numpad0;
    case XKB_KEY_KP_Decimal:
        return KeyCode::NumpadPeriod;

    // Modifiers
    case XKB_KEY_Control_L:
        return KeyCode::LeftCtrl;
    case XKB_KEY_Shift_L:
        return KeyCode::LeftShift;
    case XKB_KEY_Alt_L:
        return KeyCode::LeftAlt;
    case XKB_KEY_Super_L:
        return KeyCode::LeftSuper;
    case XKB_KEY_Control_R:
        return KeyCode::RightCtrl;
    case XKB_KEY_Shift_R:
        return KeyCode::RightShift;
    case XKB_KEY_Alt_R:
        return KeyCode::RightAlt;
    case XKB_KEY_Super_R:
        return KeyCode::RightSuper;

    default:
        return KeyCode::Unknown;
    }
}

// ---------------------------------------------------------------------------
// Wayland button → nk convention (1=left, 2=right, 3=middle)
// ---------------------------------------------------------------------------

static int wayland_button_to_nk(uint32_t button) {
    switch (button) {
    case BTN_LEFT:
        return 1;
    case BTN_RIGHT:
        return 2;
    case BTN_MIDDLE:
        return 3;
    default:
        return static_cast<int>(button - BTN_LEFT + 1);
    }
}

static const char* wayland_input_locale() {
    if (const char* value = std::getenv("LC_ALL"); value != nullptr && value[0] != '\0') {
        return value;
    }
    if (const char* value = std::getenv("LC_CTYPE"); value != nullptr && value[0] != '\0') {
        return value;
    }
    if (const char* value = std::getenv("LANG"); value != nullptr && value[0] != '\0') {
        return value;
    }
    return "C";
}

static Modifiers wayland_effective_modifiers(xkb_state* state) {
    Modifiers mods = Modifiers::None;
    if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0) {
        mods = mods | Modifiers::Shift;
    }
    if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) {
        mods = mods | Modifiers::Ctrl;
    }
    if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0) {
        mods = mods | Modifiers::Alt;
    }
    if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE) > 0) {
        mods = mods | Modifiers::Super;
    }
    return mods;
}

static bool utf8_contains_control(std::string_view text) {
    for (unsigned char byte : text) {
        if ((byte < 0x20U && byte != '\t') || byte == 0x7FU) {
            return true;
        }
    }
    return false;
}

static std::string xkb_state_key_utf8(xkb_state* state, uint32_t keycode) {
    const int size = xkb_state_key_get_utf8(state, keycode, nullptr, 0);
    if (size <= 0) {
        return {};
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    xkb_state_key_get_utf8(state, keycode, text.data(), text.size() + 1);
    if (!text.empty() && text.back() == '\0') {
        text.pop_back();
    }
    return text;
}

static std::string xkb_compose_state_utf8(xkb_compose_state* state) {
    const int size = xkb_compose_state_get_utf8(state, nullptr, 0);
    if (size <= 0) {
        return {};
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    xkb_compose_state_get_utf8(state, text.data(), text.size() + 1);
    if (!text.empty() && text.back() == '\0') {
        text.pop_back();
    }
    return text;
}

// ---------------------------------------------------------------------------
// Listener structs
// ---------------------------------------------------------------------------

static constexpr struct wl_seat_listener seat_listener = {
    .capabilities = WaylandInput::seat_capabilities,
    .name = WaylandInput::seat_name,
};

static void pointer_frame(void* /*data*/, wl_pointer* /*pointer*/) {}

static void pointer_axis_source(void* /*data*/, wl_pointer* /*pointer*/, uint32_t /*source*/) {}

static void
pointer_axis_stop(void* /*data*/, wl_pointer* /*pointer*/, uint32_t /*time*/, uint32_t /*axis*/) {}

static void pointer_axis_discrete(void* /*data*/,
                                  wl_pointer* /*pointer*/,
                                  uint32_t /*axis*/,
                                  int32_t /*discrete*/) {}

void WaylandInput::pointer_axis_value120(void* data,
                                         wl_pointer* /*pointer*/,
                                         uint32_t axis,
                                         int32_t value120) {
    // Wheel clicks arrive as value120 steps, often alongside a zero smooth
    // axis value. Translate each 120 step into one discrete scroll click.
    auto* self = static_cast<WaylandInput*>(data);
    if (self == nullptr || self->pointer_focus_ == nullptr || value120 == 0) {
        return;
    }

    MouseEvent me{};
    me.type = MouseEvent::Type::Scroll;
    me.x = self->pointer_x_;
    me.y = self->pointer_y_;
    const auto clicks = static_cast<float>(value120) / 120.0F;
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
        me.scroll_dy = -clicks; // Wayland positive = scroll down.
    } else {
        me.scroll_dx = clicks;
    }
    me.precise_scrolling = false;
    self->pointer_focus_->owner().dispatch_mouse_event(me);
    self->backend_.request_accessibility_sync();
}

static void pointer_axis_relative_direction(void* /*data*/,
                                            wl_pointer* /*pointer*/,
                                            uint32_t /*axis*/,
                                            uint32_t /*direction*/) {}

#ifdef WL_POINTER_WARP_SINCE_VERSION
// Wayland >= 1.26 reports in-surface pointer repositioning that did not come
// from the input device (surface moved, confinement exited). Refresh the
// tracked surface-local coordinates so the next button/axis dispatch is
// consistent; do not synthesize a Move event for a non-device source.
void WaylandInput::pointer_warp(void* data,
                                wl_pointer* /*pointer*/,
                                wl_fixed_t surface_x,
                                wl_fixed_t surface_y) {
    auto* self = static_cast<WaylandInput*>(data);
    self->pointer_x_ = static_cast<float>(wl_fixed_to_double(surface_x));
    self->pointer_y_ = static_cast<float>(wl_fixed_to_double(surface_y));
}
#endif

static constexpr struct wl_pointer_listener pointer_listener = {
    .enter = WaylandInput::pointer_enter,
    .leave = WaylandInput::pointer_leave,
    .motion = WaylandInput::pointer_motion,
    .button = WaylandInput::pointer_button,
    .axis = WaylandInput::pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
    .axis_value120 = WaylandInput::pointer_axis_value120,
    .axis_relative_direction = pointer_axis_relative_direction,
#ifdef WL_POINTER_WARP_SINCE_VERSION
    .warp = WaylandInput::pointer_warp,
#endif
};

void WaylandInput::keyboard_repeat_info(void* data,
                                        wl_keyboard* /*keyboard*/,
                                        int32_t rate,
                                        int32_t delay) {
    auto* self = static_cast<WaylandInput*>(data);
    if (rate <= 0) {
        self->key_repeat_interval_ = std::chrono::milliseconds{0};
        self->stop_key_repeat();
    } else {
        self->key_repeat_interval_ =
            std::chrono::milliseconds{std::max(1, static_cast<int>(1000 / rate))};
    }
    self->key_repeat_delay_ = std::chrono::milliseconds{std::max(0, delay)};
}

static constexpr struct wl_keyboard_listener keyboard_listener = {
    .keymap = WaylandInput::keyboard_keymap,
    .enter = WaylandInput::keyboard_enter,
    .leave = WaylandInput::keyboard_leave,
    .key = WaylandInput::keyboard_key,
    .modifiers = WaylandInput::keyboard_modifiers,
    .repeat_info = WaylandInput::keyboard_repeat_info,
};

static constexpr struct zwp_text_input_v3_listener text_input_listener = {
    .enter = WaylandInput::text_input_enter,
    .leave = WaylandInput::text_input_leave,
    .preedit_string = WaylandInput::text_input_preedit_string,
    .commit_string = WaylandInput::text_input_commit_string,
    .delete_surrounding_text = WaylandInput::text_input_delete_surrounding_text,
    .done = WaylandInput::text_input_done,
// These listener members only exist when the header was generated from a
// wayland-protocols new enough to declare the matching events; older
// distributions (e.g. the CI runners) still ship the six-event protocol.
#ifdef ZWP_TEXT_INPUT_V3_ACTION_SINCE_VERSION
    .action = nullptr,
#endif
#ifdef ZWP_TEXT_INPUT_V3_LANGUAGE_SINCE_VERSION
    .language = nullptr,
#endif
#ifdef ZWP_TEXT_INPUT_V3_PREEDIT_HINT_SINCE_VERSION
    .preedit_hint = nullptr,
#endif
};

static constexpr const char* PrimarySelectionMimeTextUtf8 = "text/plain;charset=utf-8";
static constexpr const char* PrimarySelectionMimeTextPlain = "text/plain";
static constexpr const char* PrimarySelectionMimeUtf8String = "UTF8_STRING";
static constexpr const char* ClipboardMimeTextUtf8 = "text/plain;charset=utf-8";
static constexpr const char* ClipboardMimeTextPlain = "text/plain";
static constexpr const char* ClipboardMimeUtf8String = "UTF8_STRING";

static constexpr struct zwp_primary_selection_device_v1_listener primary_selection_device_listener =
    {
        .data_offer = WaylandInput::primary_selection_data_offer,
        .selection = WaylandInput::primary_selection_selection,
};

static constexpr struct zwp_primary_selection_offer_v1_listener primary_selection_offer_listener = {
    .offer = WaylandInput::primary_selection_offer_offer,
};

static constexpr struct zwp_primary_selection_source_v1_listener primary_selection_source_listener =
    {
        .send = WaylandInput::primary_selection_source_send,
        .cancelled = WaylandInput::primary_selection_source_cancelled,
};

static constexpr struct wl_data_device_listener clipboard_device_listener = {
    .data_offer = WaylandInput::clipboard_data_offer,
    .enter = WaylandInput::clipboard_enter,
    .leave = WaylandInput::clipboard_leave,
    .motion = WaylandInput::clipboard_motion,
    .drop = WaylandInput::clipboard_drop,
    .selection = WaylandInput::clipboard_selection,
};

static constexpr struct wl_data_offer_listener clipboard_offer_listener = {
    .offer = WaylandInput::clipboard_offer_offer,
    .source_actions = WaylandInput::clipboard_offer_source_actions,
    .action = WaylandInput::clipboard_offer_action,
};

static constexpr struct wl_data_source_listener clipboard_source_listener = {
    .target = WaylandInput::clipboard_source_target,
    .send = WaylandInput::clipboard_source_send,
    .cancelled = WaylandInput::clipboard_source_cancelled,
    .dnd_drop_performed = WaylandInput::clipboard_source_dnd_drop_performed,
    .dnd_finished = WaylandInput::clipboard_source_dnd_finished,
    .action = WaylandInput::clipboard_source_action,
};

// ---------------------------------------------------------------------------
// WaylandInput
// ---------------------------------------------------------------------------

WaylandInput::WaylandInput(WaylandBackend& backend, wl_seat* seat)
    : backend_(backend), seat_(seat) {
    xkb_ctx_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (xkb_ctx_ != nullptr) {
        xkb_compose_table_ = xkb_compose_table_new_from_locale(
            xkb_ctx_, wayland_input_locale(), XKB_COMPOSE_COMPILE_NO_FLAGS);
        if (xkb_compose_table_ != nullptr) {
            xkb_compose_state_ =
                xkb_compose_state_new(xkb_compose_table_, XKB_COMPOSE_STATE_NO_FLAGS);
        }
    }
    if (backend_.text_input_manager() != nullptr) {
        text_input_ =
            zwp_text_input_manager_v3_get_text_input(backend_.text_input_manager(), seat_);
        if (text_input_ != nullptr) {
            zwp_text_input_v3_add_listener(text_input_, &text_input_listener, this);
        }
    }
    if (backend_.data_device_manager() != nullptr) {
        clipboard_device_ =
            wl_data_device_manager_get_data_device(backend_.data_device_manager(), seat_);
        if (clipboard_device_ != nullptr) {
            wl_data_device_add_listener(clipboard_device_, &clipboard_device_listener, this);
        }
    }
    if (backend_.primary_selection_manager() != nullptr) {
        primary_selection_device_ = zwp_primary_selection_device_manager_v1_get_device(
            backend_.primary_selection_manager(), seat_);
        if (primary_selection_device_ != nullptr) {
            zwp_primary_selection_device_v1_add_listener(
                primary_selection_device_, &primary_selection_device_listener, this);
        }
    }
    wl_seat_add_listener(seat_, &seat_listener, this);
}

WaylandInput::~WaylandInput() {
    stop_key_repeat();
    reset_drag_offer(false);
    destroy_clipboard_offer();
    for (const auto& [offer, types] : offer_mime_types_) {
        (void)types;
        wl_data_offer_destroy(offer);
    }
    offer_mime_types_.clear();
    destroy_clipboard_source();
    if (clipboard_device_ != nullptr) {
        wl_data_device_destroy(clipboard_device_);
    }
    destroy_primary_selection_offer();
    destroy_primary_selection_source();
    if (primary_selection_device_ != nullptr) {
        zwp_primary_selection_device_v1_destroy(primary_selection_device_);
    }
    if (text_input_) {
        zwp_text_input_v3_destroy(text_input_);
    }
    if (xkb_compose_state_) {
        xkb_compose_state_unref(xkb_compose_state_);
    }
    if (xkb_compose_table_) {
        xkb_compose_table_unref(xkb_compose_table_);
    }
    if (xkb_state_) {
        xkb_state_unref(xkb_state_);
    }
    if (xkb_keymap_) {
        xkb_keymap_unref(xkb_keymap_);
    }
    if (xkb_ctx_) {
        xkb_context_unref(xkb_ctx_);
    }
    if (keyboard_) {
        wl_keyboard_destroy(keyboard_);
    }
    if (cursor_shape_device_ != nullptr) {
        wp_cursor_shape_device_v1_destroy(cursor_shape_device_);
        cursor_shape_device_ = nullptr;
    }
    if (pointer_) {
        wl_pointer_destroy(pointer_);
    }
}

namespace {

uint32_t wp_cursor_shape_for(CursorShape shape) noexcept {
    switch (shape) {
    case CursorShape::Default:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    case CursorShape::IBeam:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    case CursorShape::PointingHand:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    case CursorShape::ResizeLeftRight:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE;
    case CursorShape::ResizeUpDown:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE;
    }
    return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
}

} // namespace

void WaylandInput::set_cursor_shape(CursorShape shape) {
    last_applied_cursor_shape_ = shape;
    if (cursor_shape_device_ == nullptr || pointer_enter_serial_ == 0) {
        // Either the compositor doesn't expose wp_cursor_shape_v1 or the pointer is not currently
        // over any of our surfaces. The shape is cached and will be reapplied on the next enter.
        return;
    }
    wp_cursor_shape_device_v1_set_shape(
        cursor_shape_device_, pointer_enter_serial_, wp_cursor_shape_for(shape));
}

bool WaylandInput::can_repeat_key(uint32_t key) const {
    if (keyboard_focus_ == nullptr || xkb_keymap_ == nullptr || key_repeat_interval_.count() <= 0 ||
        key_repeat_delay_.count() < 0) {
        return false;
    }
    return xkb_keymap_key_repeats(xkb_keymap_, key + 8) != 0;
}

void WaylandInput::start_key_repeat(uint32_t key) {
    if (!can_repeat_key(key)) {
        return;
    }
    repeating_key_ = key;
    schedule_key_repeat(key_repeat_delay_);
}

void WaylandInput::stop_key_repeat() {
    if (key_repeat_handle_.valid()) {
        if (auto* app = Application::instance(); app != nullptr) {
            app->event_loop().cancel(key_repeat_handle_);
        }
        key_repeat_handle_ = {};
    }
    repeating_key_ = 0;
}

void WaylandInput::schedule_key_repeat(std::chrono::milliseconds delay) {
    if (repeating_key_ == 0) {
        return;
    }
    auto* app = Application::instance();
    if (app == nullptr) {
        return;
    }
    if (key_repeat_handle_.valid()) {
        app->event_loop().cancel(key_repeat_handle_);
    }
    key_repeat_handle_ = app->event_loop().set_timeout(
        delay,
        [this] {
            key_repeat_handle_ = {};
            if (repeating_key_ == 0 || keyboard_focus_ == nullptr || xkb_state_ == nullptr) {
                return;
            }
            dispatch_key_press(repeating_key_, true);
            if (repeating_key_ != 0 && keyboard_focus_ != nullptr) {
                schedule_key_repeat(key_repeat_interval_);
            }
        },
        "wayland.key-repeat");
}

void WaylandInput::dispatch_key_press(uint32_t key, bool is_repeat) {
    if (keyboard_focus_ == nullptr || xkb_state_ == nullptr) {
        return;
    }

    const xkb_keysym_t sym = xkb_state_key_get_one_sym(xkb_state_, key + 8);
    auto& owner = keyboard_focus_->owner();

    KeyEvent ke{};
    ke.type = KeyEvent::Type::Press;
    ke.key = xkb_keysym_to_nk(sym);
    ke.is_repeat = is_repeat;
    ke.separate_text_input = true;
    const Modifiers mods = wayland_effective_modifiers(xkb_state_);
    ke.modifiers = mods;

    owner.dispatch_key_event(ke);
    sync_text_input_state();
    // The key handler may have destroyed the focused window; forget_surface()
    // clears keyboard_focus_ in that case, so stop before touching owner
    // again.
    if (keyboard_focus_ == nullptr) {
        return;
    }

    if (is_repeat) {
        if ((mods & Modifiers::Ctrl) == Modifiers::Ctrl ||
            (mods & Modifiers::Super) == Modifiers::Super) {
            return;
        }

        const auto committed = xkb_state_key_utf8(xkb_state_, key + 8);
        if (committed.empty() || utf8_contains_control(committed)) {
            return;
        }

        TextInputEvent te{};
        te.type = TextInputEvent::Type::Commit;
        te.text = committed;
        owner.dispatch_text_input_event(te);
        sync_text_input_state();
        return;
    }

    if (xkb_compose_state_ != nullptr) {
        if (xkb_compose_state_feed(xkb_compose_state_, sym) == XKB_COMPOSE_FEED_ACCEPTED) {
            switch (xkb_compose_state_get_status(xkb_compose_state_)) {
            case XKB_COMPOSE_COMPOSING: {
                const auto preedit = xkb_compose_state_utf8(xkb_compose_state_);
                TextInputEvent te{};
                te.type = preedit.empty() ? TextInputEvent::Type::ClearPreedit
                                          : TextInputEvent::Type::Preedit;
                te.text = preedit;
                te.selection_start = te.text.size();
                te.selection_end = te.text.size();
                owner.dispatch_text_input_event(te);
                return;
            }
            case XKB_COMPOSE_COMPOSED: {
                const auto committed = xkb_compose_state_utf8(xkb_compose_state_);
                xkb_compose_state_reset(xkb_compose_state_);
                if (!committed.empty() && !utf8_contains_control(committed) &&
                    (mods & Modifiers::Ctrl) != Modifiers::Ctrl &&
                    (mods & Modifiers::Super) != Modifiers::Super) {
                    TextInputEvent te{};
                    te.type = TextInputEvent::Type::Commit;
                    te.text = committed;
                    owner.dispatch_text_input_event(te);
                } else {
                    TextInputEvent te{};
                    te.type = TextInputEvent::Type::ClearPreedit;
                    owner.dispatch_text_input_event(te);
                }
                return;
            }
            case XKB_COMPOSE_CANCELLED: {
                xkb_compose_state_reset(xkb_compose_state_);
                TextInputEvent te{};
                te.type = TextInputEvent::Type::ClearPreedit;
                owner.dispatch_text_input_event(te);
                return;
            }
            case XKB_COMPOSE_NOTHING:
                break;
            }
        }
    }

    if ((mods & Modifiers::Ctrl) == Modifiers::Ctrl ||
        (mods & Modifiers::Super) == Modifiers::Super) {
        return;
    }

    const auto committed = xkb_state_key_utf8(xkb_state_, key + 8);
    if (committed.empty() || utf8_contains_control(committed)) {
        return;
    }

    TextInputEvent te{};
    te.type = TextInputEvent::Type::Commit;
    te.text = committed;
    owner.dispatch_text_input_event(te);
    sync_text_input_state();
}

std::string WaylandInput::clipboard_text() const {
    if (owns_clipboard_) {
        return clipboard_text_;
    }
    if (clipboard_offer_ != nullptr) {
        if (const auto offered_text = receive_clipboard_offer_text(); !offered_text.empty()) {
            return offered_text;
        }
    }
    return clipboard_text_;
}

void WaylandInput::set_clipboard_text(std::string text) {
    clipboard_text_ = std::move(text);
    if (clipboard_device_ == nullptr) {
        owns_clipboard_ = !clipboard_text_.empty();
        return;
    }

    destroy_clipboard_source();
    if (clipboard_text_.empty()) {
        owns_clipboard_ = false;
        if (last_input_serial_ != 0) {
            wl_data_device_set_selection(clipboard_device_, nullptr, last_input_serial_);
            wl_display_flush(backend_.display());
        }
        return;
    }

    clipboard_source_ = wl_data_device_manager_create_data_source(backend_.data_device_manager());
    if (clipboard_source_ == nullptr) {
        owns_clipboard_ = true;
        return;
    }

    wl_data_source_add_listener(clipboard_source_, &clipboard_source_listener, this);
    wl_data_source_offer(clipboard_source_, ClipboardMimeTextUtf8);
    wl_data_source_offer(clipboard_source_, ClipboardMimeTextPlain);
    wl_data_source_offer(clipboard_source_, ClipboardMimeUtf8String);
    owns_clipboard_ = true;
    if (last_input_serial_ != 0) {
        wl_data_device_set_selection(clipboard_device_, clipboard_source_, last_input_serial_);
        wl_display_flush(backend_.display());
    }
}

void WaylandInput::destroy_clipboard_offer() {
    ++clipboard_generation_;
    if (clipboard_offer_ != nullptr) {
        offer_mime_types_.erase(clipboard_offer_);
        wl_data_offer_destroy(clipboard_offer_);
        clipboard_offer_ = nullptr;
    }
}

void WaylandInput::destroy_clipboard_source() {
    if (clipboard_source_ != nullptr) {
        wl_data_source_destroy(clipboard_source_);
        clipboard_source_ = nullptr;
    }
}

std::string WaylandInput::preferred_clipboard_mime_type() const {
    for (const char* mime_type :
         {ClipboardMimeTextUtf8, ClipboardMimeUtf8String, ClipboardMimeTextPlain}) {
        for (const auto& offered : clipboard_offer_mime_types_) {
            if (offered == mime_type) {
                return offered;
            }
        }
    }
    return {};
}

int WaylandInput::receive_offer_fd(bool primary) const {
    const auto mime_type =
        primary ? preferred_primary_selection_mime_type() : preferred_clipboard_mime_type();
    if (mime_type.empty() ||
        (primary ? primary_selection_offer_ == nullptr : clipboard_offer_ == nullptr)) {
        return -1;
    }
    std::array<int, 2> pipe_fds{-1, -1};
    if (pipe2(pipe_fds.data(), O_CLOEXEC) != 0) {
        return -1;
    }
    if (primary) {
        zwp_primary_selection_offer_v1_receive(
            primary_selection_offer_, mime_type.c_str(), pipe_fds[1]);
    } else {
        wl_data_offer_receive(clipboard_offer_, mime_type.c_str(), pipe_fds[1]);
    }
    close(pipe_fds[1]);
    if (wl_display_flush(backend_.display()) < 0 && errno != EAGAIN) {
        close(pipe_fds[0]);
        return -1;
    }
    return pipe_fds[0];
}

namespace {

// Compatibility for the synchronous public getter. Editors use the async path.
// Bound this API too, so an unresponsive source cannot hang application code.
std::string read_clipboard_pipe(int fd) {
    detail::ClipboardTransfer transfer(fd,
                                       detail::ClipboardTransfer::Direction::Read,
                                       {},
                                       detail::ClipboardTransfer::MaxBytes,
                                       std::chrono::milliseconds(100));
    while (!transfer.poll()) {
        pollfd descriptor{transfer.fd(), POLLIN, 0};
        (void)::poll(&descriptor, 1, 5);
    }
    return transfer.take_text();
}

} // namespace

std::string WaylandInput::receive_clipboard_offer_text() const {
    return read_clipboard_pipe(receive_offer_fd(false));
}

void WaylandInput::read_clipboard_text_async(std::function<void(std::string)> callback,
                                             bool primary) {
    if (!callback) {
        return;
    }
    if (primary ? owns_primary_selection_ : owns_clipboard_) {
        callback(primary ? primary_selection_text_ : clipboard_text_);
        return;
    }
    constexpr std::size_t MaxTransfers = 8;
    if (clipboard_transfers_.size() >= MaxTransfers) {
        callback({});
        return;
    }
    auto pipe = std::make_unique<detail::ClipboardTransfer>(
        receive_offer_fd(primary), detail::ClipboardTransfer::Direction::Read);
    clipboard_transfers_.push_back(
        {std::move(pipe),
         std::move(callback),
         primary,
         primary ? primary_selection_generation_ : clipboard_generation_});
}

void WaylandInput::poll_clipboard_transfers() {
    poll_drag_transfer();
    std::vector<std::pair<std::function<void(std::string)>, std::string>> completed;
    for (auto it = clipboard_transfers_.begin(); it != clipboard_transfers_.end();) {
        const auto generation = it->primary ? primary_selection_generation_ : clipboard_generation_;
        const bool cancelled = it->callback && it->generation != generation;
        if (cancelled || it->pipe->poll()) {
            if (it->callback) {
                completed.emplace_back(std::move(it->callback),
                                       cancelled ? std::string{} : it->pipe->take_text());
            }
            it = clipboard_transfers_.erase(it);
        } else {
            ++it;
        }
    }
    // User callbacks may replace offers, enqueue more transfers, or tear down
    // their UI. Invoke them after iteration, without borrowing transfer state.
    for (auto& [callback, text] : completed) {
        callback(std::move(text));
    }
}

void WaylandInput::send_clipboard_text(int fd, const std::string& text) {
    constexpr std::size_t MaxTransfers = 8;
    if (clipboard_transfers_.size() >= MaxTransfers ||
        text.size() > detail::ClipboardTransfer::MaxBytes) {
        close(fd);
        return;
    }
    clipboard_transfers_.push_back({std::make_unique<detail::ClipboardTransfer>(
                                        fd, detail::ClipboardTransfer::Direction::Write, text),
                                    {},
                                    false,
                                    0});
}

std::string WaylandInput::primary_selection_text() const {
    if (owns_primary_selection_) {
        return primary_selection_text_;
    }
    if (primary_selection_offer_ != nullptr) {
        if (const auto offered_text = receive_primary_selection_offer_text();
            !offered_text.empty()) {
            return offered_text;
        }
    }
    return primary_selection_text_;
}

void WaylandInput::set_primary_selection_text(std::string text) {
    primary_selection_text_ = std::move(text);
    if (primary_selection_device_ == nullptr) {
        owns_primary_selection_ = !primary_selection_text_.empty();
        return;
    }

    destroy_primary_selection_source();
    if (primary_selection_text_.empty()) {
        owns_primary_selection_ = false;
        if (last_input_serial_ != 0) {
            zwp_primary_selection_device_v1_set_selection(
                primary_selection_device_, nullptr, last_input_serial_);
            wl_display_flush(backend_.display());
        }
        return;
    }

    primary_selection_source_ =
        zwp_primary_selection_device_manager_v1_create_source(backend_.primary_selection_manager());
    if (primary_selection_source_ == nullptr) {
        owns_primary_selection_ = true;
        return;
    }

    zwp_primary_selection_source_v1_add_listener(
        primary_selection_source_, &primary_selection_source_listener, this);
    zwp_primary_selection_source_v1_offer(primary_selection_source_, PrimarySelectionMimeTextUtf8);
    zwp_primary_selection_source_v1_offer(primary_selection_source_, PrimarySelectionMimeTextPlain);
    zwp_primary_selection_source_v1_offer(primary_selection_source_,
                                          PrimarySelectionMimeUtf8String);
    owns_primary_selection_ = true;
    if (last_input_serial_ != 0) {
        zwp_primary_selection_device_v1_set_selection(
            primary_selection_device_, primary_selection_source_, last_input_serial_);
        wl_display_flush(backend_.display());
    }
}

void WaylandInput::destroy_primary_selection_offer() {
    ++primary_selection_generation_;
    if (primary_selection_offer_ != nullptr) {
        zwp_primary_selection_offer_v1_destroy(primary_selection_offer_);
        primary_selection_offer_ = nullptr;
    }
}

void WaylandInput::destroy_primary_selection_source() {
    if (primary_selection_source_ != nullptr) {
        zwp_primary_selection_source_v1_destroy(primary_selection_source_);
        primary_selection_source_ = nullptr;
    }
}

std::string WaylandInput::preferred_primary_selection_mime_type() const {
    for (const char* mime_type : {PrimarySelectionMimeTextUtf8,
                                  PrimarySelectionMimeUtf8String,
                                  PrimarySelectionMimeTextPlain}) {
        for (const auto& offered : primary_selection_offer_mime_types_) {
            if (offered == mime_type) {
                return offered;
            }
        }
    }
    return {};
}

std::string WaylandInput::receive_primary_selection_offer_text() const {
    return read_clipboard_pipe(receive_offer_fd(true));
}

void WaylandInput::disable_text_input() {
    if (text_input_ == nullptr || text_input_surface_ == nullptr) {
        return;
    }
    zwp_text_input_v3_disable(text_input_);
    zwp_text_input_v3_commit(text_input_);
    text_input_surface_ = nullptr;
    text_input_has_surrounding_text_ = false;
}

void WaylandInput::sync_text_input_state() {
    if (text_input_ == nullptr) {
        return;
    }

    if (keyboard_focus_ == nullptr) {
        disable_text_input();
        return;
    }

    const auto state = keyboard_focus_->owner().current_text_input_state();
    if (!state.has_value()) {
        disable_text_input();
        return;
    }

    const auto surrounding =
        state->secure
            ? std::nullopt
            : detail::bounded_surrounding_text(state->text, state->cursor, state->anchor, 4000);
    // Surrounding-text support is fixed for a protocol input session. Reset it
    // when privacy changes or a selection no longer fits in the wire buffer.
    if (text_input_surface_ != keyboard_focus_ ||
        text_input_has_surrounding_text_ != surrounding.has_value()) {
        if (text_input_surface_ != nullptr) {
            zwp_text_input_v3_disable(text_input_);
        }
        zwp_text_input_v3_enable(text_input_);
        text_input_surface_ = keyboard_focus_;
        text_input_has_surrounding_text_ = surrounding.has_value();
    }

    zwp_text_input_v3_set_content_type(text_input_,
                                       state->secure
                                           ? ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA |
                                                 ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT
                                           : ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
                                       state->secure ? ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD
                                                     : ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);

    const int x = static_cast<int>(std::floor(state->caret_rect.x));
    const int y = static_cast<int>(std::floor(state->caret_rect.y));
    const int width = std::max(1, static_cast<int>(std::ceil(state->caret_rect.width)));
    const int height = std::max(1, static_cast<int>(std::ceil(state->caret_rect.height)));
    zwp_text_input_v3_set_cursor_rectangle(text_input_, x, y, width, height);
    if (surrounding.has_value()) {
        const std::string text(surrounding->text);
        zwp_text_input_v3_set_surrounding_text(text_input_,
                                               text.c_str(),
                                               static_cast<int32_t>(surrounding->cursor),
                                               static_cast<int32_t>(surrounding->anchor));
    }
    zwp_text_input_v3_commit(text_input_);
}

// ---------------------------------------------------------------------------
// Seat callbacks
// ---------------------------------------------------------------------------

void WaylandInput::seat_capabilities(void* data, wl_seat* /*seat*/, uint32_t caps) {
    auto* self = static_cast<WaylandInput*>(data);

    const bool has_pointer = (caps & WL_SEAT_CAPABILITY_POINTER) != 0;
    const bool has_keyboard = (caps & WL_SEAT_CAPABILITY_KEYBOARD) != 0;

    if (has_pointer && !self->pointer_) {
        self->pointer_ = wl_seat_get_pointer(self->seat_);
        wl_pointer_add_listener(self->pointer_, &pointer_listener, self);
        if (auto* shape_manager = self->backend_.cursor_shape_manager(); shape_manager != nullptr) {
            self->cursor_shape_device_ =
                wp_cursor_shape_manager_v1_get_pointer(shape_manager, self->pointer_);
        }
    } else if (!has_pointer && self->pointer_) {
        if (self->cursor_shape_device_ != nullptr) {
            wp_cursor_shape_device_v1_destroy(self->cursor_shape_device_);
            self->cursor_shape_device_ = nullptr;
        }
        wl_pointer_destroy(self->pointer_);
        self->pointer_ = nullptr;
        self->pointer_enter_serial_ = 0;
        self->last_applied_cursor_shape_ = CursorShape::Default;
    }

    if (has_keyboard && !self->keyboard_) {
        self->keyboard_ = wl_seat_get_keyboard(self->seat_);
        wl_keyboard_add_listener(self->keyboard_, &keyboard_listener, self);
    } else if (!has_keyboard && self->keyboard_) {
        self->stop_key_repeat();
        wl_keyboard_destroy(self->keyboard_);
        self->keyboard_ = nullptr;
    }
}

void WaylandInput::seat_name(void* /*data*/, wl_seat* /*seat*/, const char* /*name*/) {
    // Informational — no action needed.
}

// ---------------------------------------------------------------------------
// Pointer callbacks
// ---------------------------------------------------------------------------

void WaylandInput::pointer_enter(void* data,
                                 wl_pointer* /*pointer*/,
                                 uint32_t serial,
                                 wl_surface* surface,
                                 wl_fixed_t x,
                                 wl_fixed_t y) {
    auto* self = static_cast<WaylandInput*>(data);
    self->pointer_focus_ = self->backend_.find_surface(surface);
    self->pointer_x_ = static_cast<float>(wl_fixed_to_double(x));
    self->pointer_y_ = static_cast<float>(wl_fixed_to_double(y));
    self->pointer_enter_serial_ = serial;

    // Reapply the last cursor shape so the compositor doesn't fall back to its default cursor on
    // surface re-entry. Setting the shape requires a fresh enter serial.
    self->set_cursor_shape(self->last_applied_cursor_shape_);

    if (self->pointer_focus_) {
        MouseEvent me{};
        me.type = MouseEvent::Type::Enter;
        me.x = self->pointer_x_;
        me.y = self->pointer_y_;
        self->pointer_focus_->owner().dispatch_mouse_event(me);
    }
}

void WaylandInput::pointer_leave(void* data,
                                 wl_pointer* /*pointer*/,
                                 uint32_t /*serial*/,
                                 wl_surface* /*surface*/) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->pointer_focus_) {
        MouseEvent me{};
        me.type = MouseEvent::Type::Leave;
        me.x = self->pointer_x_;
        me.y = self->pointer_y_;
        self->pointer_focus_->owner().dispatch_mouse_event(me);
    }
    self->pointer_focus_ = nullptr;
    self->pointer_enter_serial_ = 0;
}

void WaylandInput::pointer_motion(
    void* data, wl_pointer* /*pointer*/, uint32_t /*time*/, wl_fixed_t x, wl_fixed_t y) {
    auto* self = static_cast<WaylandInput*>(data);
    self->pointer_x_ = static_cast<float>(wl_fixed_to_double(x));
    self->pointer_y_ = static_cast<float>(wl_fixed_to_double(y));

    if (self->pointer_focus_) {
        MouseEvent me{};
        me.type = MouseEvent::Type::Move;
        me.x = self->pointer_x_;
        me.y = self->pointer_y_;
        self->pointer_focus_->owner().dispatch_mouse_event(me);
    }
}

void WaylandInput::pointer_button(void* data,
                                  wl_pointer* /*pointer*/,
                                  uint32_t serial,
                                  uint32_t /*time*/,
                                  uint32_t button,
                                  uint32_t state) {
    auto* self = static_cast<WaylandInput*>(data);
    if (!self->pointer_focus_) {
        return;
    }

    self->last_input_serial_ = serial;
    const int nk_button = wayland_button_to_nk(button);
    if (state == WL_POINTER_BUTTON_STATE_PRESSED && nk_button == 1 &&
        self->pointer_focus_->begin_resize_if_needed(self->pointer_x_, self->pointer_y_, serial)) {
        return;
    }

    MouseEvent me{};
    me.type = (state == WL_POINTER_BUTTON_STATE_PRESSED) ? MouseEvent::Type::Press
                                                         : MouseEvent::Type::Release;
    me.x = self->pointer_x_;
    me.y = self->pointer_y_;
    me.button = nk_button;
    me.native_serial = serial;
    self->pointer_focus_->owner().dispatch_mouse_event(me);
    // The handler above may have destroyed the focused surface; forget_surface
    // clears the focus pointers in that case, so re-check before use.
    if (self->pointer_focus_ != nullptr && self->pointer_focus_ == self->keyboard_focus_) {
        self->sync_text_input_state();
    }
    self->backend_.request_accessibility_sync();
}

void WaylandInput::pointer_axis(
    void* data, wl_pointer* /*pointer*/, uint32_t /*time*/, uint32_t axis, wl_fixed_t value) {
    auto* self = static_cast<WaylandInput*>(data);
    if (!self->pointer_focus_) {
        return;
    }

    MouseEvent me{};
    me.type = MouseEvent::Type::Scroll;
    me.x = self->pointer_x_;
    me.y = self->pointer_y_;

    const auto delta = static_cast<float>(wl_fixed_to_double(value));
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
        me.scroll_dy = -delta; // Wayland positive = scroll down.
    } else {
        me.scroll_dx = delta;
    }

    self->pointer_focus_->owner().dispatch_mouse_event(me);
    self->backend_.request_accessibility_sync();
}

// ---------------------------------------------------------------------------
// Keyboard callbacks
// ---------------------------------------------------------------------------

void WaylandInput::keyboard_keymap(
    void* data, wl_keyboard* /*keyboard*/, uint32_t format, int fd, uint32_t size) {
    auto* self = static_cast<WaylandInput*>(data);

    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        close(fd);
        return;
    }

    auto* map_str = static_cast<char*>(mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0));
    close(fd);

    if (map_str == MAP_FAILED) {
        NK_LOG_ERROR("Wayland", "Failed to mmap keymap");
        return;
    }

    if (self->xkb_state_) {
        xkb_state_unref(self->xkb_state_);
        self->xkb_state_ = nullptr;
    }
    if (self->xkb_keymap_) {
        xkb_keymap_unref(self->xkb_keymap_);
        self->xkb_keymap_ = nullptr;
    }

    self->xkb_keymap_ = xkb_keymap_new_from_string(
        self->xkb_ctx_, map_str, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map_str, size);

    if (self->xkb_keymap_) {
        self->xkb_state_ = xkb_state_new(self->xkb_keymap_);
    }
}

void WaylandInput::keyboard_enter(void* data,
                                  wl_keyboard* /*keyboard*/,
                                  uint32_t serial,
                                  wl_surface* surface,
                                  wl_array* /*keys*/) {
    auto* self = static_cast<WaylandInput*>(data);
    self->keyboard_focus_ = self->backend_.find_surface(surface);
    self->last_input_serial_ = serial;

    if (self->keyboard_focus_) {
        WindowEvent we{};
        we.type = WindowEvent::Type::FocusIn;
        self->keyboard_focus_->owner().dispatch_window_event(we);
        self->sync_text_input_state();
    }
    self->backend_.request_accessibility_sync();
}

void WaylandInput::forget_surface(WaylandSurface* surface) {
    if (surface == nullptr) {
        return;
    }
    if (drag_surface_ == surface) {
        reset_drag_offer(false);
    }
    if (pointer_focus_ == surface) {
        pointer_focus_ = nullptr;
    }
    if (keyboard_focus_ == surface) {
        keyboard_focus_ = nullptr;
        stop_key_repeat();
    }
    // disable_text_input() needs text_input_surface_ still set to issue the
    // compositor-side disable, so it must run before the pointer is dropped.
    if (text_input_surface_ == surface) {
        disable_text_input();
    }
}

void WaylandInput::keyboard_leave(void* data,
                                  wl_keyboard* /*keyboard*/,
                                  uint32_t /*serial*/,
                                  wl_surface* /*surface*/) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->keyboard_focus_) {
        self->stop_key_repeat();
        self->disable_text_input();
        TextInputEvent te{};
        te.type = TextInputEvent::Type::ClearPreedit;
        self->keyboard_focus_->owner().dispatch_text_input_event(te);
        WindowEvent we{};
        we.type = WindowEvent::Type::FocusOut;
        self->keyboard_focus_->owner().dispatch_window_event(we);
    }
    self->keyboard_focus_ = nullptr;
    self->backend_.request_accessibility_sync();
}

void WaylandInput::keyboard_key(void* data,
                                wl_keyboard* /*keyboard*/,
                                uint32_t serial,
                                uint32_t /*time*/,
                                uint32_t key,
                                uint32_t state) {
    auto* self = static_cast<WaylandInput*>(data);
    if (!self->keyboard_focus_ || !self->xkb_state_) {
        return;
    }

    self->last_input_serial_ = serial;

    if (state != WL_KEYBOARD_KEY_STATE_PRESSED) {
        const xkb_keysym_t sym = xkb_state_key_get_one_sym(self->xkb_state_, key + 8);
        KeyEvent ke{};
        ke.type = KeyEvent::Type::Release;
        ke.key = xkb_keysym_to_nk(sym);
        ke.is_repeat = false;
        ke.modifiers = wayland_effective_modifiers(self->xkb_state_);
        self->keyboard_focus_->owner().dispatch_key_event(ke);
        self->sync_text_input_state();
        if (self->repeating_key_ == key) {
            self->stop_key_repeat();
        }
        return;
    }

    self->dispatch_key_press(key, false);
    if (self->can_repeat_key(key)) {
        self->start_key_repeat(key);
    }
    self->backend_.request_accessibility_sync();
}

void WaylandInput::keyboard_modifiers(void* data,
                                      wl_keyboard* /*keyboard*/,
                                      uint32_t /*serial*/,
                                      uint32_t mods_depressed,
                                      uint32_t mods_latched,
                                      uint32_t mods_locked,
                                      uint32_t group) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->xkb_state_) {
        xkb_state_update_mask(
            self->xkb_state_, mods_depressed, mods_latched, mods_locked, 0, 0, group);
    }
}

void WaylandInput::text_input_enter(void* data,
                                    zwp_text_input_v3* /*text_input*/,
                                    wl_surface* surface) {
    auto* self = static_cast<WaylandInput*>(data);
    self->text_input_surface_ = self->backend_.find_surface(surface);
    self->sync_text_input_state();
}

void WaylandInput::text_input_leave(void* data,
                                    zwp_text_input_v3* /*text_input*/,
                                    wl_surface* /*surface*/) {
    auto* self = static_cast<WaylandInput*>(data);
    self->text_input_surface_ = nullptr;
    if (self->keyboard_focus_ != nullptr) {
        TextInputEvent te{};
        te.type = TextInputEvent::Type::ClearPreedit;
        self->keyboard_focus_->owner().dispatch_text_input_event(te);
    }
}

void WaylandInput::text_input_preedit_string(void* data,
                                             zwp_text_input_v3* /*text_input*/,
                                             const char* text,
                                             int32_t cursor_begin,
                                             int32_t cursor_end) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->keyboard_focus_ == nullptr) {
        return;
    }

    const std::string preedit = text != nullptr ? std::string(text) : std::string{};
    TextInputEvent te{};
    te.type = preedit.empty() ? TextInputEvent::Type::ClearPreedit : TextInputEvent::Type::Preedit;
    te.text = preedit;
    const std::size_t caret =
        cursor_end < 0 ? preedit.size() : std::min<std::size_t>(cursor_end, preedit.size());
    const std::size_t anchor =
        cursor_begin < 0 ? caret : std::min<std::size_t>(cursor_begin, preedit.size());
    te.selection_start = std::min(anchor, caret);
    te.selection_end = std::max(anchor, caret);
    self->keyboard_focus_->owner().dispatch_text_input_event(te);
}

void WaylandInput::text_input_commit_string(void* data,
                                            zwp_text_input_v3* /*text_input*/,
                                            const char* text) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->keyboard_focus_ == nullptr || text == nullptr || text[0] == '\0') {
        return;
    }

    TextInputEvent te{};
    te.type = TextInputEvent::Type::Commit;
    te.text = text;
    self->keyboard_focus_->owner().dispatch_text_input_event(te);
}

void WaylandInput::text_input_delete_surrounding_text(void* data,
                                                      zwp_text_input_v3* /*text_input*/,
                                                      uint32_t before_length,
                                                      uint32_t after_length) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->keyboard_focus_ == nullptr || !self->text_input_has_surrounding_text_) {
        return;
    }

    TextInputEvent te{};
    te.type = TextInputEvent::Type::DeleteSurrounding;
    te.delete_before_length = before_length;
    te.delete_after_length = after_length;
    self->keyboard_focus_->owner().dispatch_text_input_event(te);
}

void WaylandInput::text_input_done(void* data,
                                   zwp_text_input_v3* /*text_input*/,
                                   uint32_t /*serial*/) {
    auto* self = static_cast<WaylandInput*>(data);
    self->sync_text_input_state();
    self->backend_.request_accessibility_sync();
}

void WaylandInput::clipboard_data_offer(void* data,
                                        wl_data_device* /*device*/,
                                        wl_data_offer* offer) {
    auto* self = static_cast<WaylandInput*>(data);
    if (offer == nullptr) {
        return;
    }
    // Clipboard and drag offers can coexist. Accumulate MIME types on the
    // offer itself until selection/enter identifies its purpose.
    self->offer_mime_types_.try_emplace(offer);
    wl_data_offer_add_listener(offer, &clipboard_offer_listener, self);
}

void WaylandInput::dispatch_drag_event(DragDropEventType type) {
    if (drag_surface_ == nullptr || drag_mime_type_.empty()) {
        return;
    }
    auto payload = std::make_shared<DragPayload>();
    payload->mime_type = drag_mime_type_;
    (void)drag_surface_->owner().dispatch_drag_drop_event(
        {.type = type,
         .position = drag_position_,
         .payload = std::move(payload),
         .requested_operation = DragOperation::Copy,
         .external = true});
}

void WaylandInput::reset_drag_offer(bool notify_leave) {
    if (notify_leave) {
        dispatch_drag_event(DragDropEventType::Leave);
    }
    drag_transfer_.reset();
    if (drag_offer_ != nullptr) {
        offer_mime_types_.erase(drag_offer_);
        wl_data_offer_destroy(drag_offer_);
    }
    drag_offer_ = nullptr;
    drag_surface_ = nullptr;
    drag_mime_type_.clear();
    drag_dropped_ = false;
    drag_action_ = 0;
}

void WaylandInput::poll_drag_transfer() {
    if (!drag_transfer_ || !drag_transfer_->poll()) {
        return;
    }
    const bool success = drag_transfer_->succeeded();
    auto data = drag_transfer_->take_text();
    auto payload =
        success ? detail::decode_wayland_drop(drag_mime_type_, std::move(data)) : std::nullopt;
    // Detach native offer ownership before calling application code, which may
    // close the target window or open a native file chooser.
    auto* offer = drag_offer_;
    auto* surface = drag_surface_;
    const auto position = drag_position_;
    const auto action = drag_action_;
    const auto mime = drag_mime_type_;
    offer_mime_types_.erase(offer);
    drag_offer_ = nullptr;
    drag_transfer_.reset();
    drag_surface_ = nullptr;
    drag_mime_type_.clear();
    drag_dropped_ = false;
    DragOperation accepted = DragOperation::None;
    if (surface != nullptr) {
        auto content = std::make_shared<DragPayload>(payload ? std::move(*payload) : DragPayload{});
        content->mime_type = mime;
        accepted = surface->owner().dispatch_drag_drop_event(
            {.type = payload ? DragDropEventType::Drop : DragDropEventType::Leave,
             .position = position,
             .payload = std::move(content),
             .requested_operation = DragOperation::Copy,
             .external = true});
    }
    if (offer != nullptr) {
        if (accepted == DragOperation::Copy && action == WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY &&
            wl_data_offer_get_version(offer) >= WL_DATA_OFFER_FINISH_SINCE_VERSION) {
            wl_data_offer_finish(offer);
        }
        wl_data_offer_destroy(offer);
    }
}

void WaylandInput::clipboard_enter(void* data,
                                   wl_data_device*,
                                   uint32_t serial,
                                   wl_surface* surface,
                                   wl_fixed_t x,
                                   wl_fixed_t y,
                                   wl_data_offer* offer) {
    auto* self = static_cast<WaylandInput*>(data);
    self->reset_drag_offer(true);
    self->drag_offer_ = offer;
    self->drag_surface_ = self->backend_.find_surface(surface);
    self->drag_position_ = {static_cast<float>(wl_fixed_to_double(x)),
                            static_cast<float>(wl_fixed_to_double(y))};
    if (offer == nullptr) {
        return;
    }
    if (self->drag_surface_ != nullptr) {
        const auto& types = self->offer_mime_types_[offer];
        for (const char* preferred : {"text/uri-list",
                                      ClipboardMimeTextUtf8,
                                      ClipboardMimeUtf8String,
                                      ClipboardMimeTextPlain}) {
            if (std::ranges::find(types, preferred) != types.end()) {
                self->drag_mime_type_ = preferred;
                break;
            }
        }
    }
    wl_data_offer_accept(
        offer, serial, self->drag_mime_type_.empty() ? nullptr : self->drag_mime_type_.c_str());
    if (wl_data_offer_get_version(offer) >= WL_DATA_OFFER_SET_ACTIONS_SINCE_VERSION) {
        wl_data_offer_set_actions(
            offer, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    } else {
        self->drag_action_ = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
    }
    self->dispatch_drag_event(DragDropEventType::Enter);
}

void WaylandInput::clipboard_leave(void* data, wl_data_device*) {
    auto* self = static_cast<WaylandInput*>(data);
    // A successful drop is followed by leave while its asynchronous read is
    // still in progress. Only an undropped drag is cancelled by leave.
    if (!self->drag_dropped_) {
        self->reset_drag_offer(true);
    }
}

void WaylandInput::clipboard_motion(
    void* data, wl_data_device*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    auto* self = static_cast<WaylandInput*>(data);
    self->drag_position_ = {static_cast<float>(wl_fixed_to_double(x)),
                            static_cast<float>(wl_fixed_to_double(y))};
    self->dispatch_drag_event(DragDropEventType::Motion);
}

void WaylandInput::clipboard_drop(void* data, wl_data_device*) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->drag_offer_ == nullptr || self->drag_surface_ == nullptr ||
        self->drag_mime_type_.empty() ||
        self->drag_action_ != WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) {
        self->reset_drag_offer(true);
        return;
    }
    std::array<int, 2> fds{-1, -1};
    if (pipe2(fds.data(), O_CLOEXEC) != 0) {
        self->reset_drag_offer(true);
        return;
    }
    wl_data_offer_receive(self->drag_offer_, self->drag_mime_type_.c_str(), fds[1]);
    close(fds[1]);
    self->drag_dropped_ = true;
    self->drag_transfer_ = std::make_unique<detail::ClipboardTransfer>(
        fds[0], detail::ClipboardTransfer::Direction::Read);
    (void)wl_display_flush(self->backend_.display());
}

void WaylandInput::clipboard_selection(void* data,
                                       wl_data_device* /*device*/,
                                       wl_data_offer* offer) {
    auto* self = static_cast<WaylandInput*>(data);
    self->destroy_clipboard_offer();
    self->clipboard_offer_ = offer;
    self->clipboard_offer_mime_types_ =
        offer != nullptr ? self->offer_mime_types_[offer] : std::vector<std::string>{};
    if (offer == nullptr) {
        if (!self->owns_clipboard_) {
            self->clipboard_text_.clear();
        }
        return;
    }
    if (!self->owns_clipboard_) {
        self->clipboard_text_.clear();
    }
}

void WaylandInput::clipboard_offer_offer(void* data, wl_data_offer* offer, const char* mime_type) {
    auto* self = static_cast<WaylandInput*>(data);
    if (mime_type == nullptr) {
        return;
    }
    auto& types = self->offer_mime_types_[offer];
    if (types.size() < 128 && std::strlen(mime_type) < 1024) {
        types.emplace_back(mime_type);
    }
}

void WaylandInput::clipboard_offer_source_actions(void* /*data*/,
                                                  wl_data_offer* /*offer*/,
                                                  uint32_t /*source_actions*/) {}

void WaylandInput::clipboard_offer_action(void* data, wl_data_offer* offer, uint32_t dnd_action) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->drag_offer_ == offer) {
        self->drag_action_ = dnd_action;
    }
}

void WaylandInput::clipboard_source_target(void* /*data*/,
                                           wl_data_source* /*source*/,
                                           const char* /*mime_type*/) {}

void WaylandInput::clipboard_source_send(void* data,
                                         wl_data_source* /*source*/,
                                         const char* /*mime_type*/,
                                         int32_t fd) {
    auto* self = static_cast<WaylandInput*>(data);
    self->send_clipboard_text(fd, self->clipboard_text_);
}

void WaylandInput::clipboard_source_cancelled(void* data, wl_data_source* source) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->clipboard_source_ == source) {
        self->clipboard_source_ = nullptr;
    }
    self->owns_clipboard_ = false;
    // The protocol expects the client to destroy the data source once
    // cancelled; its event stream has ended, so this is the last reference.
    wl_data_source_destroy(source);
}

void WaylandInput::clipboard_source_dnd_drop_performed(void* /*data*/, wl_data_source* /*source*/) {
}

void WaylandInput::clipboard_source_dnd_finished(void* /*data*/, wl_data_source* /*source*/) {}

void WaylandInput::clipboard_source_action(void* /*data*/,
                                           wl_data_source* /*source*/,
                                           uint32_t /*dnd_action*/) {}

void WaylandInput::primary_selection_data_offer(void* data,
                                                zwp_primary_selection_device_v1* /*device*/,
                                                zwp_primary_selection_offer_v1* offer) {
    auto* self = static_cast<WaylandInput*>(data);
    if (offer == nullptr) {
        return;
    }
    // See clipboard_data_offer: reset the pending mime list per new offer so the committed
    // offer's types survive the destroy in primary_selection_selection().
    self->primary_selection_offer_mime_types_.clear();
    zwp_primary_selection_offer_v1_add_listener(offer, &primary_selection_offer_listener, self);
}

void WaylandInput::primary_selection_selection(void* data,
                                               zwp_primary_selection_device_v1* /*device*/,
                                               zwp_primary_selection_offer_v1* offer) {
    auto* self = static_cast<WaylandInput*>(data);
    self->destroy_primary_selection_offer();
    self->primary_selection_offer_ = offer;
    if (offer == nullptr) {
        if (!self->owns_primary_selection_) {
            self->primary_selection_text_.clear();
        }
        return;
    }
    if (!self->owns_primary_selection_) {
        self->primary_selection_text_.clear();
    }
}

void WaylandInput::primary_selection_offer_offer(void* data,
                                                 zwp_primary_selection_offer_v1* /*offer*/,
                                                 const char* mime_type) {
    auto* self = static_cast<WaylandInput*>(data);
    if (mime_type == nullptr) {
        return;
    }
    self->primary_selection_offer_mime_types_.emplace_back(mime_type);
}

void WaylandInput::primary_selection_source_send(void* data,
                                                 zwp_primary_selection_source_v1* /*source*/,
                                                 const char* /*mime_type*/,
                                                 int32_t fd) {
    auto* self = static_cast<WaylandInput*>(data);
    self->send_clipboard_text(fd, self->primary_selection_text_);
}

void WaylandInput::primary_selection_source_cancelled(void* data,
                                                      zwp_primary_selection_source_v1* source) {
    auto* self = static_cast<WaylandInput*>(data);
    if (self->primary_selection_source_ == source) {
        self->primary_selection_source_ = nullptr;
    }
    self->owns_primary_selection_ = false;
    // The protocol expects the client to destroy the source once cancelled;
    // its event stream has ended, so this is the last reference.
    zwp_primary_selection_source_v1_destroy(source);
}

} // namespace nk
