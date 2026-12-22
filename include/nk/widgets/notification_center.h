#pragma once
/// @file notification_center.h
/// @brief Bounded notification history, newest first.
#include <nk/widgets/box.h>
#include <span>

namespace nk {
class Settings;

struct Notification {
    std::string title;
    std::string message;
    bool read = false;
};

class NotificationCenter final : public Box {
public:
    static std::shared_ptr<NotificationCenter> create(std::size_t limit = 100);
    ~NotificationCenter() override;
    void post(std::string title, std::string message);
    [[nodiscard]] std::span<const Notification> history() const;
    [[nodiscard]] std::size_t unread_count() const;
    bool mark_read(std::size_t index);
    bool dismiss(std::size_t index);
    void mark_all_read();
    void clear();
    /// Copy history to the application's settings. The caller controls disk writes.
    void save_history(Settings& settings, std::string_view key) const;
    bool restore_history(const Settings& settings, std::string_view key);
    Signal<>& on_changed();

private:
    explicit NotificationCenter(std::size_t limit);
    void rebuild();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace nk
