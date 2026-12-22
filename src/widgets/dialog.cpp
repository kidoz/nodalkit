#include <algorithm>
#include <cstddef>
#include <nk/layout/constraints.h>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <nk/render/snapshot_context.h>
#include <nk/text/font.h>
#include <nk/widgets/button.h>
#include <nk/widgets/dialog.h>

namespace nk {

namespace {

FontDescriptor dialog_title_font() {
    return FontDescriptor{
        .family = {},
        .size = 16.0F,
        .weight = FontWeight::Medium,
    };
}

FontDescriptor dialog_body_font() {
    return FontDescriptor{
        .family = {},
        .size = 13.5F,
        .weight = FontWeight::Regular,
    };
}

constexpr float ButtonHeight = 36.0F;
constexpr float ButtonMinimumWidth = 88.0F;
constexpr float ButtonSpacing = 8.0F;

} // namespace

struct Dialog::Impl {
    std::string title;
    std::string message;
    std::shared_ptr<Widget> content;
    bool presented = false;
    mutable bool backdrop_dirty = false;
    DialogPresentationStyle presentation_style = DialogPresentationStyle::Default;
    float minimum_panel_width = 280.0F;
    DialogResponse default_response = DialogResponse::Accept;
    Rect panel_bounds{};
    Rect previous_panel_bounds{};
    bool has_previous_panel_bounds = false;

    // Response buttons are real child widgets, so they take focus, Tab
    // traversal, and pointer input like any button, and assistive technology
    // can find and press them.
    struct ButtonEntry {
        std::shared_ptr<Button> button;
        DialogResponse response = DialogResponse::None;
        int custom_id = -1;
    };

    std::vector<ButtonEntry> buttons;

    struct ButtonLayout {
        std::vector<Rect> bounds;
        float height = 0;
    };

    [[nodiscard]] ButtonLayout layout_buttons(float available_width) const {
        ButtonLayout layout;
        float x = 0;
        float y = 0;
        float row_height = 0;
        std::size_t row_start = 0;
        const auto align_row = [&] {
            const float offset = std::max(0.0F, available_width - x);
            for (std::size_t index = row_start; index < layout.bounds.size(); ++index) {
                layout.bounds[index].x += offset;
            }
        };
        for (const auto& entry : buttons) {
            const auto request = entry.button->measure_for_diagnostics(Constraints::unbounded());
            const float width =
                std::min(available_width, std::max(ButtonMinimumWidth, request.natural_width));
            const float height = std::max(ButtonHeight, request.natural_height);
            if (x > 0 && x + ButtonSpacing + width > available_width) {
                align_row();
                row_start = layout.bounds.size();
                y += row_height + ButtonSpacing;
                x = 0;
                row_height = 0;
            }
            if (x > 0) {
                x += ButtonSpacing;
            }
            layout.bounds.push_back({x, y, width, height});
            x += width;
            row_height = std::max(row_height, height);
        }
        align_row();
        layout.height = y + row_height;
        return layout;
    }

    [[nodiscard]] float button_width(const ButtonEntry& entry) const {
        return std::max(
            ButtonMinimumWidth,
            entry.button->measure_for_diagnostics(Constraints::unbounded()).natural_width);
    }

    Signal<DialogResponse> on_response;
    int custom_response_id = -1;
    bool custom_id_from_button = false;
};

std::shared_ptr<Dialog> Dialog::create(std::string title, std::string message) {
    return std::shared_ptr<Dialog>(new Dialog(std::move(title), std::move(message)));
}

Dialog::Dialog(std::string title, std::string message) : impl_(std::make_unique<Impl>()) {
    impl_->title = std::move(title);
    impl_->message = std::move(message);
    add_style_class("dialog");
    auto& accessible = ensure_accessible();
    accessible.set_role(AccessibleRole::Dialog);
    accessible.set_name(impl_->title);
    accessible.set_description(impl_->message);
}

Dialog::~Dialog() = default;

void Dialog::add_button(std::string label, DialogResponse response) {
    add_button(std::move(label), response, DialogButtonStyle::Normal);
}

void Dialog::add_button(std::string label, DialogResponse response, DialogButtonStyle style) {
    append_response_button(std::move(label), response, -1, style);
}

void Dialog::add_custom_button(std::string label, int id, DialogButtonStyle style) {
    append_response_button(std::move(label), DialogResponse::Custom, id, style);
}

void Dialog::append_response_button(std::string label,
                                    DialogResponse response,
                                    int custom_id,
                                    DialogButtonStyle style) {
    auto button = Button::create(std::move(label));
    button->add_style_class("dialog-button");
    if (style == DialogButtonStyle::Destructive) {
        button->add_style_class("destructive");
    }
    (void)button->on_clicked().connect([weak = weak_from_this(), response, custom_id] {
        if (auto widget = weak.lock()) {
            auto& dialog = static_cast<Dialog&>(*widget);
            if (response == DialogResponse::Custom) {
                dialog.impl_->custom_response_id = custom_id;
                dialog.impl_->custom_id_from_button = true;
            }
            dialog.close(response);
        }
    });
    append_child(button);
    impl_->buttons.push_back(Impl::ButtonEntry{std::move(button), response, custom_id});
    queue_layout();
    queue_redraw();
}

void Dialog::set_content(std::shared_ptr<Widget> content) {
    // Content precedes the buttons in focus and reading order.
    replace_child(impl_->content, std::move(content), 0);
    queue_layout();
    queue_redraw();
}

void Dialog::set_presentation_style(DialogPresentationStyle style) {
    if (impl_->presentation_style == style) {
        return;
    }
    impl_->presentation_style = style;
    queue_layout();
    queue_redraw();
}

void Dialog::set_minimum_panel_width(float width) {
    width = std::max(120.0F, width);
    if (impl_->minimum_panel_width == width) {
        return;
    }
    impl_->minimum_panel_width = width;
    queue_layout();
    queue_redraw();
}

void Dialog::set_default_response(DialogResponse response) {
    impl_->default_response = response;
}

void Dialog::set_response_enabled(DialogResponse response, bool enabled) {
    for (auto& entry : impl_->buttons) {
        if (entry.response == response) {
            entry.button->set_sensitive(enabled);
        }
    }
}

void Dialog::present(Window& parent) {
    if (impl_->presented && host_window() == &parent) {
        return;
    }

    auto keep_alive = shared_from_this();
    if (is_presented()) {
        host_window()->dismiss_overlay(*this);
        if (is_presented()) {
            return;
        }
    }

    require_detached();
    impl_->presented = true;
    impl_->backdrop_dirty = true;
    parent.show_overlay(keep_alive, true);
    if (!is_presented() || host_window() != &parent) {
        return;
    }

    // Move focus into the dialog so keyboard and assistive-technology users
    // land on it; the window restores the previous focus when it closes.
    const auto default_button =
        std::ranges::find(impl_->buttons, impl_->default_response, &Impl::ButtonEntry::response);
    if (default_button != impl_->buttons.end() && default_button->button->is_sensitive()) {
        default_button->button->grab_focus();
    } else if (!impl_->buttons.empty()) {
        impl_->buttons.front().button->grab_focus();
    }
}

void Dialog::on_host_window_changed(Window* window) {
    if (!window) {
        impl_->presented = false;
    }
}

bool Dialog::is_presented() const {
    return impl_->presented && host_window() != nullptr;
}

void Dialog::close(DialogResponse response) {
    auto keep_alive = shared_from_this();
    (void)keep_alive;
    if (response != DialogResponse::Custom || !impl_->custom_id_from_button) {
        if (response != DialogResponse::Custom) {
            impl_->custom_response_id = -1;
        } else {
            const auto match = std::ranges::find(
                impl_->buttons, DialogResponse::Custom, &Impl::ButtonEntry::response);
            impl_->custom_response_id = match != impl_->buttons.end() ? match->custom_id : -1;
        }
    }
    impl_->custom_id_from_button = false;
    const bool was_presented = is_presented();
    impl_->presented = false;
    if (was_presented) {
        impl_->backdrop_dirty = true;
        host_window()->dismiss_overlay(*this);
    }
    impl_->on_response.emit(response);
}

Signal<DialogResponse>& Dialog::on_response() {
    return impl_->on_response;
}

int Dialog::custom_response_id() const {
    return impl_->custom_response_id;
}

SizeRequest Dialog::measure(const Constraints& /*constraints*/) const {
    constexpr float padding = 20.0F;
    constexpr float spacing = 12.0F;
    constexpr float min_height = 140.0F;
    const float min_width = impl_->minimum_panel_width;

    const auto title_size = measure_text(impl_->title, dialog_title_font());
    const auto message_size =
        impl_->message.empty() ? Size{} : measure_text(impl_->message, dialog_body_font());

    float buttons_width = 0.0F;
    for (const auto& entry : impl_->buttons) {
        buttons_width += impl_->button_width(entry);
    }
    if (!impl_->buttons.empty()) {
        buttons_width += ButtonSpacing * static_cast<float>(impl_->buttons.size() - 1);
    }

    SizeRequest content_req{};
    if (impl_->content) {
        content_req = impl_->content->measure_for_diagnostics(Constraints::unbounded());
    }

    const float natural_width = std::max({min_width,
                                          title_size.width + (padding * 2.0F),
                                          message_size.width + (padding * 2.0F),
                                          content_req.natural_width + (padding * 2.0F),
                                          buttons_width + (padding * 2.0F)});
    float natural_height = padding + title_size.height;
    if (!impl_->message.empty() || impl_->content) {
        natural_height += spacing;
    }
    natural_height += impl_->content ? content_req.natural_height : message_size.height;
    if (!impl_->buttons.empty()) {
        natural_height +=
            spacing + impl_->layout_buttons(std::max(0.0F, natural_width - padding * 2)).height;
    }
    natural_height += padding;

    return {min_width, min_height, natural_width, std::max(min_height, natural_height)};
}

void Dialog::allocate(const Rect& allocation) {
    Widget::allocate(allocation);

    constexpr float margin = 24.0F;
    constexpr float padding = 20.0F;
    constexpr float spacing = 12.0F;

    const auto preferred = measure(Constraints::tight(allocation.size()));
    // Honor the dialog's minimum size even when the allocation minus margins would be smaller
    // (std::clamp requires lo <= hi, and the min-size can legitimately exceed the inset).
    const float width_lo = std::min(preferred.minimum_width, allocation.width);
    const float width_hi = std::max(width_lo, std::max(0.0F, allocation.width - (margin * 2.0F)));
    const float panel_width = std::clamp(preferred.natural_width, width_lo, width_hi);
    const float inner_width = std::max(0.0F, panel_width - padding * 2);
    const auto title_size = measure_text_wrapped(impl_->title, dialog_title_font(), inner_width);
    const auto message_size =
        impl_->message.empty()
            ? Size{}
            : measure_text_wrapped(impl_->message, dialog_body_font(), inner_width);
    const auto buttons = impl_->layout_buttons(inner_width);
    float body_height = message_size.height;
    if (impl_->content) {
        body_height = impl_->content->has_height_for_width()
                          ? impl_->content->height_for_width(inner_width)
                          : impl_->content
                                ->measure_for_diagnostics(
                                    {0, 0, inner_width, Constraints::unbounded().max_height})
                                .natural_height;
    }
    float desired_height = padding * 2 + title_size.height + body_height;
    if (!impl_->message.empty() || impl_->content) {
        desired_height += spacing;
    }
    if (!impl_->buttons.empty()) {
        desired_height += buttons.height + spacing;
    }
    const float height_lo = std::min(preferred.minimum_height, allocation.height);
    const float top_margin =
        impl_->presentation_style == DialogPresentationStyle::Sheet ? margin : 0;
    const float height_hi = std::max(height_lo, std::max(0.0F, allocation.height - margin * 2));
    const float panel_height =
        std::min(std::max(height_lo, desired_height),
                 std::max(0.0F, std::min(height_hi, allocation.height - top_margin)));

    const float panel_x = allocation.x + std::max(0.0F, (allocation.width - panel_width) * 0.5F);
    float panel_y = allocation.y + std::max(0.0F, (allocation.height - panel_height) * 0.5F);
    if (impl_->presentation_style == DialogPresentationStyle::Sheet) {
        panel_y = allocation.y + margin;
    }

    const Rect next_panel_bounds{panel_x, panel_y, panel_width, panel_height};
    if (impl_->panel_bounds != next_panel_bounds && impl_->panel_bounds.width > 0.0F &&
        impl_->panel_bounds.height > 0.0F) {
        impl_->previous_panel_bounds = impl_->panel_bounds;
        impl_->has_previous_panel_bounds = true;
    }
    impl_->panel_bounds = next_panel_bounds;

    const float inner_x = impl_->panel_bounds.x + padding;
    float current_y = impl_->panel_bounds.y + padding + title_size.height;
    if (!impl_->message.empty() || impl_->content) {
        current_y += spacing;
    }
    float content_bottom = impl_->panel_bounds.bottom() - padding;
    if (!impl_->buttons.empty()) {
        content_bottom -= buttons.height + spacing;
    }
    if (impl_->content) {
        impl_->content->allocate(
            {inner_x, current_y, inner_width, std::max(0.0F, content_bottom - current_y)});
    }
    const float button_y = impl_->panel_bounds.bottom() - padding - buttons.height;
    for (std::size_t index = 0; index < impl_->buttons.size(); ++index) {
        auto bounds = buttons.bounds[index];
        bounds.x += inner_x;
        bounds.y += button_y;
        impl_->buttons[index].button->allocate(bounds);
    }
}

bool Dialog::handle_mouse_event(const MouseEvent& event) {
    // Buttons and content handle their own input; the dialog swallows the
    // rest so nothing behind the modal panel reacts.
    return impl_->presented && allocation().contains({event.x, event.y});
}

bool Dialog::handle_key_event(const KeyEvent& event) {
    if (!impl_->presented || event.type != KeyEvent::Type::Press) {
        return false;
    }

    if (event.key == KeyCode::Escape) {
        auto cancel =
            std::ranges::find(impl_->buttons, DialogResponse::Cancel, &Impl::ButtonEntry::response);
        if (cancel == impl_->buttons.end() || cancel->button->is_sensitive()) {
            close(cancel != impl_->buttons.end() ? cancel->response : DialogResponse::Close);
        }
        return true;
    }

    if (event.key == KeyCode::Return || event.key == KeyCode::Space) {
        auto accept = std::ranges::find(
            impl_->buttons, impl_->default_response, &Impl::ButtonEntry::response);
        if (accept != impl_->buttons.end()) {
            if (accept->button->is_sensitive()) {
                close(accept->response);
            }
            return true;
        }
        if (!impl_->buttons.empty()) {
            if (impl_->buttons.front().button->is_sensitive()) {
                close(impl_->buttons.front().response);
            }
            return true;
        }
        close(DialogResponse::Close);
        return true;
    }

    return false;
}

bool Dialog::hit_test(Point point) const {
    return impl_->presented && allocation().contains(point);
}

std::vector<Rect> Dialog::damage_regions() const {
    if (!impl_->presented) {
        return {};
    }

    if (impl_->backdrop_dirty) {
        return {allocation()};
    }

    constexpr float shadow_offset = 2.0F;
    if (impl_->panel_bounds.width <= 0.0F || impl_->panel_bounds.height <= 0.0F) {
        return {allocation()};
    }

    std::vector<Rect> regions;
    regions.push_back({
        impl_->panel_bounds.x,
        impl_->panel_bounds.y,
        impl_->panel_bounds.width,
        impl_->panel_bounds.height + shadow_offset,
    });
    if (impl_->has_previous_panel_bounds && impl_->previous_panel_bounds.width > 0.0F &&
        impl_->previous_panel_bounds.height > 0.0F) {
        regions.push_back({
            impl_->previous_panel_bounds.x,
            impl_->previous_panel_bounds.y,
            impl_->previous_panel_bounds.width,
            impl_->previous_panel_bounds.height + shadow_offset,
        });
    }
    return regions;
}

void Dialog::snapshot(SnapshotContext& ctx) const {
    if (!impl_->presented) {
        return;
    }

    constexpr float padding = 20.0F;
    constexpr float spacing = 12.0F;
    constexpr float corner_radius = 16.0F;

    ctx.push_overlay_container(allocation());
    ctx.add_color_rect(allocation(), Color{0.07F, 0.09F, 0.12F, 0.28F});
    ctx.add_rounded_rect({impl_->panel_bounds.x,
                          impl_->panel_bounds.y + 2.0F,
                          impl_->panel_bounds.width,
                          impl_->panel_bounds.height},
                         Color{0.08F, 0.12F, 0.18F, 0.08F},
                         corner_radius + 1.0F);
    ctx.add_rounded_rect(impl_->panel_bounds,
                         theme_color("dialog-background", Color{0.98F, 0.98F, 0.99F, 1.0F}),
                         corner_radius);
    ctx.add_border(impl_->panel_bounds,
                   theme_color("dialog-border-color", Color{0.82F, 0.84F, 0.88F, 1.0F}),
                   1.0F,
                   corner_radius);

    const auto title_font = dialog_title_font();
    const auto body_font = dialog_body_font();
    const float inner_width = std::max(0.0F, impl_->panel_bounds.width - padding * 2);
    const auto title_size = measure_text_wrapped(impl_->title, title_font, inner_width);
    const float inner_x = impl_->panel_bounds.x + padding;
    float current_y = impl_->panel_bounds.y + padding;
    ctx.add_wrapped_text({inner_x, current_y},
                         impl_->title,
                         theme_color("dialog-title-color", Color{0.1F, 0.1F, 0.12F, 1.0F}),
                         title_font,
                         inner_width);
    current_y += title_size.height;

    if (!impl_->message.empty() && !impl_->content) {
        current_y += spacing;
        const auto message_size = measure_text_wrapped(impl_->message, body_font, inner_width);
        ctx.add_wrapped_text({inner_x, current_y},
                             impl_->message,
                             theme_color("dialog-text-color", Color{0.26F, 0.29F, 0.33F, 1.0F}),
                             body_font,
                             inner_width);
        current_y += message_size.height;
    }

    Widget::snapshot(ctx);
    ctx.pop_container();
    impl_->backdrop_dirty = false;
    impl_->has_previous_panel_bounds = false;
}

} // namespace nk
