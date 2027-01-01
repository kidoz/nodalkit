#include "../style/text_scale.h"
#include "../text/text_boundaries.h"
#include "../text/text_clipboard.h"
#include "../text/text_edit_buffer.h"
#include "code_lexer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <nk/platform/application.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/platform/window.h>
#include <nk/render/snapshot_context.h>
#include <nk/text/font.h>
#include <nk/widgets/code_editor.h>
#include <nk/widgets/rich_text_editor.h>
#include <nk/widgets/text_area.h>
#include <optional>
#include <string>
#include <vector>

namespace nk {

namespace {

FontDescriptor text_area_font() {
    return FontDescriptor{
        .family = {},
        .size = 13.5F,
        .weight = FontWeight::Regular,
    };
}

std::vector<std::string_view> split_lines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto pos = text.find('\n', start);
        if (pos == std::string_view::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, pos - start));
        start = pos + 1;
    }
    if (lines.empty()) {
        lines.emplace_back();
    }
    return lines;
}

struct TextLine {
    std::size_t start;
    std::string_view text;
};

TextLine line_at(std::string_view text, std::size_t position) {
    const auto previous_newline =
        position > 0 ? text.rfind('\n', position - 1) : std::string_view::npos;
    const auto start = previous_newline == std::string_view::npos ? 0 : previous_newline + 1;
    const auto next_newline = text.find('\n', position);
    const auto end = next_newline == std::string_view::npos ? text.size() : next_newline;
    return {.start = start, .text = text.substr(start, end - start)};
}

std::size_t previous_text_boundary(std::string_view text, std::size_t position) {
    if (position == 0) {
        return 0;
    }
    if (text[position - 1] == '\n') {
        return position - 1;
    }
    const auto line = line_at(text, position);
    return line.start + detail::previous_grapheme_boundary(line.text, position - line.start);
}

std::size_t next_text_boundary(std::string_view text, std::size_t position) {
    if (position == text.size()) {
        return position;
    }
    if (text[position] == '\n') {
        return position + 1;
    }
    const auto line = line_at(text, position);
    return line.start + detail::next_grapheme_boundary(line.text, position - line.start);
}

} // namespace

struct TextArea::Impl {
    detail::TextEditBuffer edit;
    std::string placeholder;
    bool editable = true;
    int visible_rows = 4;
    Signal<> text_changed;
    enum class MouseSelection { Character, Word, Line };
    bool selecting = false;
    MouseSelection selection_mode = MouseSelection::Character;
    std::size_t mouse_base_start = 0;
    std::size_t mouse_base_end = 0;
    float scroll_x = 0.0F;
    float scroll_y = 0.0F;
    float content_width = 0.0F;
    bool code = false, had_folds = false, had_formats = false;
    std::map<std::size_t, std::size_t> folds;
    std::vector<std::size_t> source_lines;
    std::vector<std::size_t> line_starts{0};
    std::vector<std::size_t> display_line_starts{0};
    std::string display_text;
    std::optional<float> preferred_x;
    bool focused_state = false;
    std::vector<float> display_line_widths{0.0F};
    bool metrics_valid = false;
    bool metrics_dirty = true;
    const Window* metrics_window = nullptr;
    float metrics_text_scale = 1.0F;
    float metrics_device_scale = 1.0F;
    std::optional<std::string> metrics_system_font;

    void refresh_content_metrics(const TextArea& owner);
};

void TextArea::Impl::refresh_content_metrics(const TextArea& owner) {
    const auto* window = owner.host_window();
    const auto* app = Application::instance();
    const auto system_font = window != nullptr && app != nullptr
                                 ? app->system_preferences().system_font_name
                                 : std::optional<std::string>{};
    const float scale = detail::text_scale();
    const float device_scale = window != nullptr ? window->scale_factor() : 1.0F;
    const bool same_metrics = metrics_valid && metrics_window == window &&
                              metrics_text_scale == scale && metrics_device_scale == device_scale &&
                              metrics_system_font == system_font;
    const bool reuse_widths =
        same_metrics && folds.empty() && !had_folds && edit.formats.empty() && !had_formats;
    if (!metrics_dirty && same_metrics) {
        return;
    }

    const auto composition = edit.has_preedit() ? std::optional(edit.display_text()) : std::nullopt;
    const std::string_view next_text = composition ? *composition : std::string_view(edit.text);
    const auto next_lines = split_lines(next_text);
    std::size_t prefix = 0;
    std::size_t suffix = 0;
    if (reuse_widths) {
        const auto previous_lines = split_lines(display_text);
        const auto common = std::min(previous_lines.size(), next_lines.size());
        while (prefix < common && previous_lines[prefix] == next_lines[prefix]) {
            ++prefix;
        }
        while (suffix < common - prefix && previous_lines[previous_lines.size() - suffix - 1] ==
                                               next_lines[next_lines.size() - suffix - 1]) {
            ++suffix;
        }
    }

    // Reuse both ends of the document across edits, undo and composition changes.
    // Only the changed line range needs shaping; line offsets remain byte-based.
    const auto first = display_line_widths.begin() + static_cast<std::ptrdiff_t>(prefix);
    const auto last = display_line_widths.end() - static_cast<std::ptrdiff_t>(suffix);
    const bool removed_widest = !reuse_widths || std::find(first, last, content_width) != last;
    std::vector<float> changed_widths;
    changed_widths.reserve(next_lines.size() - prefix - suffix);
    float next_width = content_width;
    std::size_t offset =
        prefix ? display_line_starts[prefix - 1] + next_lines[prefix - 1].size() + 1 : 0;
    for (std::size_t row = prefix; row < next_lines.size() - suffix; ++row) {
        const float width = owner.layout_line(next_lines[row], offset);
        offset += next_lines[row].size() + 1;
        changed_widths.push_back(width);
        next_width = std::max(next_width, width);
    }
    const auto insertion = display_line_widths.erase(first, last);
    display_line_widths.insert(insertion, changed_widths.begin(), changed_widths.end());
    // A maximum scan reads cached floats, including when the widest line shrinks.
    content_width = removed_widest
                        ? *std::max_element(display_line_widths.begin(), display_line_widths.end())
                        : next_width;

    display_line_starts.clear();
    display_line_starts.reserve(next_lines.size());
    std::size_t start = 0;
    for (const auto line : next_lines) {
        display_line_starts.push_back(start);
        start += line.size() + 1;
    }
    if (code) {
        source_lines.clear();
        std::size_t out = 0;
        for (std::size_t row = 0; row < next_lines.size(); ++row) {
            source_lines.push_back(row);
            display_line_starts[out++] = display_line_starts[row];
            if (auto fold = folds.find(row); fold != folds.end()) {
                row = fold->second;
            }
        }
        display_line_starts.resize(out);
    }
    display_text = next_text;
    if (!composition) {
        line_starts = display_line_starts;
    } else {
        line_starts.clear();
        start = 0;
        for (const auto line : split_lines(edit.text)) {
            line_starts.push_back(start);
            start += line.size() + 1;
        }
    }
    metrics_window = window;
    metrics_text_scale = scale;
    metrics_device_scale = device_scale;
    metrics_system_font = system_font;
    had_folds = !folds.empty();
    had_formats = !edit.formats.empty();
    metrics_valid = true;
    metrics_dirty = false;
}

std::shared_ptr<TextArea> TextArea::create() {
    return std::shared_ptr<TextArea>(new TextArea());
}

TextArea::TextArea() : impl_(std::make_unique<Impl>()) {
    set_focusable(true);
    add_style_class("text-area");
    auto& accessible = ensure_accessible();
    accessible.set_role(AccessibleRole::TextInput);
    accessible.set_value(impl_->edit.text);
}

TextArea::~TextArea() = default;

std::string_view TextArea::text() const {
    return impl_->edit.text;
}

void TextArea::set_text(std::string text) {
    if (impl_->edit.text != text) {
        impl_->metrics_valid = false;
        impl_->edit.formats.clear();
        impl_->edit.text = std::move(text);
        impl_->edit.cursor = impl_->edit.text.size();
        impl_->edit.selection_anchor = impl_->edit.cursor;
        impl_->edit.reset_history();
        did_edit();
    }
}

std::string_view TextArea::placeholder() const {
    return impl_->placeholder;
}

void TextArea::set_placeholder(std::string placeholder) {
    if (impl_->placeholder != placeholder) {
        impl_->placeholder = std::move(placeholder);
        queue_redraw();
    }
}

bool TextArea::is_editable() const {
    return impl_->editable;
}

void TextArea::set_editable(bool editable) {
    if (impl_->editable != editable) {
        impl_->editable = editable;
        if (!editable) {
            clear_preedit();
        }
        impl_->edit.break_undo_group();
        impl_->selecting = false;
        queue_redraw();
    }
}

int TextArea::visible_rows() const {
    return impl_->visible_rows;
}

void TextArea::set_visible_rows(int rows) {
    rows = std::max(1, rows);
    if (impl_->visible_rows != rows) {
        impl_->visible_rows = rows;
        queue_layout();
        queue_redraw();
    }
}

Signal<>& TextArea::on_text_changed() {
    return impl_->text_changed;
}

SizeRequest TextArea::measure(const Constraints& /*constraints*/) const {
    const float row_height = line_height();
    const float min_width = theme_number("min-width", 300.0F);
    const float padding = theme_number("padding", 8.0F);
    const float h = static_cast<float>(impl_->visible_rows) * row_height + (padding * 2.0F);
    return {min_width, h, min_width, h};
}

void TextArea::allocate(const Rect& allocation) {
    Widget::allocate(allocation);
    // Attachment can replace estimated text widths with the window's shaper.
    refresh_content_metrics();
    ensure_caret_visible();
}

std::size_t TextArea::cursor_position() const {
    return impl_->edit.cursor;
}

std::size_t TextArea::selection_start() const {
    return impl_->edit.selection_start();
}

std::size_t TextArea::selection_end() const {
    return impl_->edit.selection_end();
}

bool TextArea::has_selection() const {
    return impl_->edit.has_selection();
}

void TextArea::select_all() {
    clear_preedit();
    impl_->edit.select_all();
    impl_->selecting = false;
    impl_->preferred_x.reset();
    did_select();
}

void TextArea::sync_primary_selection() const {
    detail::write_text_clipboard(
        impl_->edit.text.substr(selection_start(), selection_end() - selection_start()), true);
}

void TextArea::did_select() {
    // Character movement or a document jump can enter a hidden range.
    if (!impl_->folds.empty()) {
        const auto visible = cursor_line();
        auto line = line_at(text(), impl_->line_starts[visible]);
        if (cursor_position() > line.start + line.text.size()) {
            impl_->folds.clear();
            impl_->metrics_dirty = true;
        }
    }
    sync_primary_selection();
    ensure_caret_visible();
    queue_redraw();
}

bool TextArea::replace_selection(std::string_view text, bool typing) {
    const auto group =
        typing && !has_selection() ? detail::EditGroup::Insert : detail::EditGroup::None;
    if (!impl_->edit.replace(selection_start(), selection_end(), text, group)) {
        return false;
    }
    did_edit();
    return true;
}

Rect TextArea::text_rect() const {
    const auto a = allocation();
    const float padding = std::max(0.0F, theme_number("padding", 8.0F));
    // Focus decorations must not move hit-testing or the scroll origin.
    const float gutter = impl_->code ? std::min(a.width * .32F, 56.F * detail::text_scale()) : 0;
    return {a.x + padding + gutter,
            a.y + padding,
            std::max(0.0F, a.width - 2.0F * padding - gutter),
            std::max(0.0F, a.height - 2.0F * padding)};
}

float TextArea::line_height() const {
    return std::max(1.0F, theme_number("line-height", 20.0F) * detail::text_scale());
}

std::size_t TextArea::cursor_line() const {
    return static_cast<std::size_t>(
        std::upper_bound(impl_->line_starts.begin(), impl_->line_starts.end(), impl_->edit.cursor) -
        impl_->line_starts.begin() - 1);
}

Rect TextArea::text_input_caret_rect() const {
    impl_->refresh_content_metrics(*this);
    const auto viewport = text_rect();
    const auto position = impl_->edit.display_caret_position();
    const auto line = line_at(impl_->display_text, position);
    const auto row = static_cast<std::size_t>(std::upper_bound(impl_->display_line_starts.begin(),
                                                               impl_->display_line_starts.end(),
                                                               position) -
                                              impl_->display_line_starts.begin() - 1);
    const float x = layout_line(line.text.substr(0, position - line.start), line.start);
    return {viewport.x + x - impl_->scroll_x,
            viewport.y + static_cast<float>(row) * line_height() - impl_->scroll_y,
            1.5F,
            line_height()};
}

std::optional<WidgetTextInputState> TextArea::text_input_state() const {
    if (!impl_->editable) {
        return std::nullopt;
    }
    return WidgetTextInputState{.text = impl_->edit.text,
                                .cursor = impl_->edit.cursor,
                                .anchor = impl_->edit.selection_anchor,
                                .caret_rect = text_input_caret_rect(),
                                .composing = impl_->edit.has_preedit()};
}

void TextArea::refresh_content_metrics() {
    impl_->refresh_content_metrics(*this);
}

bool TextArea::clear_preedit() {
    if (!impl_->edit.clear_preedit()) {
        return false;
    }
    impl_->metrics_dirty = true;
    refresh_content_metrics();
    ensure_caret_visible();
    queue_redraw();
    return true;
}

void TextArea::clamp_scroll() {
    refresh_content_metrics();
    const auto viewport = text_rect();
    const float width = impl_->content_width + 2.0F;
    const float height = static_cast<float>(impl_->display_line_starts.size()) * line_height();
    impl_->scroll_x = std::clamp(impl_->scroll_x, 0.0F, std::max(0.0F, width - viewport.width));
    impl_->scroll_y = std::clamp(impl_->scroll_y, 0.0F, std::max(0.0F, height - viewport.height));
}

void TextArea::ensure_caret_visible() {
    const auto viewport = text_rect();
    clamp_scroll();
    if (viewport.width <= 0.0F || viewport.height <= 0.0F) {
        return;
    }
    const auto caret = text_input_caret_rect();
    if (caret.x < viewport.x) {
        impl_->scroll_x -= viewport.x - caret.x;
    } else if (caret.right() > viewport.right()) {
        impl_->scroll_x += caret.right() - viewport.right();
    }
    if (caret.y < viewport.y) {
        impl_->scroll_y -= viewport.y - caret.y;
    } else if (caret.bottom() > viewport.bottom()) {
        impl_->scroll_y += caret.bottom() - viewport.bottom();
    }
    clamp_scroll();
}

void TextArea::did_edit() {
    impl_->folds.clear();
    impl_->metrics_dirty = true;
    impl_->selecting = false;
    impl_->preferred_x.reset();
    refresh_content_metrics();
    ensure_caret_visible();
    ensure_accessible().set_value(impl_->edit.text);
    sync_primary_selection();
    impl_->text_changed.emit();
    queue_redraw();
}

std::size_t TextArea::position_at_x(std::string_view line, std::size_t start, float x) const {
    std::size_t best = 0;
    float distance = std::numeric_limits<float>::infinity();
    for (const auto boundary : detail::grapheme_boundaries(line)) {
        const float candidate = std::fabs(layout_line(line.substr(0, boundary), start) - x);
        if (candidate < distance) {
            best = boundary;
            distance = candidate;
        }
    }
    return best;
}

std::size_t TextArea::hit_test_cursor(Point point) const {
    const auto viewport = text_rect();
    const float row =
        std::clamp(std::floor((point.y - viewport.y + impl_->scroll_y) / line_height()),
                   0.0F,
                   static_cast<float>(impl_->display_line_starts.size() - 1));
    const auto line =
        line_at(impl_->display_text, impl_->display_line_starts[static_cast<std::size_t>(row)]);
    const auto position =
        line.start + position_at_x(line.text, line.start, point.x - viewport.x + impl_->scroll_x);
    return impl_->edit.text_position_from_display(position);
}

void TextArea::extend_mouse_selection(Point point) {
    const auto position = hit_test_cursor(point);
    if (impl_->selection_mode == Impl::MouseSelection::Character) {
        impl_->edit.move_cursor(position, true);
    } else {
        const auto line = line_at(impl_->edit.text, position);
        auto start = line.start;
        auto end = line.start + line.text.size();
        if (impl_->selection_mode == Impl::MouseSelection::Word) {
            const auto range = detail::word_selection_range(line.text, position - line.start);
            start += range.first;
            end = line.start + range.second;
        } else if (end < impl_->edit.text.size()) {
            ++end;
        }
        if (end <= impl_->mouse_base_start) {
            impl_->edit.selection_anchor = impl_->mouse_base_end;
            impl_->edit.cursor = start;
        } else {
            impl_->edit.selection_anchor = impl_->mouse_base_start;
            impl_->edit.cursor = end;
        }
        impl_->edit.break_undo_group();
    }
    impl_->preferred_x.reset();
    did_select();
}

bool TextArea::handle_mouse_event(const MouseEvent& event) {
    if (impl_->selecting && (event.type == MouseEvent::Type::Move ||
                             (event.type == MouseEvent::Type::Release && event.button == 1))) {
        extend_mouse_selection({event.x, event.y});
        if (event.type == MouseEvent::Type::Release) {
            impl_->selecting = false;
        }
        return true;
    }
    if (!allocation().contains({event.x, event.y})) {
        return false;
    }
    if (event.type == MouseEvent::Type::Scroll) {
        if (!std::isfinite(event.scroll_dx) || !std::isfinite(event.scroll_dy)) {
            return false;
        }
        const auto viewport = text_rect();
        if (viewport.width <= 0.0F || viewport.height <= 0.0F) {
            return false;
        }
        const float old_x = impl_->scroll_x;
        const float old_y = impl_->scroll_y;
        const float step = event.precise_scrolling ? 1.0F : 40.0F;
        float dx = event.scroll_dx;
        float dy = event.scroll_dy;
        if (((event.modifiers & Modifiers::Shift) != Modifiers::None) && dx == 0.0F) {
            dx = dy;
            dy = 0.0F;
        }
        impl_->scroll_x -= dx * step;
        impl_->scroll_y -= dy * step;
        clamp_scroll();
        if (old_x == impl_->scroll_x && old_y == impl_->scroll_y) {
            return false;
        }
        queue_redraw();
        return true;
    }
    if (event.type == MouseEvent::Type::Press && event.button == 3 && impl_->editable) {
        return request_paste(true, hit_test_cursor({event.x, event.y}));
    }
    if (event.type == MouseEvent::Type::Press && event.button == 1) {
        const auto position = hit_test_cursor({event.x, event.y});
        clear_preedit();
        impl_->edit.break_undo_group();
        impl_->selecting = true;
        impl_->selection_mode = Impl::MouseSelection::Character;
        if (event.click_count >= 2) {
            impl_->selection_mode =
                event.click_count >= 3 ? Impl::MouseSelection::Line : Impl::MouseSelection::Word;
            const auto line = line_at(impl_->edit.text, position);
            auto start = line.start;
            auto end = line.start + line.text.size();
            if (impl_->selection_mode == Impl::MouseSelection::Word) {
                const auto range = detail::word_selection_range(line.text, position - line.start);
                start += range.first;
                end = line.start + range.second;
            } else if (end < impl_->edit.text.size()) {
                ++end;
            }
            impl_->mouse_base_start = impl_->edit.selection_anchor = start;
            impl_->mouse_base_end = impl_->edit.cursor = end;
        } else {
            impl_->edit.move_cursor(position,
                                    (event.modifiers & Modifiers::Shift) != Modifiers::None);
        }
        impl_->preferred_x.reset();
        grab_focus();
        did_select();
        return true;
    }
    return false;
}

bool TextArea::handle_key_event(const KeyEvent& event) {
    if (event.type != KeyEvent::Type::Press) {
        return false;
    }
    if (event.key == KeyCode::Escape) {
        return clear_preedit();
    }
    if (event.key == KeyCode::Return && impl_->edit.has_preedit()) {
        // The input context must commit or cancel composition before a newline.
        return true;
    }
    const bool document = ((event.modifiers & Modifiers::Ctrl) != Modifiers::None) ||
                          ((event.modifiers & Modifiers::Super) != Modifiers::None);
    const bool extend = (event.modifiers & Modifiers::Shift) != Modifiers::None;
    const bool word = (event.modifiers & (Modifiers::Alt | Modifiers::Ctrl)) != Modifiers::None;
    const bool shortcut =
        document && (event.modifiers & Modifiers::Alt) == Modifiers::None &&
        (event.key == KeyCode::A || event.key == KeyCode::C || event.key == KeyCode::X ||
         event.key == KeyCode::V || event.key == KeyCode::Z || event.key == KeyCode::Y);
    const bool navigation = event.key == KeyCode::Left || event.key == KeyCode::Right ||
                            event.key == KeyCode::Up || event.key == KeyCode::Down ||
                            event.key == KeyCode::Home || event.key == KeyCode::End ||
                            event.key == KeyCode::PageUp || event.key == KeyCode::PageDown ||
                            event.key == KeyCode::Backspace || event.key == KeyCode::Delete;
    const bool canceled_composition = (shortcut || navigation) && clear_preedit();
    impl_->selecting = false;
    if (document && (event.modifiers & Modifiers::Alt) == Modifiers::None) {
        switch (event.key) {
        case KeyCode::A:
            select_all();
            return true;
        case KeyCode::C:
        case KeyCode::X:
            impl_->edit.break_undo_group();
            if (!has_selection() || (event.key == KeyCode::X && !impl_->editable)) {
                return false;
            }
            detail::write_text_clipboard(
                impl_->edit.text.substr(selection_start(), selection_end() - selection_start()));
            return event.key == KeyCode::C || replace_selection({});
        case KeyCode::V:
            if (!impl_->editable) {
                return false;
            }
            return request_paste(false);
        case KeyCode::Z:
        case KeyCode::Y:
            if (!impl_->editable) {
                return false;
            }
            if ((event.key == KeyCode::Y || extend) ? impl_->edit.redo() : impl_->edit.undo()) {
                did_edit();
                return true;
            }
            return canceled_composition;
        default:
            break;
        }
    }
    const auto current_line = line_at(impl_->edit.text, impl_->edit.cursor);
    const auto previous = [&] {
        if (word && impl_->edit.cursor > current_line.start) {
            return current_line.start +
                   detail::previous_word_boundary(current_line.text,
                                                  impl_->edit.cursor - current_line.start);
        }
        return previous_text_boundary(impl_->edit.text, impl_->edit.cursor);
    };
    const auto next = [&] {
        if (word && impl_->edit.cursor < current_line.start + current_line.text.size()) {
            return current_line.start +
                   detail::next_word_boundary(current_line.text,
                                              impl_->edit.cursor - current_line.start);
        }
        return next_text_boundary(impl_->edit.text, impl_->edit.cursor);
    };
    switch (event.key) {
    case KeyCode::Return:
        return impl_->editable && replace_selection("\n");
    case KeyCode::Backspace:
    case KeyCode::Delete: {
        if (!impl_->editable) {
            return false;
        }
        if (has_selection()) {
            return replace_selection({});
        }
        const bool backward = event.key == KeyCode::Backspace;
        const auto group = word       ? detail::EditGroup::None
                           : backward ? detail::EditGroup::DeleteBackward
                                      : detail::EditGroup::DeleteForward;
        if (impl_->edit.replace(backward ? previous() : impl_->edit.cursor,
                                backward ? impl_->edit.cursor : next(),
                                {},
                                group)) {
            did_edit();
        }
        return true;
    }
    case KeyCode::Left:
        impl_->edit.cursor = !extend && has_selection() ? selection_start() : previous();
        break;
    case KeyCode::Right:
        impl_->edit.cursor = !extend && has_selection() ? selection_end() : next();
        break;
    case KeyCode::Up:
    case KeyCode::Down:
    case KeyCode::PageUp:
    case KeyCode::PageDown: {
        const auto current = line_at(impl_->edit.text, impl_->edit.cursor);
        if (!impl_->preferred_x) {
            impl_->preferred_x = layout_line(
                current.text.substr(0, impl_->edit.cursor - current.start), current.start);
        }
        const bool up = event.key == KeyCode::Up || event.key == KeyCode::PageUp;
        const bool page = event.key == KeyCode::PageUp || event.key == KeyCode::PageDown;
        const auto count = page ? static_cast<std::size_t>(
                                      std::clamp(std::floor(text_rect().height / line_height()),
                                                 1.0F,
                                                 static_cast<float>(impl_->line_starts.size())))
                                : 1;
        const auto row = cursor_line();
        const auto target_row = up ? row - std::min(count, row)
                                   : row + std::min(count, impl_->line_starts.size() - 1 - row);
        const auto target = line_at(impl_->edit.text, impl_->line_starts[target_row]);
        impl_->edit.move_cursor(
            target.start + position_at_x(target.text, target.start, *impl_->preferred_x), extend);
        did_select();
        return true;
    }
    case KeyCode::Home:
        impl_->edit.cursor = document ? 0 : line_at(impl_->edit.text, impl_->edit.cursor).start;
        break;
    case KeyCode::End: {
        const auto line = line_at(impl_->edit.text, impl_->edit.cursor);
        impl_->edit.cursor = document ? impl_->edit.text.size() : line.start + line.text.size();
        break;
    }
    default:
        return false;
    }
    impl_->edit.move_cursor(impl_->edit.cursor, extend);
    impl_->preferred_x.reset();
    did_select();
    return true;
}

bool TextArea::handle_text_input_event(const TextInputEvent& event) {
    if (event.type == TextInputEvent::Type::ClearPreedit) {
        clear_preedit();
        return true;
    }
    if (!impl_->editable) {
        return false;
    }
    switch (event.type) {
    case TextInputEvent::Type::Preedit:
        impl_->folds.clear();
        impl_->selecting = false;
        if (event.replacement_range.has_value()) {
            impl_->edit.set_preedit_target(*event.replacement_range);
            impl_->preferred_x.reset();
        }
        impl_->edit.set_preedit(event.text, event.selection_start, event.selection_end);
        impl_->metrics_dirty = true;
        refresh_content_metrics();
        ensure_caret_visible();
        queue_redraw();
        return true;
    case TextInputEvent::Type::Commit:
        if (event.replacement_range.has_value()) {
            const auto range = impl_->edit.code_point_range(*event.replacement_range);
            if (range.start != range.end || !event.text.empty()) {
                if (impl_->edit.replace(range.start, range.end, event.text)) {
                    did_edit();
                }
                return true;
            }
        }
        if (event.text.empty()) {
            return clear_preedit();
        }
        return replace_selection(
            event.text, !impl_->edit.has_preedit() && event.text.find('\n') == std::string::npos);
    case TextInputEvent::Type::DeleteSurrounding:
        if (impl_->edit.delete_surrounding(event.delete_before_length, event.delete_after_length)) {
            did_edit();
            return true;
        }
        return false;
    case TextInputEvent::Type::ClearPreedit:
        return true;
    }
    return false;
}

bool TextArea::request_paste(bool primary, std::optional<std::size_t> cursor_position) {
    const auto expected_text = impl_->edit.text;
    const auto expected_cursor = impl_->edit.cursor;
    const auto expected_anchor = impl_->edit.selection_anchor;
    auto* window = host_window();
    auto result = std::make_shared<std::optional<bool>>();
    detail::read_text_clipboard_async(
        [weak = weak_from_this(),
         expected_text,
         expected_cursor,
         expected_anchor,
         window,
         cursor_position,
         result](std::string text) {
            *result = false;
            auto widget = weak.lock();
            if (!widget || text.empty()) {
                return;
            }
            auto& area = static_cast<TextArea&>(*widget);
            if (!area.impl_->editable || !area.is_sensitive() || area.host_window() != window ||
                area.impl_->edit.text != expected_text ||
                area.impl_->edit.cursor != expected_cursor ||
                area.impl_->edit.selection_anchor != expected_anchor) {
                return;
            }
            area.clear_preedit();
            if (cursor_position) {
                area.impl_->edit.move_cursor(*cursor_position, false);
            }
            *result = area.replace_selection(text);
        },
        primary);
    return result->value_or(true);
}

CursorShape TextArea::cursor_shape() const {
    return impl_->editable ? CursorShape::IBeam : CursorShape::Default;
}

void TextArea::on_focus_changed(bool focused) {
    impl_->focused_state = focused;
    // Window sets Pressed before assigning pointer focus. Keep that viewport
    // intact until the ensuing press places the caret in the clicked line.
    if (focused && !has_flag(state_flags(), StateFlags::Pressed)) {
        ensure_caret_visible();
    } else if (!focused) {
        clear_preedit();
        impl_->selecting = false;
        impl_->edit.break_undo_group();
        impl_->preferred_x.reset();
    }
    queue_redraw();
}

// Use the same shaped runs for rendering, caret movement, selection and hit testing.
float TextArea::layout_line(std::string_view line,
                            std::size_t start,
                            SnapshotContext* ctx,
                            Point origin) const {
    const auto& edit = impl_->edit;
    float width = 0;
    const auto base = ctx ? theme_color("text-color") : Color{};
    if (ctx && !impl_->code && edit.formats.empty()) {
        ctx->add_text(origin, std::string(line), base, text_area_font());
        return 0;
    }
    while (!line.empty()) {
        auto font = text_area_font();
        auto color = base;
        std::size_t count = line.size();
        bool underline = false;
        if (impl_->code) {
            font.family = "monospace";
            const auto token = detail::next_code_token(line);
            count = token.text.size();
            if (ctx) {
                switch (token.kind) {
                case detail::TokenKind::Keyword:
                    color = theme_color("accent-color");
                    break;
                case detail::TokenKind::Literal:
                    color =
                        base.r > .6F ? Color::from_rgb(116, 214, 177) : Color::from_rgb(4, 113, 77);
                    break;
                case detail::TokenKind::Number:
                    color =
                        base.r > .6F ? Color::from_rgb(250, 177, 106) : Color::from_rgb(156, 66, 8);
                    break;
                case detail::TokenKind::Comment:
                    color = theme_color("muted-text-color");
                    break;
                default:
                    break;
                }
            }
        } else if (!edit.has_preedit() && start < edit.formats.size()) {
            const auto flags = edit.formats[start];
            count = 1;
            while (count < line.size() && start + count < edit.formats.size() &&
                   edit.formats[start + count] == flags) {
                ++count;
            }
            if (flags & 1) {
                font.weight = FontWeight::Bold;
            }
            if (flags & 2) {
                font.style = FontStyle::Italic;
            }
            underline = (flags & 4) != 0;
        }
        const auto run = line.substr(0, count);
        const auto advance = measure_text(run, font).width;
        if (ctx) {
            ctx->add_text({origin.x + width, origin.y}, std::string(run), color, font);
            if (underline) {
                ctx->add_color_rect({origin.x + width, origin.y + line_height() - 2, advance, 1},
                                    color);
            }
        }
        width += advance;
        start += count;
        line.remove_prefix(count);
    }
    return width;
}

std::shared_ptr<RichTextEditor> RichTextEditor::create() {
    return std::shared_ptr<RichTextEditor>(new RichTextEditor);
}

RichTextEditor::RichTextEditor() {
    add_style_class("rich-text-editor");
    ensure_accessible().set_name("Rich text editor");
}

bool RichTextEditor::has_format(std::size_t offset, TextEmphasis style) const {
    const auto& formats = impl_->edit.formats;
    return offset < formats.size() && (formats[offset] & static_cast<unsigned char>(style)) != 0;
}

bool RichTextEditor::toggle_format(std::size_t start, std::size_t end, TextEmphasis style) {
    if (start >= end || end > text().size() || !is_editable() || impl_->edit.has_preedit()) {
        return false;
    }
    auto boundary = [&](std::size_t pos) {
        if (pos == 0 || pos == text().size() || text()[pos] == '\n') {
            return true;
        }
        const auto line = line_at(text(), pos);
        auto points = detail::grapheme_boundaries(line.text);
        return pos == line.start || std::ranges::binary_search(points, pos - line.start);
    };
    if (!boundary(start) || !boundary(end)) {
        return false;
    }
    impl_->edit.toggle_format(start, end, static_cast<unsigned char>(style));
    did_edit();
    return true;
}

bool RichTextEditor::toggle_selection(TextEmphasis style) {
    return toggle_format(selection_start(), selection_end(), style);
}

bool RichTextEditor::handle_key_event(const KeyEvent& e) {
    if (e.type == KeyEvent::Type::Press &&
        (e.modifiers == Modifiers::Ctrl || e.modifiers == Modifiers::Super) && has_selection()) {
        if (e.key == KeyCode::B) {
            return toggle_selection(TextEmphasis::Bold);
        }
        if (e.key == KeyCode::I) {
            return toggle_selection(TextEmphasis::Italic);
        }
        if (e.key == KeyCode::U) {
            return toggle_selection(TextEmphasis::Underline);
        }
    }
    return TextArea::handle_key_event(e);
}

std::shared_ptr<CodeEditor> CodeEditor::create() {
    return std::shared_ptr<CodeEditor>(new CodeEditor);
}

CodeEditor::CodeEditor() {
    impl_->code = true;
    add_style_class("code-editor");
    ensure_accessible().set_name("Code editor");
    ensure_accessible().set_description("F9 toggles a brace block on the current line.");
}

std::size_t CodeEditor::visible_line_count() const {
    return impl_->display_line_starts.size();
}

bool CodeEditor::folded(std::size_t line) const {
    return impl_->folds.contains(line);
}

void CodeEditor::unfold_all() {
    impl_->folds.clear();
    impl_->metrics_dirty = true;
    refresh_content_metrics();
    clamp_scroll();
    queue_redraw();
}

bool CodeEditor::toggle_fold(std::size_t line) {
    if (impl_->edit.has_preedit()) {
        return false;
    }
    auto lines = split_lines(text());
    if (line >= lines.size()) {
        return false;
    }
    if (!impl_->folds.erase(line)) {
        std::size_t depth = 0, last = line;
        for (std::size_t i = line; i < lines.size(); ++i) {
            auto tail = lines[i];
            while (!tail.empty()) {
                const auto token = detail::next_code_token(tail);
                tail.remove_prefix(token.text.size());
                if (token.text == "{") {
                    ++depth;
                }
                if (token.text == "}" && depth && --depth == 0) {
                    last = i;
                    break;
                }
            }
            if (!depth) {
                break;
            }
        }
        if (last == line) {
            return false;
        }
        impl_->folds[line] = last;
        const auto begin =
            static_cast<std::size_t>(lines[line].data() - text().data()) + lines[line].size();
        const auto end =
            static_cast<std::size_t>(lines[last].data() - text().data()) + lines[last].size();
        if (cursor_position() > begin && cursor_position() <= end) {
            impl_->edit.move_cursor(begin, false);
        }
    }
    impl_->metrics_dirty = true;
    refresh_content_metrics();
    clamp_scroll();
    queue_redraw();
    return true;
}

bool CodeEditor::handle_key_event(const KeyEvent& e) {
    if (e.type == KeyEvent::Type::Press && e.key == KeyCode::F9 && !impl_->source_lines.empty()) {
        return toggle_fold(impl_->source_lines[cursor_line()]);
    }
    return TextArea::handle_key_event(e);
}

bool CodeEditor::handle_mouse_event(const MouseEvent& e) {
    auto r = text_rect();
    if (e.type == MouseEvent::Type::Press && e.button == 1 && allocation().contains({e.x, e.y}) &&
        e.x < r.x && e.y >= r.y) {
        auto row = static_cast<std::size_t>((e.y - r.y + impl_->scroll_y) / line_height());
        if (row < impl_->source_lines.size()) {
            return toggle_fold(impl_->source_lines[row]);
        }
    }
    return TextArea::handle_mouse_event(e);
}

void TextArea::snapshot(SnapshotContext& ctx) const {
    impl_->refresh_content_metrics(*this);
    const auto a = allocation();
    const float corner_radius = theme_number("corner-radius", 8.0F);
    const auto font = text_area_font();
    auto body = a;
    if (has_flag(state_flags(), StateFlags::Focused)) {
        ctx.add_rounded_rect(a, theme_color("focus-ring-color"), corner_radius + 2.0F);
        body = {a.x + 2.0F,
                a.y + 2.0F,
                std::max(0.0F, a.width - 4.0F),
                std::max(0.0F, a.height - 4.0F)};
    }
    ctx.add_rounded_rect(
        body, theme_color("background", Color{1.0F, 1.0F, 1.0F, 1.0F}), corner_radius);
    ctx.add_border(
        body, theme_color("border-color", Color{0.8F, 0.82F, 0.86F, 1.0F}), 1.0F, corner_radius);

    const auto viewport = text_rect();
    if (viewport.width <= 0.0F || viewport.height <= 0.0F) {
        return;
    }
    if (impl_->code) {
        const Rect gutter{
            a.x + 4, viewport.y, std::max(0.F, viewport.x - a.x - 9), viewport.height};
        ctx.push_rounded_clip(gutter, 0);
        const auto h = line_height();
        for (auto row = static_cast<std::size_t>(impl_->scroll_y / h);
             row < impl_->source_lines.size();
             ++row) {
            auto y = viewport.y + row * h - impl_->scroll_y;
            if (y >= viewport.bottom()) {
                break;
            }
            auto logical = impl_->source_lines[row];
            auto label = std::to_string(logical + 1);
            if (impl_->folds.contains(logical)) {
                label += " +";
            }
            ctx.add_text({gutter.right() - measure_text(label, font).width - 5, y},
                         label,
                         theme_color("muted-text-color"),
                         font);
        }
        ctx.pop_container();
    }
    ctx.push_rounded_clip(viewport, 0.0F);
    if (impl_->display_text.empty() && !impl_->placeholder.empty()) {
        ctx.add_text(
            {viewport.x, viewport.y}, impl_->placeholder, theme_color("placeholder-color"), font);
    } else {
        const float height = line_height();
        const auto first =
            static_cast<std::size_t>(std::max(0.0F, std::floor(impl_->scroll_y / height)));
        const auto selection_base = impl_->edit.has_preedit() ? selection_start() : 0;
        const auto selected_start =
            impl_->edit.has_preedit()
                ? selection_base + std::min(impl_->edit.preedit_selection_start,
                                            impl_->edit.preedit_selection_end)
                : selection_start();
        const auto selected_end =
            impl_->edit.has_preedit()
                ? selection_base + std::max(impl_->edit.preedit_selection_start,
                                            impl_->edit.preedit_selection_end)
                : selection_end();
        for (std::size_t row = first; row < impl_->display_line_starts.size(); ++row) {
            const float y = viewport.y + static_cast<float>(row) * height - impl_->scroll_y;
            if (y >= viewport.bottom()) {
                break;
            }
            const auto line = line_at(impl_->display_text, impl_->display_line_starts[row]);
            const auto line_end = line.start + line.text.size();
            if (selected_start != selected_end && selected_start <= line_end &&
                selected_end > line.start) {
                const auto start = std::clamp(selected_start, line.start, line_end) - line.start;
                const auto end = std::clamp(selected_end, line.start, line_end) - line.start;
                const float left = layout_line(line.text.substr(0, start), line.start);
                float right = layout_line(line.text.substr(0, end), line.start);
                if (selected_end > line_end && line_end < impl_->display_text.size()) {
                    right += measure_text(" ", font).width;
                }
                ctx.add_color_rect(
                    {viewport.x + left - impl_->scroll_x, y, std::max(0.0F, right - left), height},
                    theme_color("selection-background-color", Color{0.3F, 0.56F, 0.9F, 0.24F}));
            }
            if (impl_->edit.has_preedit()) {
                const auto preedit_start = selection_start();
                const auto preedit_end = preedit_start + impl_->edit.preedit_text.size();
                const auto start = std::clamp(preedit_start, line.start, line_end) - line.start;
                const auto end = std::clamp(preedit_end, line.start, line_end) - line.start;
                const auto left = layout_line(line.text.substr(0, start), line.start);
                const auto right = layout_line(line.text.substr(0, end), line.start);
                if (end > start) {
                    ctx.add_color_rect({viewport.x + left - impl_->scroll_x,
                                        y + height - 2.0F,
                                        std::max(0.0F, right - left),
                                        1.5F},
                                       theme_color("caret-color"));
                }
            }
            layout_line(line.text, line.start, &ctx, {viewport.x - impl_->scroll_x, y});
        }
    }
    // Empty editors, including those with placeholders, still show the caret.
    if (impl_->focused_state) {
        auto caret = text_input_caret_rect();
        caret.y += std::min(2.0F, caret.height * 0.25F);
        caret.height = std::max(1.0F, caret.height - 4.0F);
        ctx.add_color_rect(caret, theme_color("caret-color"));
    }
    ctx.pop_container();
}

} // namespace nk
