#pragma once
#include <functional>
#include <nk/platform/file_dialog.h>
#include <nk/widgets/box.h>

namespace nk {
class TextField;
class Button;

/// Editable path and asynchronous Browse button. Manual entry remains available without a backend.
class FilePicker final : public Box {
public:
    using Completion = std::function<void(FileDialogResult)>;
    /// Optional custom chooser must complete once on the UI thread.
    using Chooser = std::function<void(Completion)>;
    static std::shared_ptr<FilePicker> create(Chooser chooser = {});
    std::string_view path() const;
    void set_path(std::string path);
    void browse();
    Signal<std::string_view>& on_path_changed();
    /// Cancellation leaves the path unchanged and does not report an error.
    Signal<FileDialogError>& on_error();

private:
    explicit FilePicker(Chooser);
    std::shared_ptr<TextField> path_;
    std::shared_ptr<Button> browse_;
    Chooser chooser_;
    Signal<FileDialogError> error_;
    ScopedConnection click_;
    bool pending_ = false;
};
} // namespace nk
