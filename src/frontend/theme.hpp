#pragma once

/// @file theme.hpp
/// @brief Gridphonic design-token layer: dark/light palettes, fonts, and the
/// NodalKit `Theme` that stock widgets resolve through. Values are transcribed
/// from `design_handoff_gridphonic_ui/DESIGN_NODALKIT_CONTEXT.md` (surfaces
/// 1a-1g) and amended per `design_handoff_gridphonic_ui/COLOR_TOKEN_SPEC.md`
/// (2026-08: light-scheme corrections, `state-*-text` roles, hue-285 light
/// neutrals). Custom-drawn surfaces (tracker grid, piano roll, meters) read the
/// concrete `nk::Color`s in `Palette`; stock widgets follow the built `nk::Theme`.

#include <memory>
#include <nk/foundation/types.h>
#include <nk/style/theme.h>
#include <nk/style/theme_selection.h>
#include <nk/text/font.h>
#include <string>

namespace gridphonic::frontend {

/// Alpha-composite `over` onto opaque `base` (both treated as opaque).
[[nodiscard]] inline nk::Color mix(nk::Color base, nk::Color over, float alpha)
{
    const float inv = 1.0F - alpha;
    return {
        (base.r * inv) + (over.r * alpha),
        (base.g * inv) + (over.g * alpha),
        (base.b * inv) + (over.b * alpha),
        1.0F,
    };
}

/// Return `color` with its alpha replaced (for translucent washes / rings).
[[nodiscard]] inline nk::Color with_alpha(nk::Color color, float alpha)
{
    return {color.r, color.g, color.b, alpha};
}

/// The full Gridphonic surface + semantic palette for one color scheme.
/// One flat struct so the dense custom surfaces can grab exact colors cheaply.
struct Palette
{
    bool dark = true;

    // Surfaces / chrome.
    nk::Color bg_window;
    nk::Color bg_titlebar;
    nk::Color bg_toolbar;
    nk::Color bg_panel;
    nk::Color bg_surface;
    nk::Color bg_raised;
    nk::Color bg_mixer_strip;
    nk::Color bg_input;
    nk::Color meter_trough;
    nk::Color bg_grid;

    // Lines.
    nk::Color border_hairline;
    nk::Color border_line;

    // Text ramp.
    nk::Color text_primary;
    nk::Color text_secondary;
    nk::Color text_tertiary;
    nk::Color text_dim;
    nk::Color text_faint;

    // Accent + state.
    nk::Color accent;
    nk::Color accent_hover;
    nk::Color accent_ink; ///< Foreground drawn on a filled accent surface.
    nk::Color glyph_end;  ///< App-glyph gradient terminus.
    nk::Color note_off;
    nk::Color state_ok;
    nk::Color state_warn;
    nk::Color state_clip;
    /// State color used as *text* on a neutral surface (xrun counts, InfoBar
    /// labels, chip glyphs). Deepened in light mode to clear 4.5:1; aliases the
    /// base state color in dark. See COLOR_TOKEN_SPEC.md §2/§5.
    nk::Color state_ok_text;
    nk::Color state_warn_text;
    nk::Color state_clip_text;
    nk::Color meter_mid; ///< Meter gradient mid stop.

    // --- Derived washes over their intended base (pre-blended, opaque). ---
    [[nodiscard]] nk::Color accent_fill_panel() const
    {
        return mix(bg_panel, accent, 0.15F);
    }
    [[nodiscard]] nk::Color accent_selected_row() const
    {
        return mix(bg_panel, accent, 0.22F);
    }
    [[nodiscard]] nk::Color accent_cell() const
    {
        return mix(bg_grid, accent, 0.24F);
    }
    [[nodiscard]] nk::Color accent_wash_grid() const
    {
        return mix(bg_grid, accent, 0.15F);
    }
    [[nodiscard]] nk::Color phrase_row() const
    {
        return dark ? mix(bg_grid, nk::Color::from_rgb(255, 255, 255), 0.016F)
                    : mix(bg_grid, nk::Color::from_rgb(0, 0, 0), 0.02F);
    }
    [[nodiscard]] nk::Color mute_wash() const
    {
        return dark ? nk::Color::from_rgb(255, 255, 255) : nk::Color::from_rgb(0, 0, 0);
    }
};

[[nodiscard]] inline Palette make_dark_palette()
{
    Palette p;
    p.dark = true;
    p.bg_window = nk::Color::from_rgb(0x13, 0x13, 0x18);
    p.bg_titlebar = nk::Color::from_rgb(0x15, 0x15, 0x1b);
    p.bg_toolbar = nk::Color::from_rgb(0x16, 0x16, 0x1c);
    p.bg_panel = nk::Color::from_rgb(0x14, 0x14, 0x19);
    p.bg_surface = nk::Color::from_rgb(0x17, 0x17, 0x1d);
    p.bg_raised = nk::Color::from_rgb(0x20, 0x20, 0x2a);
    p.bg_mixer_strip = nk::Color::from_rgb(0x18, 0x18, 0x20);
    p.bg_input = nk::Color::from_rgb(0x0f, 0x0f, 0x14);
    p.meter_trough = nk::Color::from_rgb(0x0c, 0x0c, 0x10);
    p.bg_grid = nk::Color::from_rgb(0x0d, 0x0d, 0x12);
    p.border_hairline = nk::Color::from_rgb(0x23, 0x23, 0x2b);
    p.border_line = nk::Color::from_rgb(0x31, 0x31, 0x3c);
    p.text_primary = nk::Color::from_rgb(0xe7, 0xe7, 0xee);
    p.text_secondary = nk::Color::from_rgb(0xc6, 0xc6, 0xd0);
    p.text_tertiary = nk::Color::from_rgb(0x9a, 0x9a, 0xa6);
    p.text_dim = nk::Color::from_rgb(0x6a, 0x6a, 0x77);
    p.text_faint = nk::Color::from_rgb(0x4a, 0x4a, 0x56);
    p.accent = nk::Color::from_rgb(0xb2, 0x6b, 0xff);
    p.accent_hover = nk::Color::from_rgb(0xd9, 0xb6, 0xff);
    p.accent_ink = nk::Color::from_rgb(0x16, 0x0a, 0x22);
    p.glyph_end = nk::Color::from_rgb(0x6f, 0x32, 0xc4);
    p.note_off = nk::Color::from_rgb(0xa6, 0x78, 0xd0);
    p.state_ok = nk::Color::from_rgb(0x4f, 0xd6, 0x7f);
    p.state_warn = nk::Color::from_rgb(0xe0, 0xa5, 0x4a);
    p.state_clip = nk::Color::from_rgb(0xff, 0x5f, 0x57);
    // Dark base states already clear 4.5:1 as text, so the -text roles alias.
    p.state_ok_text = p.state_ok;
    p.state_warn_text = p.state_warn;
    p.state_clip_text = p.state_clip;
    p.meter_mid = nk::Color::from_rgb(0xe9, 0xd2, 0x4a);
    return p;
}

[[nodiscard]] inline Palette make_light_palette()
{
    Palette p;
    p.dark = false;
    // Light neutrals sit on the same hue-285 ramp as dark (COLOR_TOKEN_SPEC.md §4.2).
    p.bg_window = nk::Color::from_rgb(0xed, 0xed, 0xf2);
    p.bg_titlebar = nk::Color::from_rgb(0xe5, 0xe5, 0xea);
    p.bg_toolbar = nk::Color::from_rgb(0xef, 0xef, 0xf4);
    p.bg_panel = nk::Color::from_rgb(0xf3, 0xf3, 0xf6);
    p.bg_surface = nk::Color::from_rgb(0xff, 0xff, 0xff);
    p.bg_raised = nk::Color::from_rgb(0xff, 0xff, 0xff);
    p.bg_mixer_strip = nk::Color::from_rgb(0xff, 0xff, 0xff);
    p.bg_input = nk::Color::from_rgb(0xff, 0xff, 0xff);
    p.meter_trough = nk::Color::from_rgb(0xe7, 0xe7, 0xec);
    p.bg_grid = nk::Color::from_rgb(0xfb, 0xfb, 0xfd);
    p.border_hairline = nk::Color::from_rgb(0xdb, 0xdc, 0xe3);
    p.border_line = nk::Color::from_rgb(0xd3, 0xd3, 0xda);
    p.text_primary = nk::Color::from_rgb(0x1c, 0x1c, 0x24);
    p.text_secondary = nk::Color::from_rgb(0x3a, 0x3a, 0x44);
    p.text_tertiary = nk::Color::from_rgb(0x5c, 0x5c, 0x68);
    p.text_dim = nk::Color::from_rgb(0x8a, 0x8a, 0x96);
    p.text_faint = nk::Color::from_rgb(0xb4, 0xb4, 0xbe);
    p.accent = nk::Color::from_rgb(0x8b, 0x3f, 0xe0);
    p.accent_hover = nk::Color::from_rgb(0xa7, 0x6b, 0xec);
    p.accent_ink = nk::Color::from_rgb(0xff, 0xff, 0xff);
    p.glyph_end = nk::Color::from_rgb(0x6f, 0x32, 0xc4);
    p.note_off = nk::Color::from_rgb(0x7a, 0x4f, 0xb0);
    p.state_ok = nk::Color::from_rgb(0x17, 0x97, 0x4f);
    p.state_warn = nk::Color::from_rgb(0xb8, 0x75, 0x03);
    p.state_clip = nk::Color::from_rgb(0xe5, 0x45, 0x3d);
    p.state_ok_text = nk::Color::from_rgb(0x11, 0x7c, 0x40);
    p.state_warn_text = nk::Color::from_rgb(0x98, 0x5f, 0x00);
    p.state_clip_text = nk::Color::from_rgb(0xbc, 0x41, 0x3a);
    p.meter_mid = nk::Color::from_rgb(0xd4, 0xbb, 0x2c);
    return p;
}

// --- Typography -------------------------------------------------------------
// IBM Plex Sans/Mono are the design faces; when unavailable we fall back to the
// system UI face and Menlo per the handoff's typography note.
inline constexpr const char* kSansFamily = ""; ///< system UI face
inline constexpr const char* kMonoFamily = "Menlo";

[[nodiscard]] inline nk::FontDescriptor sans(float size,
                                             nk::FontWeight weight = nk::FontWeight::Medium)
{
    return nk::FontDescriptor{.family = kSansFamily, .size = size, .weight = weight};
}

[[nodiscard]] inline nk::FontDescriptor mono(float size,
                                             nk::FontWeight weight = nk::FontWeight::Regular)
{
    return nk::FontDescriptor{.family = kMonoFamily, .size = size, .weight = weight};
}

/// Build the NodalKit `Theme` stock widgets resolve through, seeded from the
/// matching built-in family and overridden with the Gridphonic palette.
///
/// NodalKit widget style rules reference colors indirectly by *named token*
/// (e.g. a button rule sets `background = "surface-raised"`, resolved against
/// the theme's `surface-raised` color token). We therefore override NodalKit's
/// own token names — not app-local aliases — so every stock widget (Toolbar,
/// Button, TabBar, StatusBar, SpinButton, Slider, SplitView, dialogs) adopts
/// the design instead of the toolkit's default blue/grey. Token names verified
/// against `subprojects/nodalkit/src/style/theme.cpp`. Metric tokens apply the
/// design's Compact density using NodalKit's supported compact profile
/// (`subprojects/nodalkit/src/style/theme_selection.cpp`).
[[nodiscard]] inline std::shared_ptr<nk::Theme> build_theme(const Palette& palette)
{
    std::shared_ptr<nk::Theme> theme =
        palette.dark ? nk::Theme::make_dark() : nk::Theme::make_light();

    const nk::Color black = nk::Color::from_rgb(0, 0, 0);

    // --- Surfaces (window back-to-front) ---
    theme->set_token("window-bg", nk::StyleValue{palette.bg_window});
    theme->set_token("surface-panel", nk::StyleValue{palette.bg_panel});
    theme->set_token("surface-card", nk::StyleValue{palette.bg_surface});
    theme->set_token("surface-raised", nk::StyleValue{palette.bg_raised});
    theme->set_token("surface-hover", nk::StyleValue{palette.bg_raised});
    theme->set_token("surface-pressed",
                     nk::StyleValue{mix(palette.bg_raised, palette.text_primary, 0.06F)});

    // --- Inputs / lines ---
    theme->set_token("field-bg", nk::StyleValue{palette.bg_input});
    theme->set_token("field-border", nk::StyleValue{palette.border_line});
    theme->set_token("border-subtle", nk::StyleValue{palette.border_hairline});
    theme->set_token("border-strong", nk::StyleValue{palette.border_line});

    // --- Text ramp ---
    theme->set_token("text-primary", nk::StyleValue{palette.text_primary});
    theme->set_token("text-secondary", nk::StyleValue{palette.text_secondary});
    theme->set_token("text-disabled", nk::StyleValue{palette.text_dim});

    // --- Accent + focus ---
    theme->set_token("accent", nk::StyleValue{palette.accent});
    theme->set_token("accent-hover", nk::StyleValue{palette.accent_hover});
    theme->set_token("accent-pressed", nk::StyleValue{mix(palette.accent, black, 0.14F)});
    theme->set_token("accent-soft", nk::StyleValue{palette.accent_fill_panel()});
    theme->set_token("accent-contrast", nk::StyleValue{palette.accent_ink});
    theme->set_token("focus-ring", nk::StyleValue{palette.accent});

    // --- State (fills vs. text roles; COLOR_TOKEN_SPEC.md §5). Published under
    // NodalKit's kebab-case token convention for style rules; no stock widget
    // consumes these yet — custom surfaces read `Palette` directly.
    theme->set_token("state-ok", nk::StyleValue{palette.state_ok});
    theme->set_token("state-warn", nk::StyleValue{palette.state_warn});
    theme->set_token("state-clip", nk::StyleValue{palette.state_clip});
    theme->set_token("state-ok-text", nk::StyleValue{palette.state_ok_text});
    theme->set_token("state-warn-text", nk::StyleValue{palette.state_warn_text});
    theme->set_token("state-clip-text", nk::StyleValue{palette.state_clip_text});

    // --- Scrollbars ---
    theme->set_token("scrollbar-track", nk::StyleValue{palette.meter_trough});
    theme->set_token("scrollbar-thumb", nk::StyleValue{palette.border_line});

    // --- Compact density metrics (design target) ---
    theme->set_token("spacing-xs", nk::StyleValue{4.0F});
    theme->set_token("spacing-sm", nk::StyleValue{6.0F});
    theme->set_token("spacing-md", nk::StyleValue{10.0F});
    theme->set_token("spacing-lg", nk::StyleValue{14.0F});
    theme->set_token("spacing-xl", nk::StyleValue{20.0F});
    theme->set_token("control-height", nk::StyleValue{30.0F});
    theme->set_token("menu-height", nk::StyleValue{30.0F});
    theme->set_token("status-height", nk::StyleValue{26.0F});
    theme->set_token("density", nk::StyleValue{std::string("compact")});

    return theme;
}

} // namespace gridphonic::frontend
