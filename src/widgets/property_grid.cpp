#include <algorithm>
#include <cmath>
#include <map>
#include <nk/layout/box_layout.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/property_grid.h>

namespace nk {
namespace {
bool valid(const PropertySpec& spec, const PropertyValue& value) {
    if (spec.value.index() != value.index()) {
        return false;
    }
    if (!spec.choices.empty()) {
        const auto* text = std::get_if<std::string>(&value);
        return text && std::ranges::find(spec.choices, *text) != spec.choices.end();
    }
    if (const auto* number = std::get_if<double>(&value)) {
        return std::isfinite(spec.minimum) && std::isfinite(spec.maximum) &&
               spec.minimum <= *number && *number <= spec.maximum && std::isfinite(spec.step) &&
               spec.step > 0 && spec.precision >= 0 && spec.precision <= 6;
    }
    return true;
}
} // namespace

struct PropertyGrid::Impl {
    struct Field {
        PropertySpec spec;
        std::function<void(const PropertyValue&)> update;
        ScopedConnection changed;
    };

    std::map<std::string, Field, std::less<>> fields;
    std::map<std::string, std::shared_ptr<PreferencesGroup>> groups;
    std::shared_ptr<PreferencesPage> page = PreferencesPage::create();
    Signal<std::string, PropertyValue> changed;
};

std::shared_ptr<PropertyGrid> PropertyGrid::create() {
    return std::shared_ptr<PropertyGrid>(new PropertyGrid);
}

PropertyGrid::PropertyGrid() : impl_(std::make_unique<Impl>()) {
    add_style_class("property-grid");
    ensure_accessible().set_role(AccessibleRole::Group);
    set_layout_manager(std::make_unique<BoxLayout>(Orientation::Vertical));
    impl_->page->set_horizontal_size_policy(SizePolicy::Expanding);
    append_child(impl_->page);
}

PropertyGrid::~PropertyGrid() = default;

bool PropertyGrid::add_property(PropertySpec spec) {
    if (spec.key.empty() || spec.title.empty() || impl_->fields.contains(spec.key) ||
        !valid(spec, spec.value)) {
        return false;
    }
    const auto key = spec.key;
    auto& group = impl_->groups[spec.group];
    if (!group) {
        group = PreferencesGroup::create(spec.group);
        impl_->page->add(group);
    }
    auto& field = impl_->fields[key];
    auto changed = [weak = weak_from_this(), key](PropertyValue value) {
        if (auto self = std::static_pointer_cast<PropertyGrid>(weak.lock())) {
            auto& current = self->impl_->fields.at(key).spec.value;
            if (current != value) {
                current = value;
                self->impl_->changed.emit(key, std::move(value));
            }
        }
    };
    std::shared_ptr<PreferencesRow> row;
    if (!spec.choices.empty()) {
        auto combo = ComboRow::create(spec.title);
        combo->set_items(spec.choices);
        field.update = [combo, &field](const PropertyValue& value) {
            const auto& choices = field.spec.choices;
            combo->set_selected_index(static_cast<int>(
                std::ranges::find(choices, std::get<std::string>(value)) - choices.begin()));
        };
        field.changed = ScopedConnection(combo->on_selection_changed().connect(
            [changed, weak = std::weak_ptr(combo), choices = spec.choices](int i) {
                // ComboBox uses its selection as its name by default. Keep the
                // property title stable and leave the selection in the value.
                if (auto row = weak.lock()) {
                    row->suffix()->ensure_accessible().set_name(std::string(row->title()));
                }
                if (i >= 0 && static_cast<std::size_t>(i) < choices.size()) {
                    changed(choices[i]);
                }
            }));
        row = combo;
    } else if (std::holds_alternative<bool>(spec.value)) {
        auto toggle = SwitchRow::create(spec.title);
        field.update = [toggle](const PropertyValue& value) {
            toggle->set_active(std::get<bool>(value));
        };
        field.changed = ScopedConnection(toggle->on_toggled().connect(changed));
        row = toggle;
    } else if (std::holds_alternative<double>(spec.value)) {
        auto spin = SpinRow::create(spec.title);
        spin->set_range(spec.minimum, spec.maximum);
        spin->set_step(spec.step);
        spin->set_precision(spec.precision);
        field.update = [spin](const PropertyValue& value) {
            spin->set_value(std::get<double>(value));
        };
        field.changed = ScopedConnection(spin->on_value_changed().connect(changed));
        row = spin;
    } else {
        auto entry = EntryRow::create(spec.title);
        field.update = [entry](const PropertyValue& value) {
            entry->set_text(std::get<std::string>(value));
        };
        field.changed = ScopedConnection(entry->on_text_changed().connect(
            [changed](std::string_view text) { changed(std::string(text)); }));
        row = entry;
    }
    row->suffix()->ensure_accessible().set_name(spec.title);
    field.spec = std::move(spec);
    field.update(field.spec.value);
    group->add(row);
    return true;
}

std::optional<PropertyValue> PropertyGrid::value(std::string_view key) const {
    auto it = impl_->fields.find(key);
    if (it == impl_->fields.end()) {
        return std::nullopt;
    }
    return it->second.spec.value;
}

bool PropertyGrid::set_value(std::string_view key, PropertyValue value) {
    auto it = impl_->fields.find(key);
    if (it == impl_->fields.end() || !valid(it->second.spec, value)) {
        return false;
    }
    if (it->second.spec.value != value) {
        const auto alive = shared_from_this();
        it->second.spec.value = value;
        it->second.update(value);
        impl_->changed.emit(it->first, std::move(value));
    }
    return true;
}

Signal<std::string, PropertyValue>& PropertyGrid::on_changed() {
    return impl_->changed;
}
} // namespace nk
