#pragma once
#include <nk/widgets/check_box.h>

namespace nk {
/// Independently selectable compact filter, suitable for a WrapBox.
class FilterChip final : public CheckBox {
public:
    static std::shared_ptr<FilterChip> create(std::string label);
    SizeRequest measure(const Constraints& constraints) const override;

protected:
    void snapshot(SnapshotContext& ctx) const override;

private:
    explicit FilterChip(std::string label);
};
} // namespace nk
