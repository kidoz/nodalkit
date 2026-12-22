#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <nk/layout/wrap_layout.h>
#include <nk/widgets/box.h>
#include <nk/widgets/color_picker.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/label.h>
#include <nk/widgets/slider.h>
#include <nk/widgets/text_field.h>
#include <vector>

namespace nk {
std::optional<Color> ColorPicker::parse_hex(std::string_view text) {
    if (text.starts_with('#')) {
        text.remove_prefix(1);
    }
    if (text.size() != 6 && text.size() != 8) {
        return std::nullopt;
    }
    std::array<float, 4> values{0, 0, 0, 1};
    for (std::size_t i = 0; i < text.size() / 2; ++i) {
        unsigned number = 0;
        const auto* p = text.data() + 2 * i;
        const auto result = std::from_chars(p, p + 2, number, 16);
        if (result.ec != std::errc{} || result.ptr != p + 2) {
            return std::nullopt;
        }
        values[i] = static_cast<float>(number) / 255;
    }
    return Color{values[0], values[1], values[2], values[3]};
}

std::string ColorPicker::hex(Color c) {
    auto byte = [](float v) {
        return std::isfinite(v) ? static_cast<int>(std::round(std::clamp(v, 0.0F, 1.0F) * 255)) : 0;
    };
    return std::format("#{:02X}{:02X}{:02X}{:02X}", byte(c.r), byte(c.g), byte(c.b), byte(c.a));
}

namespace {
class ColorEditor final : public Box {
public:
    explicit ColorEditor(Color color)
        : Box(Orientation::Vertical, 6)
        , preview_(ColorWell::create(color))
        , entry_(TextField::create())
        , error_(Label::create()) {
        auto swatches = WrapBox::create();
        for (auto sample :
             {"#000000", "#FFFFFF", "#DE3636", "#F5A524", "#20A060", "#3574ED", "#8651C5"}) {
            auto well = ColorWell::create(*ColorPicker::parse_hex(sample));
            well->ensure_accessible().set_name(sample);
            swatches->append(well);
            connections_.emplace_back(
                well->on_activated().connect([this, sample] { entry_->set_text(sample); }));
        }
        append(swatches);
        constexpr std::array names{"Red", "Green", "Blue", "Alpha"};
        for (std::size_t i = 0; i < channels_.size(); ++i) {
            auto& channel = channels_[i];
            channel = Slider::create();
            channel->set_range(0, 255);
            channel->set_step(1);
            channel->ensure_accessible().set_name(names[i]);
            channel->set_horizontal_stretch(1);
            auto row = Box::create(Orientation::Horizontal, 6);
            row->append(Label::create(names[i]));
            row->append(channel);
            append(row);
            connections_.emplace_back(channel->on_value_changed().connect([this](double) {
                if (updating_) {
                    return;
                }
                auto part = [this](std::size_t n) {
                    return static_cast<float>(channels_[n]->value() / 255);
                };
                entry_->set_text(ColorPicker::hex({part(0), part(1), part(2), part(3)}));
            }));
        }
        auto row = Box::create(Orientation::Horizontal, 6);
        preview_->set_sensitive(false);
        preview_->ensure_accessible().set_name("Preview");
        entry_->set_placeholder("#RRGGBBAA");
        entry_->set_horizontal_stretch(1);
        row->append(preview_);
        row->append(entry_);
        append(row);
        error_->ensure_accessible().set_role(AccessibleRole::Status);
        append(error_);
        connections_.emplace_back(entry_->on_text_changed().connect([this](std::string_view text) {
            auto parsed = ColorPicker::parse_hex(text);
            error_->set_text(parsed ? "" : "Use #RRGGBB or #RRGGBBAA");
            if (!parsed) {
                return;
            }
            updating_ = true;
            preview_->set_color(*parsed);
            const std::array values{parsed->r, parsed->g, parsed->b, parsed->a};
            for (std::size_t i = 0; i < values.size(); ++i) {
                channels_[i]->set_value(values[i] * 255);
            }
            updating_ = false;
        }));
        entry_->set_text(ColorPicker::hex(color));
    }

    void bind_validation(const std::shared_ptr<Dialog>& dialog) {
        connections_.emplace_back(entry_->on_text_changed().connect(
            [weak = std::weak_ptr{dialog}](std::string_view text) {
                if (auto panel = weak.lock()) {
                    panel->set_response_enabled(DialogResponse::Accept,
                                                ColorPicker::parse_hex(text).has_value());
                }
            }));
    }

    std::optional<Color> value() const { return ColorPicker::parse_hex(entry_->text()); }

private:
    std::shared_ptr<ColorWell> preview_;
    std::shared_ptr<TextField> entry_;
    std::shared_ptr<Label> error_;
    std::array<std::shared_ptr<Slider>, 4> channels_;
    bool updating_ = false;
    std::vector<ScopedConnection> connections_;
};
} // namespace

std::shared_ptr<ColorPicker> ColorPicker::create(Color initial) {
    return std::shared_ptr<ColorPicker>(new ColorPicker(initial));
}

ColorPicker::ColorPicker(Color initial) : ColorWell(initial) {
    click_ = ScopedConnection(on_activated().connect([this] { open(); }));
}

Signal<Color>& ColorPicker::on_color_changed() {
    return changed_;
}

void ColorPicker::open() {
    if (!host_window()) {
        return;
    }
    auto dialog = Dialog::create("Choose color");
    auto editor = std::make_shared<ColorEditor>(color());
    dialog->set_content(editor);
    dialog->add_button("Cancel", DialogResponse::Cancel);
    dialog->add_button("Apply", DialogResponse::Accept);
    dialog->set_default_response(DialogResponse::Accept);
    editor->bind_validation(dialog);
    (void)dialog->on_response().connect([weak = weak_from_this(), editor](DialogResponse r) {
        auto self = std::static_pointer_cast<ColorPicker>(weak.lock());
        auto chosen = editor->value();
        if (self && r == DialogResponse::Accept && chosen && *chosen != self->color()) {
            self->set_color(*chosen);
            self->changed_.emit(*chosen);
        }
    });
    dialog->present(*host_window());
}
} // namespace nk
