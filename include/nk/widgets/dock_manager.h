#pragma once
/// @file dock_manager.h
/// @brief Nested tool panes with named layout persistence.
#include <map>
#include <nk/widgets/dock_panel.h>

namespace nk {
class Settings;

class DockManager final : public Widget {
public:
    static std::shared_ptr<DockManager> create(std::shared_ptr<Widget> document);
    /// Add from innermost to outermost. Keys must be unique and stable across sessions.
    bool add_panel(std::string key,
                   std::string title,
                   std::shared_ptr<Widget> tool,
                   DockPlacement placement = DockPlacement::Right);
    [[nodiscard]] DockPanel* panel(std::string_view key) const;
    void save_layout(Settings& settings, std::string_view key) const;
    /// Requires the same registered panels. Validate before changing the layout.
    bool restore_layout(const Settings& settings, std::string_view key);
    SizeRequest measure(const Constraints& c) const override;
    void allocate(const Rect& bounds) override;

private:
    DockManager() = default;
    std::shared_ptr<Widget> root_;
    std::map<std::string, std::shared_ptr<DockPanel>, std::less<>> panels_;
};
} // namespace nk
