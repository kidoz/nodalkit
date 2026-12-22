#pragma once
/// @file file_browser.h
/// @brief Embedded, read-only filesystem navigation.
#include <filesystem>
#include <nk/widgets/box.h>
#include <span>

namespace nk {
class FileBrowser final : public Box {
public:
    struct Entry {
        std::filesystem::path path;
        bool directory;
    };

    [[nodiscard]] static std::shared_ptr<FileBrowser> create();
    ~FileBrowser() override;
    /// Read synchronously. An error preserves the previous listing.
    bool open_directory(const std::filesystem::path& path);
    bool refresh();
    bool go_up();
    [[nodiscard]] const std::filesystem::path& directory() const;
    [[nodiscard]] std::span<const Entry> entries() const;
    [[nodiscard]] std::error_code error() const;
    /// Enter a directory or emit on_file_activated for a file.
    bool activate(std::size_t index);
    Signal<std::filesystem::path>& on_file_activated();
    Signal<std::filesystem::path>& on_directory_changed();

private:
    FileBrowser();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace nk
