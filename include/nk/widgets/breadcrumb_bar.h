#pragma once
/// @file breadcrumb_bar.h
/// @brief Breadcrumb navigation with filesystem component mapping.
#include <filesystem>
#include <nk/widgets/breadcrumb.h>

namespace nk {
class BreadcrumbBar final : public Breadcrumb {
public:
    [[nodiscard]] static std::shared_ptr<BreadcrumbBar> create();
    /// Display a normalized path, treating drive or UNC roots as one segment.
    void set_location(const std::filesystem::path& path);
    [[nodiscard]] std::filesystem::path location() const;
    Signal<std::filesystem::path>& on_location_requested();

private:
    BreadcrumbBar();
    using Breadcrumb::pop_to;
    using Breadcrumb::push;
    using Breadcrumb::set_path;
    std::vector<std::filesystem::path> paths_;
    Signal<std::filesystem::path> requested_;
    ScopedConnection navigate_;
};
} // namespace nk
