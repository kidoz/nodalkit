#include <algorithm>
#include <cmath>
#include <nk/style/desktop_palette.h>
#include <nk/style/theme.h>
#include <nk/style/theme_selection.h>

namespace nk {

namespace {

float clamp_unit(float value) {
    return std::clamp(value, 0.0F, 1.0F);
}

Color lighten(Color color, float amount) {
    color.r = clamp_unit(color.r + ((1.0F - color.r) * amount));
    color.g = clamp_unit(color.g + ((1.0F - color.g) * amount));
    color.b = clamp_unit(color.b + ((1.0F - color.b) * amount));
    return color;
}

Color darken(Color color, float amount) {
    color.r = clamp_unit(color.r * (1.0F - amount));
    color.g = clamp_unit(color.g * (1.0F - amount));
    color.b = clamp_unit(color.b * (1.0F - amount));
    return color;
}

void apply_density(Theme& theme, ThemeDensity density) {
    switch (density) {
    case ThemeDensity::Compact:
        theme.set_token("spacing-sm", StyleValue{6.0F});
        theme.set_token("spacing-md", StyleValue{10.0F});
        theme.set_token("spacing-lg", StyleValue{14.0F});
        theme.set_token("spacing-xl", StyleValue{20.0F});
        theme.set_token("control-height", StyleValue{30.0F});
        theme.set_token("menu-height", StyleValue{30.0F});
        theme.set_token("status-height", StyleValue{26.0F});
        theme.set_token("density", StyleValue{std::string("compact")});
        break;
    case ThemeDensity::Comfortable:
        theme.set_token("spacing-sm", StyleValue{10.0F});
        theme.set_token("spacing-md", StyleValue{14.0F});
        theme.set_token("spacing-lg", StyleValue{18.0F});
        theme.set_token("spacing-xl", StyleValue{28.0F});
        theme.set_token("control-height", StyleValue{38.0F});
        theme.set_token("menu-height", StyleValue{34.0F});
        theme.set_token("status-height", StyleValue{30.0F});
        theme.set_token("density", StyleValue{std::string("comfortable")});
        break;
    case ThemeDensity::Standard:
    case ThemeDensity::SystemDefault:
    default:
        theme.set_token("density", StyleValue{std::string("standard")});
        break;
    }
}

void set_hc_color(Theme& theme, std::string name, uint8_t r, uint8_t g, uint8_t b) {
    theme.set_token(std::move(name), StyleValue{Color::from_rgb(r, g, b)});
}

// Swap the palette to a Windows-style high-contrast theme: High Contrast Black
// for dark scheme, High Contrast White for light scheme. Surfaces collapse to a
// single background, every border and the primary text take the opposite
// extreme, and a single bright highlight color drives accent/hover/selection so
// system high-contrast guarantees are met rather than only flagged via a token.
void apply_high_contrast(Theme& theme, ColorScheme color_scheme) {
    theme.set_token("contrast-mode", StyleValue{std::string("high")});

    const bool dark = color_scheme != ColorScheme::Light;
    if (dark) {
        // Background black, foreground white, cyan highlight (#26EBFF).
        for (const auto* surface : {"window-bg",
                                    "surface-panel",
                                    "surface-card",
                                    "surface-raised",
                                    "surface-field",
                                    "surface-osd",
                                    "scrollbar-track",
                                    "layer-titlebar-bg",
                                    "layer-titlebar-inactive-bg",
                                    "layer-command-bg",
                                    "layer-navigation-bg",
                                    "layer-content-bg",
                                    "layer-status-bg"}) {
            set_hc_color(theme, surface, 0, 0, 0);
        }
        for (const auto* ink : {"border-subtle",
                                "border-strong",
                                "border-field",
                                "text-primary",
                                "text-secondary",
                                "text-osd",
                                "scrollbar-thumb",
                                "focus-visible",
                                "layer-titlebar-text"}) {
            set_hc_color(theme, ink, 255, 255, 255);
        }
        for (const auto* highlight : {"surface-hover",
                                      "surface-pressed",
                                      "accent",
                                      "accent-bg",
                                      "accent-hover",
                                      "accent-pressed",
                                      "accent-soft",
                                      "focus-ring"}) {
            set_hc_color(theme, highlight, 38, 235, 255);
        }
        set_hc_color(theme, "accent-contrast", 0, 0, 0);
        set_hc_color(theme, "text-disabled", 160, 160, 160);
        set_hc_color(theme, "layer-titlebar-inactive-text", 160, 160, 160);
    } else {
        // Background white, foreground black, dark-blue highlight (#00009F).
        for (const auto* surface : {"window-bg",
                                    "surface-panel",
                                    "surface-card",
                                    "surface-raised",
                                    "surface-field",
                                    "surface-osd",
                                    "scrollbar-track",
                                    "layer-titlebar-bg",
                                    "layer-titlebar-inactive-bg",
                                    "layer-command-bg",
                                    "layer-navigation-bg",
                                    "layer-content-bg",
                                    "layer-status-bg"}) {
            set_hc_color(theme, surface, 255, 255, 255);
        }
        for (const auto* ink : {"border-subtle",
                                "border-strong",
                                "border-field",
                                "text-primary",
                                "text-secondary",
                                "text-osd",
                                "scrollbar-thumb",
                                "focus-visible",
                                "layer-titlebar-text"}) {
            set_hc_color(theme, ink, 0, 0, 0);
        }
        for (const auto* highlight : {"surface-hover",
                                      "surface-pressed",
                                      "accent",
                                      "accent-bg",
                                      "accent-hover",
                                      "accent-pressed",
                                      "accent-soft",
                                      "focus-ring"}) {
            set_hc_color(theme, highlight, 0, 0, 159);
        }
        set_hc_color(theme, "accent-contrast", 255, 255, 255);
        set_hc_color(theme, "text-disabled", 96, 96, 96);
        set_hc_color(theme, "layer-titlebar-inactive-text", 96, 96, 96);
    }
}

BackdropCapability
resolve_backdrop(BackdropCapability capability, bool transparency_allowed, bool high_contrast) {
    if (capability == BackdropCapability::None) {
        return BackdropCapability::None;
    }
    // A material backdrop needs transparency effects; reduced transparency or
    // high contrast collapses it to the opaque fallback.
    if (!transparency_allowed || high_contrast) {
        return BackdropCapability::Opaque;
    }
    return capability;
}

std::string_view backdrop_mode_token(BackdropCapability backdrop) {
    switch (backdrop) {
    case BackdropCapability::None:
        return "none";
    case BackdropCapability::Material:
        return "material";
    case BackdropCapability::Opaque:
    default:
        return "opaque";
    }
}

void scale_metric_token(Theme& theme, std::string name, float scale) {
    if (const auto* value = theme.token(name);
        value != nullptr && std::holds_alternative<float>(*value)) {
        theme.set_token(std::move(name), StyleValue{std::get<float>(*value) * scale});
    }
}

// Propagate the accessibility text scale into the theme: expose it as a token
// for text-rendering paths and grow the control-height metrics so layout keeps
// room for the larger text.
void apply_text_scale(Theme& theme, float text_scale) {
    theme.set_token("text-scale", StyleValue{text_scale});
    if (text_scale == 1.0F) {
        return;
    }
    scale_metric_token(theme, "control-height", text_scale);
    scale_metric_token(theme, "menu-height", text_scale);
    scale_metric_token(theme, "status-height", text_scale);
}

float relative_luminance(Color color) {
    auto linear = [](float channel) {
        return channel <= 0.04045F ? channel / 12.92F : std::pow((channel + 0.055F) / 1.055F, 2.4F);
    };
    return 0.2126F * linear(color.r) + 0.7152F * linear(color.g) + 0.0722F * linear(color.b);
}

void apply_accent_override(Theme& theme,
                           ColorScheme color_scheme,
                           const std::optional<Color>& accent_color) {
    if (!accent_color.has_value()) {
        return;
    }

    auto accent = *accent_color;
    auto hover = color_scheme == ColorScheme::Dark ? lighten(accent, 0.12F) : darken(accent, 0.08F);
    auto pressed =
        color_scheme == ColorScheme::Dark ? darken(accent, 0.10F) : darken(accent, 0.18F);
    // Choose the higher contrast ink, then keep it legible across button states.
    const float luminance = relative_luminance(accent);
    const bool black = (luminance + 0.05F) / 0.05F >= 1.05F / (luminance + 0.05F);
    const auto readable = [black](Color fill) {
        const float y = relative_luminance(fill);
        return (black ? (y + 0.05F) / 0.05F : 1.05F / (y + 0.05F)) >= 4.5F;
    };
    if (!readable(hover)) {
        hover = black ? lighten(accent, 0.08F) : darken(accent, 0.06F);
    }
    if (!readable(pressed)) {
        pressed = black ? lighten(accent, 0.20F) : darken(accent, 0.18F);
    }
    theme.set_token("accent-contrast",
                    StyleValue{black ? Color::from_rgb(0, 0, 0) : Color::from_rgb(255, 255, 255)});
    auto soft = color_scheme == ColorScheme::Dark ? lighten(accent, 0.10F) : lighten(accent, 0.72F);

    // The chosen accent is the *fill* color and is used unmodified in both
    // schemes, matching how GNOME applies a system accent. The standalone-text
    // accent is nudged toward the far end of the scheme so accent-colored text
    // and links keep their contrast against the page.
    auto standalone =
        color_scheme == ColorScheme::Dark ? lighten(accent, 0.28F) : darken(accent, 0.14F);

    theme.set_token("accent-bg", StyleValue{accent});
    theme.set_token("accent", StyleValue{standalone});
    theme.set_token("accent-hover", StyleValue{hover});
    theme.set_token("accent-pressed", StyleValue{pressed});
    theme.set_token("accent-soft", StyleValue{soft});
    theme.set_token("accent-source", StyleValue{std::string("override")});
}

/// Override the hardcoded Linux palette with colors parsed from the on-disk
/// desktop theme stylesheet. The accent slots are intentionally left untouched
/// so the subsequent `apply_accent_override` (system/portal accent) still wins.
void apply_desktop_palette_override(Theme& theme, const DesktopPalette& palette) {
    if (palette.has_window_bg) {
        theme.set_token("window-bg", StyleValue{palette.window_bg});
    }
    if (palette.has_window_fg) {
        theme.set_token("text-primary", StyleValue{palette.window_fg});
    }
    if (palette.has_view_bg) {
        theme.set_token("surface-field", StyleValue{palette.view_bg});
        theme.set_token("surface-card", StyleValue{palette.view_bg});
    }
    if (palette.has_view_fg) {
        theme.set_token("text-secondary", StyleValue{palette.view_fg});
    }
    if (palette.has_borders) {
        theme.set_token("border-subtle", StyleValue{palette.borders});
        theme.set_token("border-field", StyleValue{palette.borders});
    }
    if (palette.has_borders_dark) {
        theme.set_token("border-strong", StyleValue{palette.borders_dark});
    }
    theme.set_token("palette-source", StyleValue{std::string("stylesheet")});
}

} // namespace

ThemeFamily default_theme_family_for(const SystemPreferences& system_preferences) {
    switch (system_preferences.platform_family) {
    case PlatformFamily::Windows:
        // Windows 11 ships as build 22000 and later. A known older build maps to
        // the Windows 10 fallback; an unknown build (0) assumes the modern family.
        return (system_preferences.os_version_build != 0 &&
                system_preferences.os_version_build < 22000)
                   ? ThemeFamily::Windows10
                   : ThemeFamily::Windows11;
    case PlatformFamily::MacOS:
        return ThemeFamily::MacOS26;
    case PlatformFamily::Linux:
    case PlatformFamily::Unknown:
    default:
        return ThemeFamily::LinuxGnome;
    }
}

ResolvedThemeSelection resolve_theme_selection(const ThemeSelection& selection,
                                               const SystemPreferences& system_preferences) {
    ResolvedThemeSelection resolved;
    resolved.family = selection.family == ThemeFamily::SystemDefault
                          ? default_theme_family_for(system_preferences)
                          : selection.family;
    resolved.color_scheme =
        selection.color_scheme_override.value_or(system_preferences.color_scheme);
    resolved.density = selection.density == ThemeDensity::SystemDefault ? ThemeDensity::Standard
                                                                        : selection.density;
    resolved.accent_color = selection.accent_color_override.has_value()
                                ? selection.accent_color_override
                                : system_preferences.accent_color;
    resolved.high_contrast =
        selection.force_high_contrast || system_preferences.contrast == ContrastPreference::High;

    switch (selection.motion_policy) {
    case MotionPolicy::Reduced:
        resolved.reduced_motion = true;
        break;
    case MotionPolicy::Normal:
        resolved.reduced_motion = false;
        break;
    case MotionPolicy::FollowSystem:
    default:
        resolved.reduced_motion = system_preferences.motion == MotionPreference::Reduced;
        break;
    }

    switch (selection.transparency_policy) {
    case TransparencyPolicy::Reduced:
        resolved.transparency_allowed = false;
        break;
    case TransparencyPolicy::Allowed:
        resolved.transparency_allowed = true;
        break;
    case TransparencyPolicy::FollowSystem:
    default:
        resolved.transparency_allowed =
            system_preferences.transparency == TransparencyPreference::Allowed;
        break;
    }

    resolved.backdrop = resolve_backdrop(
        system_preferences.backdrop, resolved.transparency_allowed, resolved.high_contrast);

    // Windows accessibility text scaling ranges from 100% to 225%.
    resolved.text_scale = std::clamp(system_preferences.text_scale_factor, 1.0F, 2.25F);

    return resolved;
}

std::shared_ptr<Theme> make_theme(const ResolvedThemeSelection& selection,
                                  const SystemPreferences& system_preferences) {
    std::unique_ptr<Theme> theme;

    switch (selection.family) {
    case ThemeFamily::LinuxGnome:
        theme = Theme::make_linux_gnome(selection.color_scheme);
        break;
    case ThemeFamily::Windows11:
        theme = Theme::make_windows_11(selection.color_scheme);
        break;
    case ThemeFamily::Windows10:
        theme = Theme::make_windows_10(selection.color_scheme);
        break;
    case ThemeFamily::MacOS26:
        theme = Theme::make_macos_26(selection.color_scheme);
        break;
    case ThemeFamily::SystemDefault:
    default:
        theme = Theme::make_linux_gnome(selection.color_scheme);
        break;
    }

    // High contrast mandates a guaranteed-contrast palette; a GTK stylesheet
    // override would weaken that guarantee, so it is skipped in that mode.
    if (selection.family == ThemeFamily::LinuxGnome && !selection.high_contrast &&
        system_preferences.gtk_theme_name.has_value()) {
        const bool dark = selection.color_scheme == ColorScheme::Dark;
        if (auto palette = load_desktop_palette(*system_preferences.gtk_theme_name, dark)) {
            apply_desktop_palette_override(*theme, *palette);
        }
    }

    if (selection.high_contrast) {
        apply_high_contrast(*theme, selection.color_scheme);
    }
    if (!selection.transparency_allowed) {
        theme->set_token("transparency-mode", StyleValue{std::string("reduced")});
    }
    if (selection.reduced_motion) {
        theme->set_token("motion-mode", StyleValue{std::string("reduced")});
    }
    theme->set_token("backdrop-mode",
                     StyleValue{std::string(backdrop_mode_token(selection.backdrop))});

    apply_density(*theme, selection.density);
    apply_text_scale(*theme, selection.text_scale);
    // High contrast mandates system colors; a custom accent override would defeat
    // the contrast guarantee, so it is intentionally skipped in that mode.
    if (!selection.high_contrast) {
        apply_accent_override(*theme, selection.color_scheme, selection.accent_color);
    }

    theme->set_token(
        "font-family-ui",
        StyleValue{system_preferences.system_font_name.value_or(std::string("System"))});
    theme->set_token("font-family-document",
                     StyleValue{system_preferences.system_document_font_name.value_or(
                         std::string("System-Document"))});
    theme->set_token("font-family-monospace",
                     StyleValue{system_preferences.system_monospace_font_name.value_or(
                         std::string("System-Monospace"))});

    return std::shared_ptr<Theme>(theme.release());
}

} // namespace nk
