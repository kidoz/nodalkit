#include <nk/layout/box_layout.h>
#include <nk/widgets/form_field.h>
#include <nk/widgets/label.h>
#include <stdexcept>

namespace nk {
std::shared_ptr<FormField>
FormField::create(std::string name, std::shared_ptr<TextField> editor, Validator validator) {
    if (!editor || !validator || name.empty()) {
        throw std::invalid_argument("FormField needs a name, editor and validator");
    }
    return std::shared_ptr<FormField>(
        new FormField(std::move(name), std::move(editor), std::move(validator)));
}

FormField::FormField(std::string name, std::shared_ptr<TextField> editor, Validator validator)
    : editor_(std::move(editor)), message_(Label::create()), validator_(std::move(validator)) {
    auto layout = std::make_unique<BoxLayout>(Orientation::Vertical);
    layout->set_spacing(4);
    set_layout_manager(std::move(layout));
    message_->set_debug_name(name + "-error");
    message_->set_wrapping(true);
    message_->add_style_class("error");
    message_->ensure_accessible().set_role(AccessibleRole::Status);
    message_->set_visible(false);
    append_child(editor_);
    append_child(message_);
    changed_ = ScopedConnection(editor_->on_text_changed().connect([this](std::string_view) {
        if (validated_) {
            validate();
        }
    }));
    activated_ = ScopedConnection(editor_->on_activate().connect([this] { validate(); }));
}

TextField& FormField::editor() const {
    return *editor_;
}

std::string_view FormField::error() const {
    return message_->text();
}

bool FormField::validate() {
    const auto alive = weak_from_this().lock();
    validated_ = true;
    const auto result = validator_(editor_->text());
    if (result != error()) {
        message_->set_text(result);
        message_->set_visible(!result.empty());
        auto& info = editor_->ensure_accessible();
        if (result.empty()) {
            editor_->remove_style_class("invalid");
            info.remove_relation(AccessibleRelationKind::DescribedBy);
        } else {
            editor_->add_style_class("invalid");
            info.set_relation(AccessibleRelationKind::DescribedBy,
                              std::string(message_->debug_name()));
        }
        queue_layout();
        queue_redraw();
    }
    return result.empty();
}

bool FormField::validate_all(std::span<const std::shared_ptr<FormField>> fields) {
    std::shared_ptr<FormField> first;
    for (const auto& field : fields) {
        if (!field) {
            continue;
        }
        bool active = true;
        for (Widget* w = field->editor_.get(); w; w = w->parent()) {
            if (!w->is_visible() || !w->is_sensitive()) {
                active = false;
                break;
            }
        }
        if (active && !field->validate() && !first) {
            first = field;
        }
    }
    if (first) {
        first->editor().grab_focus();
    }
    return !first;
}
} // namespace nk
