#include "accessible_item.h"

#include <algorithm>
#include <memory>
#include <nk/accessibility/accessible.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/search_field.h>
#include <stdexcept>
#include <utility>

namespace nk {

namespace {

FontDescriptor combo_box_font() {
    return FontDescriptor{
        .family = {},
        .size = 13.5F,
        .weight = FontWeight::Regular,
    };
}

constexpr int kComboPopupMaxVisible = 6;

struct PopupGeometry {
    Rect bounds;
    float item_height = 0.0F;
    int visible_count = 0;
};

PopupGeometry popup_geometry(Rect field_bounds, std::size_t item_count, float item_height) {
    PopupGeometry geometry;
    geometry.item_height = item_height;
    geometry.visible_count =
        static_cast<int>(std::min<std::size_t>(kComboPopupMaxVisible, item_count));
    geometry.bounds = {
        field_bounds.x,
        field_bounds.bottom() + 4.0F,
        field_bounds.width,
        geometry.visible_count > 0 ? geometry.visible_count * item_height + 2.0F : 0.0F,
    };
    return geometry;
}

// `popup_index_at` returns the absolute item index under `point`, taking the current scroll
// offset into account (or -1 if the pointer is outside the popup). Note that `visible_count`
// clamps the number of rows rendered; `scroll_offset` tracks which item is drawn at row 0.
int popup_index_at(const PopupGeometry& geometry, Point point, int scroll_offset) {
    if (geometry.visible_count <= 0 || !geometry.bounds.contains(point)) {
        return -1;
    }

    const float local_y = point.y - geometry.bounds.y - 1.0F;
    const auto row = static_cast<int>(local_y / geometry.item_height);
    if (row < 0 || row >= geometry.visible_count) {
        return -1;
    }
    return row + scroll_offset;
}

// Clamps a scroll offset so the current highlight remains visible within the popup viewport.
int clamp_scroll_offset(int scroll_offset, int highlight, int item_count, int visible_count) {
    if (item_count <= visible_count || visible_count <= 0) {
        return 0;
    }
    const int max_offset = item_count - visible_count;
    int offset = std::clamp(scroll_offset, 0, max_offset);
    if (highlight >= 0) {
        if (highlight < offset) {
            offset = highlight;
        } else if (highlight >= offset + visible_count) {
            offset = highlight - visible_count + 1;
        }
    }
    return std::clamp(offset, 0, max_offset);
}

void invalidate_popup_frame(Widget& widget) {
    widget.queue_redraw();
}

Rect field_damage_rect(const ComboBox& combo_box) {
    const auto a = combo_box.allocation();
    if (a.width <= 0.0F || a.height <= 0.0F) {
        return {};
    }

    auto body = a;
    if (has_flag(combo_box.state_flags(), StateFlags::Focused)) {
        body = {a.x + 2.0F, a.y + 2.0F, a.width - 4.0F, a.height - 4.0F};
    }

    const Rect inner = {
        body.x + 1.0F,
        body.y + 1.0F,
        std::max(0.0F, body.width - 2.0F),
        std::max(0.0F, body.height - 2.0F),
    };
    return {inner.x - a.x, inner.y - a.y, inner.width, inner.height};
}

} // namespace

// The focused editor receives text and IME events. Popup rows still use the
// combo's pointer capture and highlight, even outside the editor's bounds.
class ComboBox::Editor final : public SearchField {
public:
    Editor() : SearchField("Search") {}

    bool hit_test(Point point) const override { return parent() && parent()->hit_test(point); }

    bool handle_mouse_event(const MouseEvent& event) override {
        if (event.type == MouseEvent::Type::Press) {
            editing_ = allocation().contains({event.x, event.y});
        }
        if (!editing_ && !allocation().contains({event.x, event.y})) {
            return false;
        }
        if (event.type == MouseEvent::Type::Release) {
            editing_ = false;
        }
        return SearchField::handle_mouse_event(event);
    }

    bool handle_key_event(const KeyEvent& event) override {
        if (event.type == KeyEvent::Type::Press && has_preedit() &&
            (event.key == KeyCode::Return || event.key == KeyCode::Up ||
             event.key == KeyCode::Down)) {
            return true;
        }
        if (event.type == KeyEvent::Type::Press && !has_preedit() &&
            (event.key == KeyCode::Escape || event.key == KeyCode::Return ||
             event.key == KeyCode::Down || event.key == KeyCode::Up)) {
            return parent() && parent()->handle_key_event(event);
        }
        return SearchField::handle_key_event(event);
    }

    void on_focus_changed(bool focused) override {
        SearchField::on_focus_changed(focused);
        if (!focused && parent()) {
            static_cast<ComboBox*>(parent())->close_popup(false);
        }
    }

private:
    bool editing_ = false;
};

struct ComboBox::Impl {
    std::shared_ptr<Editor> editor;
    ScopedConnection changed;
    std::vector<int> matches;

    bool filtering() const { return editor && popup_open; }

    std::size_t count() const { return filtering() ? matches.size() : items.size(); }

    int source(int row) const {
        if (row < 0 || static_cast<std::size_t>(row) >= count()) {
            return -1;
        }
        return filtering() ? matches[row] : row;
    }

    std::size_t popup_rows() const {
        return filtering() ? std::max<std::size_t>(1, count()) : count();
    }
    std::vector<std::string> items;
    std::vector<std::shared_ptr<detail::AccessibleItem>> accessible_items;
    int selected_index = -1;
    Signal<int> selection_changed;
    bool armed = false;
    bool popup_open = false;
    int armed_index = -1;
    int highlighted_index = -1;
    // Index of the first visible item when the popup can't show them all. Updated together with
    // highlighted_index so the highlight is always on screen; see clamp_scroll_offset().
    int popup_scroll_offset = 0;
};

std::shared_ptr<ComboBox> ComboBox::create() {
    return std::shared_ptr<ComboBox>(new ComboBox());
}

ComboBox::ComboBox() : impl_(std::make_unique<Impl>()) {
    set_focusable(true);
    add_style_class("combo-box");
    auto& accessible = ensure_accessible();
    accessible.set_role(AccessibleRole::List);
    accessible.add_action(AccessibleAction::Activate, [this] {
        if (!is_sensitive() || impl_->items.empty()) {
            return false;
        }
        grab_focus();
        return handle_key_event({.type = KeyEvent::Type::Press, .key = KeyCode::Return});
    });
}

ComboBox::~ComboBox() = default;

bool ComboBox::is_searchable() const {
    return impl_->editor != nullptr;
}

void ComboBox::set_searchable(bool enabled) {
    if (enabled == is_searchable()) {
        return;
    }
    close_popup(true);
    if (!enabled) {
        impl_->changed = {};
        remove_child(*impl_->editor);
        impl_->editor.reset();
        return;
    }
    auto editor = std::make_shared<Editor>();
    editor->set_visible(false);
    append_child(editor);
    impl_->editor = editor;
    impl_->changed =
        ScopedConnection(editor->on_text_changed().connect([this](std::string_view query) {
            if (impl_->filtering()) {
                filter_items(query);
            }
        }));
}

void ComboBox::start_search() {
    if (!impl_->editor) {
        return;
    }
    auto& field = *impl_->editor;
    field.set_text({});
    filter_items({});
    field.set_visible(true);
    field.allocate(allocation());
    field.grab_focus();
}

void ComboBox::filter_items(std::string_view query) {
    preserve_damage_regions_for_next_redraw();
    impl_->matches.clear();
    auto fold = [](unsigned char ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : int(ch); };
    for (std::size_t i = 0; i < impl_->items.size(); ++i) {
        const auto& item = impl_->items[i];
        if (query.empty() ||
            std::search(
                item.begin(), item.end(), query.begin(), query.end(), [fold](char a, char b) {
                    return fold(a) == fold(b);
                }) != item.end()) {
            impl_->matches.push_back(static_cast<int>(i));
        }
    }
    impl_->armed_index = -1;
    impl_->highlighted_index = impl_->matches.empty() ? -1
                               : query.empty()        ? std::max(0, impl_->selected_index)
                                                      : 0;
    impl_->popup_scroll_offset = clamp_scroll_offset(
        0, impl_->highlighted_index, static_cast<int>(impl_->count()), kComboPopupMaxVisible);
    sync_accessible_items();
    queue_redraw();
}

void ComboBox::close_popup(bool restore_focus) {
    if (!impl_->popup_open) {
        return;
    }
    preserve_damage_regions_for_next_redraw();
    impl_->popup_open = false;
    impl_->armed = false;
    impl_->armed_index = -1;
    impl_->highlighted_index = -1;
    impl_->popup_scroll_offset = 0;
    if (impl_->editor) {
        if (restore_focus) {
            grab_focus();
        }
        impl_->editor->set_visible(false);
        impl_->matches.clear();
    }
    sync_accessible_items();
    queue_redraw();
}

void ComboBox::set_items(std::vector<std::string> items) {
    close_popup(true);
    for (const auto& item : impl_->accessible_items) {
        remove_child(*item);
    }
    impl_->accessible_items.clear();
    impl_->items = std::move(items);
    for (std::size_t index = 0; index < impl_->items.size(); ++index) {
        auto option = detail::AccessibleItem::create(
            impl_->items[index], AccessibleRole::ListItem, [weak = weak_from_this(), index] {
                auto self = std::static_pointer_cast<ComboBox>(weak.lock());
                if (!self || !self->impl_->popup_open || !self->is_sensitive()) {
                    return false;
                }
                if (self->impl_->filtering() &&
                    std::find(self->impl_->matches.begin(),
                              self->impl_->matches.end(),
                              static_cast<int>(index)) == self->impl_->matches.end()) {
                    return false;
                }
                self->close_popup(true);
                self->set_selected_index(static_cast<int>(index));
                self->queue_redraw();
                return true;
            });
        option->ensure_accessible().set_hidden(true);
        append_child(option);
        impl_->accessible_items.push_back(std::move(option));
    }
    impl_->selected_index = -1;
    // Any open popup state refers to the previous item list; reset it so the next open rebuilds
    // from a known baseline and the current highlight can't index past the new end.
    impl_->popup_open = false;
    impl_->armed = false;
    impl_->armed_index = -1;
    impl_->highlighted_index = -1;
    impl_->popup_scroll_offset = 0;
    ensure_accessible().set_name({});
    ensure_accessible().set_value({});
    queue_layout();
    queue_redraw();
}

std::size_t ComboBox::item_count() const {
    return impl_->items.size();
}

std::string_view ComboBox::item(std::size_t index) const {
    if (index >= impl_->items.size()) {
        throw std::out_of_range("ComboBox::item: index out of range");
    }
    return impl_->items[index];
}

int ComboBox::selected_index() const {
    return impl_->selected_index;
}

void ComboBox::set_selected_index(int index) {
    if (index >= static_cast<int>(impl_->items.size())) {
        throw std::out_of_range("ComboBox::set_selected_index: index out of range");
    }
    if (impl_->selected_index != index) {
        impl_->selected_index = index;
        ensure_accessible().set_name(std::string(selected_text()));
        ensure_accessible().set_value(std::string(selected_text()));
        const auto damage = field_damage_rect(*this);
        if (damage.width <= 0.0F || damage.height <= 0.0F) {
            queue_redraw();
        } else {
            queue_redraw(damage);
        }
        sync_accessible_items();
        impl_->selection_changed.emit(index);
    }
}

std::string_view ComboBox::selected_text() const {
    if (impl_->selected_index < 0 ||
        impl_->selected_index >= static_cast<int>(impl_->items.size())) {
        return {};
    }
    return impl_->items[static_cast<std::size_t>(impl_->selected_index)];
}

Signal<int>& ComboBox::on_selection_changed() {
    return impl_->selection_changed;
}

SizeRequest ComboBox::measure(const Constraints& /*constraints*/) const {
    const float w = theme_number("min-width", 240.0F);
    const float h = std::max(theme_number("min-height", 36.0F),
                             measure_text("Ag", combo_box_font()).height + 12.0F);
    return {120.0F, h, w, h};
}

void ComboBox::allocate(const Rect& allocation) {
    Widget::allocate(allocation);
    if (impl_->filtering()) {
        impl_->editor->allocate(allocation);
    }
    sync_accessible_items();
}

void ComboBox::sync_accessible_items() {
    const auto popup =
        popup_geometry(allocation(),
                       impl_->popup_rows(),
                       std::max(theme_number("popup-item-height", 28.0F),
                                measure_text("Ag", combo_box_font()).height + 10.0F));
    std::size_t match = 0;
    if (impl_->filtering()) {
        auto summary = impl_->count() ? std::to_string(impl_->count()) + " results" : "No matches";
        const int active = impl_->source(impl_->highlighted_index);
        if (active >= 0) {
            summary += ", " + impl_->items[active];
        }
        impl_->editor->ensure_accessible().set_description(summary);
    }
    for (std::size_t index = 0; index < impl_->accessible_items.size(); ++index) {
        auto& item = impl_->accessible_items[index];
        const bool included =
            !impl_->filtering() ||
            (match < impl_->count() && impl_->matches[match] == static_cast<int>(index));
        const int row = included ? static_cast<int>(match++) - impl_->popup_scroll_offset : -1;
        item->allocate(row >= 0 && row < popup.visible_count
                           ? Rect{popup.bounds.x + 1,
                                  popup.bounds.y + 1 + static_cast<float>(row) * popup.item_height,
                                  popup.bounds.width - 2,
                                  popup.item_height}
                           : Rect{});
        item->set_state_flag(StateFlags::Selected,
                             static_cast<int>(index) == impl_->selected_index);
        item->ensure_accessible().set_hidden(!impl_->popup_open || !included);
    }
}

bool ComboBox::handle_mouse_event(const MouseEvent& event) {
    const auto keep_alive = weak_from_this().lock();
    if (((event.type == MouseEvent::Type::Press || event.type == MouseEvent::Type::Release) &&
         event.button != 1) ||
        impl_->items.empty()) {
        return false;
    }

    const auto popup =
        popup_geometry(allocation(),
                       impl_->popup_rows(),
                       std::max(theme_number("popup-item-height", 28.0F),
                                measure_text("Ag", combo_box_font()).height + 10.0F));
    const auto point = Point{event.x, event.y};
    const int item_count = static_cast<int>(impl_->count());

    switch (event.type) {
    case MouseEvent::Type::Press:
        impl_->armed = allocation().contains(point);
        impl_->armed_index =
            impl_->popup_open ? popup_index_at(popup, point, impl_->popup_scroll_offset) : -1;
        return impl_->armed || impl_->armed_index >= 0;
    case MouseEvent::Type::Release: {
        const bool release_on_field = allocation().contains(point);
        const auto release_index = popup_index_at(popup, point, impl_->popup_scroll_offset);
        bool consumed = false;

        if (impl_->armed_index >= 0) {
            const int source = impl_->source(release_index);
            consumed = release_index == impl_->armed_index && source >= 0;
            close_popup(true);
            if (consumed) {
                set_selected_index(source);
            }
            return consumed;
        }

        const bool activate = impl_->armed && release_on_field;
        impl_->armed = false;
        impl_->armed_index = -1;
        if (!activate) {
            return false;
        }

        preserve_damage_regions_for_next_redraw();
        if (impl_->popup_open) {
            close_popup(true);
            return true;
        }
        impl_->popup_open = true;
        start_search();
        impl_->highlighted_index = impl_->popup_open ? std::max(0, impl_->selected_index) : -1;
        impl_->popup_scroll_offset = clamp_scroll_offset(
            impl_->popup_scroll_offset, impl_->highlighted_index, item_count, popup.visible_count);
        sync_accessible_items();
        invalidate_popup_frame(*this);
        return true;
    }
    case MouseEvent::Type::Move:
        if (impl_->popup_open) {
            const int next_highlight = popup_index_at(popup, point, impl_->popup_scroll_offset);
            if (impl_->highlighted_index != next_highlight) {
                impl_->highlighted_index = next_highlight;
                sync_accessible_items();
                invalidate_popup_frame(*this);
            }
        }
        return impl_->popup_open && popup.bounds.contains(point);
    case MouseEvent::Type::Enter:
        return false;
    case MouseEvent::Type::Leave:
        if (impl_->popup_open && impl_->highlighted_index != -1) {
            impl_->highlighted_index = -1;
            sync_accessible_items();
            invalidate_popup_frame(*this);
        }
        return false;
    case MouseEvent::Type::Scroll:
    case MouseEvent::Type::DragStart:
    case MouseEvent::Type::DragUpdate:
    case MouseEvent::Type::DragEnd:
        if (!impl_->popup_open) {
            return false;
        }
        if (event.scroll_dy > 0.0F && impl_->highlighted_index > 0) {
            --impl_->highlighted_index;
            impl_->popup_scroll_offset = clamp_scroll_offset(impl_->popup_scroll_offset,
                                                             impl_->highlighted_index,
                                                             item_count,
                                                             popup.visible_count);
            sync_accessible_items();
            invalidate_popup_frame(*this);
            return true;
        }
        if (event.scroll_dy < 0.0F && impl_->highlighted_index + 1 < item_count) {
            ++impl_->highlighted_index;
            impl_->popup_scroll_offset = clamp_scroll_offset(impl_->popup_scroll_offset,
                                                             impl_->highlighted_index,
                                                             item_count,
                                                             popup.visible_count);
            sync_accessible_items();
            invalidate_popup_frame(*this);
            return true;
        }
        return false;
    }

    return false;
}

bool ComboBox::handle_key_event(const KeyEvent& event) {
    const auto keep_alive = weak_from_this().lock();
    if (event.type != KeyEvent::Type::Press || impl_->items.empty()) {
        return false;
    }

    const auto last_index = static_cast<int>(impl_->count()) - 1;
    const auto popup_visible_count =
        popup_geometry(allocation(),
                       impl_->popup_rows(),
                       std::max(theme_number("popup-item-height", 28.0F),
                                measure_text("Ag", combo_box_font()).height + 10.0F))
            .visible_count;
    auto item_count = static_cast<int>(impl_->count());
    auto update_scroll = [&] {
        impl_->popup_scroll_offset = clamp_scroll_offset(
            impl_->popup_scroll_offset, impl_->highlighted_index, item_count, popup_visible_count);
    };
    auto open_popup = [&, this](int highlight) {
        preserve_damage_regions_for_next_redraw();
        impl_->popup_open = true;
        impl_->highlighted_index = std::clamp(highlight, 0, last_index);
        start_search();
        update_scroll();
        sync_accessible_items();
        invalidate_popup_frame(*this);
    };

    if (impl_->popup_open) {
        switch (event.key) {
        case KeyCode::Escape:
            close_popup(true);
            return true;
        case KeyCode::Up: {
            if (!item_count) {
                return true;
            }
            if (impl_->highlighted_index < 0) {
                impl_->highlighted_index =
                    impl_->filtering() ? 0 : std::max(0, impl_->selected_index);
            } else if (impl_->highlighted_index > 0) {
                --impl_->highlighted_index;
            }
            update_scroll();
            sync_accessible_items();
            invalidate_popup_frame(*this);
            return true;
        }
        case KeyCode::Down: {
            if (!item_count) {
                return true;
            }
            if (impl_->highlighted_index < 0) {
                impl_->highlighted_index =
                    impl_->filtering() ? 0 : std::max(0, impl_->selected_index);
            } else if (impl_->highlighted_index < last_index) {
                ++impl_->highlighted_index;
            }
            update_scroll();
            sync_accessible_items();
            invalidate_popup_frame(*this);
            return true;
        }
        case KeyCode::Home:
            impl_->highlighted_index = 0;
            update_scroll();
            sync_accessible_items();
            invalidate_popup_frame(*this);
            return true;
        case KeyCode::End:
            impl_->highlighted_index = last_index;
            update_scroll();
            sync_accessible_items();
            invalidate_popup_frame(*this);
            return true;
        case KeyCode::Return:
        case KeyCode::Space: {
            if (impl_->filtering() && event.key == KeyCode::Space) {
                return false;
            }
            const int source = impl_->source(impl_->highlighted_index);
            if (source < 0 && impl_->filtering()) {
                return true;
            }
            close_popup(true);
            if (source >= 0) {
                set_selected_index(source);
            }
            return true;
        }
        default:
            return false;
        }
    }

    switch (event.key) {
    case KeyCode::Up:
        open_popup(impl_->selected_index >= 0 ? impl_->selected_index : last_index);
        return true;
    case KeyCode::Down:
    case KeyCode::Space:
    case KeyCode::Return:
        open_popup(std::max(0, impl_->selected_index));
        return true;
    case KeyCode::Left:
        if (impl_->selected_index < 0) {
            set_selected_index(last_index);
        } else {
            set_selected_index((impl_->selected_index + last_index) %
                               static_cast<int>(impl_->items.size()));
        }
        return true;
    case KeyCode::Right:
        if (impl_->selected_index < 0) {
            set_selected_index(0);
        } else {
            set_selected_index((impl_->selected_index + 1) % static_cast<int>(impl_->items.size()));
        }
        return true;
    default:
        return false;
    }
}

bool ComboBox::hit_test(Point point) const {
    if (Widget::hit_test(point)) {
        return true;
    }

    if (!impl_->popup_open) {
        return false;
    }

    const auto popup =
        popup_geometry(allocation(),
                       impl_->popup_rows(),
                       std::max(theme_number("popup-item-height", 28.0F),
                                measure_text("Ag", combo_box_font()).height + 10.0F));
    return popup.bounds.contains(point);
}

std::vector<Rect> ComboBox::damage_regions() const {
    if (!impl_->popup_open || impl_->items.empty()) {
        return Widget::damage_regions();
    }

    auto regions = std::vector<Rect>{allocation()};
    const auto popup =
        popup_geometry(allocation(),
                       impl_->popup_rows(),
                       std::max(theme_number("popup-item-height", 28.0F),
                                measure_text("Ag", combo_box_font()).height + 10.0F));
    if (popup.visible_count > 0) {
        regions.push_back(popup.bounds);
    }
    return regions;
}

CursorShape ComboBox::cursor_shape() const {
    return CursorShape::PointingHand;
}

void ComboBox::on_focus_changed(bool focused) {
    if (!focused && !impl_->filtering()) {
        close_popup(false);
    }
}

void ComboBox::snapshot(SnapshotContext& ctx) const {
    const auto a = allocation();
    const float corner_radius = theme_number("corner-radius", 10.0F);
    const float popup_radius = theme_number("popup-radius", 12.0F);
    const float selection_radius = theme_number("selection-radius", 8.0F);
    auto body = a;

    if (has_flag(state_flags(), StateFlags::Focused)) {
        ctx.add_rounded_rect(a, theme_color("focus-ring-color"), corner_radius + 2.0F);
        body = {a.x + 2.0F, a.y + 2.0F, a.width - 4.0F, a.height - 4.0F};
    }

    ctx.add_rounded_rect(
        body, theme_color("background", Color{1.0F, 1.0F, 1.0F, 1.0F}), corner_radius);
    ctx.add_border(
        body, theme_color("border-color", Color{0.8F, 0.82F, 0.86F, 1.0F}), 1.0F, corner_radius);
    Rect inner = {body.x + 1.0F,
                  body.y + 1.0F,
                  std::max(0.0F, body.width - 2.0F),
                  std::max(0.0F, body.height - 2.0F)};

    // "divided" renders the chevron in a border-separated segment (the
    // Windows pattern); "capsule" renders it in a small accent capsule inside
    // the control (the macOS NSPopUpButton pattern). Per-family rule choice.
    const bool capsule_chevron = theme_string("chevron-style", "divided") == "capsule";
    const float arrow_width = 28.0F;
    if (!capsule_chevron) {
        ctx.add_color_rect({inner.right() - arrow_width, inner.y, 1.0F, inner.height},
                           theme_color("border-color", Color{0.8F, 0.82F, 0.86F, 1.0F}));
    }

    const auto font = combo_box_font();
    auto text = selected_text();
    if (!text.empty()) {
        const auto measured = measure_text(text, font);
        const float text_y = inner.y + std::max(0.0F, (inner.height - measured.height) * 0.5F);
        add_text_elided(ctx,
                        {inner.x + 12.0F, text_y},
                        text,
                        std::max(0.0F, inner.width - arrow_width - 24.0F),
                        theme_color("text-color"),
                        font);
    }

    // Chevron as a stroked polyline: an ASCII "v"/"^" glyph reads as a typed
    // letter at UI sizes, while a drawn chevron stays geometric and
    // theme-tinted in every family.
    const auto arrow_color = theme_color("chevron-color", Color{0.45F, 0.48F, 0.54F, 1.0F});
    const float chevron_half_width = 4.0F;
    const float chevron_half_height = 2.25F;
    const float chevron_thickness = 1.6F;
    const float tip_offset = impl_->popup_open ? -chevron_half_height : chevron_half_height;
    const auto draw_chevron = [&](float center_x, float center_y) {
        const float tip_y = center_y + tip_offset;
        const float base_y = center_y - tip_offset;
        ctx.add_line({center_x - chevron_half_width, base_y},
                     {center_x, tip_y},
                     arrow_color,
                     chevron_thickness);
        ctx.add_line({center_x, tip_y},
                     {center_x + chevron_half_width, base_y},
                     arrow_color,
                     chevron_thickness);
    };
    if (capsule_chevron) {
        const float capsule_height = std::max(0.0F, inner.height - 8.0F);
        const float capsule_width = 18.0F;
        const Rect capsule = {
            inner.right() - capsule_width - 4.0F,
            inner.y + std::max(0.0F, (inner.height - capsule_height) * 0.5F),
            capsule_width,
            capsule_height,
        };
        ctx.add_rounded_rect(capsule,
                             theme_color("chevron-background", Color{0.21F, 0.52F, 0.89F, 1.0F}),
                             std::max(2.0F, corner_radius - 2.0F));
        draw_chevron(capsule.x + (capsule.width * 0.5F), capsule.y + (capsule.height * 0.5F));
    } else {
        draw_chevron(inner.right() - (arrow_width * 0.5F), inner.y + (inner.height * 0.5F));
    }

    if (impl_->filtering()) {
        Widget::snapshot(ctx);
    }
    if (!impl_->popup_open || impl_->items.empty()) {
        return;
    }

    const auto popup =
        popup_geometry(allocation(),
                       impl_->popup_rows(),
                       std::max(theme_number("popup-item-height", 28.0F),
                                measure_text("Ag", combo_box_font()).height + 10.0F));
    if (popup.visible_count <= 0) {
        return;
    }

    ctx.push_overlay_container(popup.bounds);
    ctx.add_rounded_rect(
        {popup.bounds.x, popup.bounds.y + 1.0F, popup.bounds.width, popup.bounds.height},
        Color{0.08F, 0.12F, 0.18F, 0.05F},
        popup_radius + 1.0F);
    ctx.add_rounded_rect(
        popup.bounds,
        theme_color("popup-background", theme_color("background", Color{1.0F, 1.0F, 1.0F, 1.0F})),
        popup_radius);
    ctx.add_border(popup.bounds,
                   theme_color("popup-border-color",
                               theme_color("border-color", Color{0.8F, 0.82F, 0.86F, 1.0F})),
                   1.0F,
                   popup_radius);
    Rect popup_inner = {
        popup.bounds.x + 1.0F,
        popup.bounds.y + 1.0F,
        std::max(0.0F, popup.bounds.width - 2.0F),
        std::max(0.0F, popup.bounds.height - 2.0F),
    };

    const auto text_color = theme_color("text-color");
    const auto hover_bg = theme_color("popup-hover-background");
    const auto selected_bg = theme_color("popup-selected-background");

    float row_y = popup_inner.y;
    const int item_count = static_cast<int>(impl_->count());
    if (!item_count) {
        add_text_elided(ctx,
                        {popup_inner.x + 12.0F, row_y + 4.0F},
                        "No matches",
                        std::max(0.0F, popup_inner.width - 24.0F),
                        text_color,
                        font);
    }
    const int effective_scroll = clamp_scroll_offset(
        impl_->popup_scroll_offset, impl_->highlighted_index, item_count, popup.visible_count);
    for (int row = 0; row < popup.visible_count; ++row) {
        const int index = row + effective_scroll;
        if (index < 0 || index >= item_count) {
            row_y += popup.item_height;
            continue;
        }
        const int source = impl_->source(index);
        const bool selected = source == impl_->selected_index;
        const bool highlighted = index == impl_->highlighted_index;
        Color row_bg = selected ? selected_bg : Color{};
        if (highlighted) {
            row_bg = hover_bg;
        }
        if (selected || highlighted) {
            ctx.add_rounded_rect({popup_inner.x + 4.0F,
                                  row_y + 2.0F,
                                  popup_inner.width - 8.0F,
                                  popup.item_height - 4.0F},
                                 row_bg,
                                 selection_radius);
        }

        const auto& item_text = impl_->items[static_cast<std::size_t>(source)];
        const auto item_size = measure_text(item_text, font);
        const float text_y = row_y + std::max(0.0F, (popup.item_height - item_size.height) * 0.5F);
        add_text_elided(ctx,
                        {popup_inner.x + 12.0F, text_y},
                        item_text,
                        std::max(0.0F, popup_inner.width - 24.0F),
                        text_color,
                        font);
        row_y += popup.item_height;
    }
    ctx.pop_container();
}

} // namespace nk
