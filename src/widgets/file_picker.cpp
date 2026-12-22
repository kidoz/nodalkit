#include <nk/platform/application.h>
#include <nk/widgets/button.h>
#include <nk/widgets/file_picker.h>
#include <nk/widgets/text_field.h>

namespace nk {
std::shared_ptr<FilePicker> FilePicker::create(Chooser chooser) {
    return std::shared_ptr<FilePicker>(new FilePicker(std::move(chooser)));
}

FilePicker::FilePicker(Chooser chooser)
    : Box(Orientation::Horizontal, 6)
    , path_(TextField::create())
    , browse_(Button::create("Browse"))
    , chooser_(std::move(chooser)) {
    path_->set_placeholder("File path");
    path_->set_horizontal_size_policy(SizePolicy::Expanding);
    path_->set_horizontal_stretch(1);
    append(path_);
    append(browse_);
    auto* app = Application::instance();
    browse_->set_sensitive(chooser_ || (app && app->supports_open_file_dialog()));
    click_ = ScopedConnection(browse_->on_clicked().connect([this] { browse(); }));
}

std::string_view FilePicker::path() const {
    return path_->text();
}

void FilePicker::set_path(std::string path) {
    path_->set_text(std::move(path));
}

Signal<std::string_view>& FilePicker::on_path_changed() {
    return path_->on_text_changed();
}

Signal<FileDialogError>& FilePicker::on_error() {
    return error_;
}

void FilePicker::browse() {
    if (pending_ || !is_sensitive()) {
        return;
    }
    const auto alive = shared_from_this();
    pending_ = true;
    browse_->set_sensitive(false);
    auto complete = [weak = weak_from_this(),
                     original = std::string(path())](FileDialogResult result) {
        auto self = std::static_pointer_cast<FilePicker>(weak.lock());
        if (!self || !self->pending_) {
            return;
        }
        self->pending_ = false;
        auto* app = Application::instance();
        self->browse_->set_sensitive(self->chooser_ || (app && app->supports_open_file_dialog()));
        if (result) {
            if (self->path() == original) {
                self->set_path(result.value());
            }
        } else if (result.error() != FileDialogError::Cancelled) {
            self->error_.emit(result.error());
        }
    };
    if (chooser_) {
        chooser_(complete);
    } else if (auto* app = Application::instance()) {
        app->open_file_dialog_async("Open file", {}, complete);
    } else {
        complete(Unexpected(FileDialogError::Unavailable));
    }
}
} // namespace nk
