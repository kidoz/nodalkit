#pragma once
#include <functional>
#include <nk/widgets/text_field.h>
#include <span>

namespace nk {
class Label;

/// An editor with a wrapping error label. A validator returns an empty string on success.
/// Incomplete edits are allowed. Errors appear on validation and then track corrections.
class FormField final : public Widget {
public:
    using Validator = std::function<std::string(std::string_view)>;
    /// The unique field name identifies the error label in accessibility relations.
    static std::shared_ptr<FormField>
    create(std::string name, std::shared_ptr<TextField> editor, Validator validator);
    [[nodiscard]] TextField& editor() const;
    [[nodiscard]] std::string_view error() const;
    /// Validate without moving focus.
    bool validate();
    /// Validate visible, enabled fields and focus the first error.
    static bool validate_all(std::span<const std::shared_ptr<FormField>> fields);

private:
    FormField(std::string name, std::shared_ptr<TextField> editor, Validator validator);
    std::shared_ptr<TextField> editor_;
    std::shared_ptr<Label> message_;
    Validator validator_;
    ScopedConnection changed_;
    ScopedConnection activated_;
    bool validated_ = false;
};
} // namespace nk
