#pragma once
/// @file wizard.h
/// @brief Validated, ordered steps with Back, Next and Finish actions.
#include <functional>
#include <nk/widgets/box.h>

namespace nk {
class Wizard final : public Box {
public:
    using Validator = std::function<std::string()>;
    static std::shared_ptr<Wizard> create();
    ~Wizard() override;
    /// Return an empty message to permit advancing.
    void add_step(std::string title, std::shared_ptr<Widget> page, Validator validate = {});
    [[nodiscard]] int current_step() const;
    [[nodiscard]] std::string_view error() const;
    /// Clear a validation message after a field has been corrected.
    void clear_error();
    /// Customize the last step's action. An empty label restores Finish.
    void set_finish_label(std::string label);
    [[nodiscard]] bool finished() const;
    bool next();
    bool back();
    void restart();
    Signal<int>& on_step_changed();
    Signal<>& on_finished();

private:
    Wizard();
    void update();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace nk
