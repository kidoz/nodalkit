#include <algorithm>
#include <charconv>
#include <cmath>
#include <nk/model/settings.h>
#include <nk/widgets/dock_manager.h>
#include <set>

namespace nk {
std::shared_ptr<DockManager> DockManager::create(std::shared_ptr<Widget> document) {
    auto manager = std::shared_ptr<DockManager>(new DockManager);
    manager->ensure_accessible().set_role(AccessibleRole::Group);
    manager->append_child(document);
    manager->root_ = std::move(document);
    return manager;
}

bool DockManager::add_panel(std::string key,
                            std::string title,
                            std::shared_ptr<Widget> tool,
                            DockPlacement where) {
    if (key.empty() || !tool || tool.get() == this || tool->parent() || panels_.contains(key) ||
        where < DockPlacement::Left || where > DockPlacement::Floating) {
        return false;
    }
    for (auto* p = parent(); p; p = p->parent()) {
        if (p == tool.get()) {
            return false;
        }
    }
    remove_child(*root_);
    std::shared_ptr<DockPanel> pane;
    try {
        pane = DockPanel::create(std::move(title), root_, std::move(tool));
    } catch (...) {
        append_child(root_);
        throw;
    }
    pane->set_placement(where);
    root_ = pane;
    panels_.emplace(std::move(key), pane);
    append_child(root_);
    queue_layout();
    return true;
}

DockPanel* DockManager::panel(std::string_view key) const {
    const auto it = panels_.find(key);
    return it == panels_.end() ? nullptr : it->second.get();
}

SizeRequest DockManager::measure(const Constraints& c) const {
    return root_->measure_for_diagnostics(c);
}

void DockManager::allocate(const Rect& bounds) {
    Widget::allocate(bounds);
    root_->allocate(content_rect());
}

void DockManager::save_layout(Settings& settings, std::string_view key) const {
    std::vector<std::string> data{"1"};
    for (auto& [id, p] : panels_) {
        char buffer[48];
        auto result = std::to_chars(
            buffer, buffer + sizeof(buffer), std::clamp(p->tool_fraction(), .1F, .9F));
        data.insert(data.end(),
                    {id,
                     std::to_string(static_cast<int>(p->docked_edge())),
                     p->placement() == DockPlacement::Floating ? "1" : "0",
                     std::string(buffer, result.ptr)});
    }
    settings.set_string_list(key, data);
}

bool DockManager::restore_layout(const Settings& settings, std::string_view key) {
    auto data = settings.get_string_list(key);
    if (data.size() != 1 + 4 * panels_.size() || data.front() != "1") {
        return false;
    }

    struct State {
        DockPanel* panel;
        DockPlacement edge;
        bool floating;
        float fraction;
    };

    std::vector<State> next;
    std::set<std::string> seen;
    for (std::size_t i = 1; i < data.size(); i += 4) {
        auto* p = panel(data[i]);
        const auto& edge = data[i + 1];
        const auto& floating = data[i + 2];
        const auto& size = data[i + 3];
        float f = 0;
        auto result = std::from_chars(size.data(), size.data() + size.size(), f);
        if (!p || !seen.insert(data[i]).second || edge.size() != 1 || edge[0] < '0' ||
            edge[0] > '3' || (floating != "0" && floating != "1") || result.ec != std::errc{} ||
            result.ptr != size.data() + size.size() || !std::isfinite(f) || f < .1F || f > .9F) {
            return false;
        }
        next.push_back({p, static_cast<DockPlacement>(edge[0] - '0'), floating == "1", f});
    }
    auto alive = shared_from_this();
    for (auto& s : next) {
        s.panel->set_placement(s.edge);
        s.panel->set_tool_fraction(s.fraction);
        if (s.floating) {
            s.panel->set_placement(DockPlacement::Floating);
        }
    }
    return true;
}
} // namespace nk
