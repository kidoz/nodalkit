#include <nk/widgets/button.h>
#include <nk/widgets/label.h>
#include <nk/widgets/view_stack.h>
#include <nk/widgets/wizard.h>

namespace nk {
struct Wizard::Impl {
    std::shared_ptr<ViewStack> pages = ViewStack::create();
    std::shared_ptr<Label> title = Label::create(), error = Label::create();
    std::shared_ptr<Button> prev = Button::create("Back"), advance = Button::create("Next");
    std::vector<Validator> validators;
    std::string finish_label = "Finish";
    bool done = false, validating = false;
    Signal<> finish;
    Signal<int> step_changed;
    int reported_step = -1;
    ScopedConnection next, back;
};

std::shared_ptr<Wizard> Wizard::create() {
    return std::shared_ptr<Wizard>(new Wizard);
}

Wizard::Wizard() : Box(Orientation::Vertical, 10), impl_(std::make_unique<Impl>()) {
    auto& d = *impl_;
    d.title->ensure_accessible().set_role(AccessibleRole::Status);
    d.pages->set_horizontal_size_policy(SizePolicy::Expanding);
    d.pages->set_vertical_size_policy(SizePolicy::Expanding);
    d.pages->set_vertical_stretch(1);
    d.error->ensure_accessible().set_role(AccessibleRole::Status);
    d.error->set_wrapping(true);
    d.error->add_style_class("error");
    append(d.title);
    append(d.pages);
    append(d.error);
    auto buttons = Box::create(Orientation::Horizontal, 8);
    buttons->append(d.prev);
    buttons->append(d.advance);
    append(buttons);
    d.advance->add_style_class("suggested");
    d.next = ScopedConnection(d.advance->on_clicked().connect([this] { next(); }));
    d.back = ScopedConnection(d.prev->on_clicked().connect([this] { back(); }));
    update();
}

Wizard::~Wizard() = default;

void Wizard::add_step(std::string title, std::shared_ptr<Widget> page, Validator validate) {
    impl_->pages->append(std::move(page), std::move(title));
    impl_->validators.push_back(std::move(validate));
    update();
}

int Wizard::current_step() const {
    return impl_->pages->selected_index();
}

std::string_view Wizard::error() const {
    return impl_->error->text();
}

void Wizard::clear_error() {
    impl_->error->set_text("");
    impl_->error->set_visible(false);
}

void Wizard::set_finish_label(std::string label) {
    auto& d = *impl_;
    d.finish_label = label.empty() ? "Finish" : std::move(label);
    if (current_step() >= 0 &&
        static_cast<std::size_t>(current_step() + 1) == d.pages->page_count()) {
        d.advance->set_label(d.finish_label);
    }
}

bool Wizard::finished() const {
    return impl_->done;
}

void Wizard::update() {
    auto& d = *impl_;
    const int i = current_step();
    const auto count = d.pages->page_count();
    d.prev->set_sensitive(i > 0 && !d.done);
    d.advance->set_sensitive(i >= 0 && !d.done);
    d.advance->set_label(static_cast<std::size_t>(i + 1) == count ? d.finish_label : "Next");
    d.title->set_text(i < 0 ? ""
                            : std::to_string(i + 1) + " of " + std::to_string(count) + "   " +
                                  std::string(d.pages->title(i)));
    clear_error();
    // Observers may immediately call next(), so publish only after the
    // validator and accessible names for the new step are in place.
    if (i != d.reported_step) {
        d.reported_step = i;
        d.step_changed.emit(i);
    }
}

bool Wizard::next() {
    auto& d = *impl_;
    if (d.done || d.validating || current_step() < 0) {
        return false;
    }
    auto alive = shared_from_this();
    const auto i = static_cast<std::size_t>(current_step());
    if (auto validate = d.validators.at(i)) {
        d.validating = true;
        std::string message;
        try {
            message = validate();
        } catch (...) {
            d.validating = false;
            throw;
        }
        d.validating = false;
        if (!message.empty()) {
            d.error->set_text(std::move(message));
            d.error->set_visible(true);
            return false;
        }
    }
    if (i + 1 == d.pages->page_count()) {
        d.done = true;
        update();
        d.finish.emit();
    } else {
        d.pages->set_selected_index(current_step() + 1);
        update();
    }
    return true;
}

bool Wizard::back() {
    if (current_step() <= 0 || finished() || impl_->validating) {
        return false;
    }
    auto alive = shared_from_this();
    impl_->pages->set_selected_index(current_step() - 1);
    update();
    return true;
}

void Wizard::restart() {
    if (impl_->validating || current_step() < 0) {
        return;
    }
    auto alive = shared_from_this();
    impl_->done = false;
    impl_->pages->set_selected_index(0);
    update();
}

Signal<int>& Wizard::on_step_changed() {
    return impl_->step_changed;
}

Signal<>& Wizard::on_finished() {
    return impl_->finish;
}
} // namespace nk
