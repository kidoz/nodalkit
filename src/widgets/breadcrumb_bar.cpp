#include <nk/widgets/breadcrumb_bar.h>

namespace nk {
std::shared_ptr<BreadcrumbBar> BreadcrumbBar::create() {
    return std::shared_ptr<BreadcrumbBar>(new BreadcrumbBar);
}

BreadcrumbBar::BreadcrumbBar() {
    navigate_ = ScopedConnection(on_navigate().connect([this](std::size_t i) {
        if (i < paths_.size()) {
            // A navigation handler can synchronously replace the path.
            const auto target = paths_[i];
            requested_.emit(target);
        }
    }));
}

void BreadcrumbBar::set_location(const std::filesystem::path& input) {
    auto path = input.lexically_normal();
    auto current = path.root_path();
    std::vector<std::string> labels;
    paths_.clear();
    auto append = [&](const std::filesystem::path& leaf) {
        const auto text = leaf.u8string();
        labels.emplace_back(text.begin(), text.end());
        paths_.push_back(current);
    };
    if (!current.empty()) {
        append(current);
    }
    for (const auto& part : path.relative_path()) {
        if (part.empty()) {
            continue;
        }
        current /= part;
        append(part);
    }
    set_path(std::move(labels));
}

std::filesystem::path BreadcrumbBar::location() const {
    return paths_.empty() ? std::filesystem::path{} : paths_.back();
}

Signal<std::filesystem::path>& BreadcrumbBar::on_location_requested() {
    return requested_;
}
} // namespace nk
