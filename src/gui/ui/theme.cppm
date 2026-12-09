/// The colour themes of the GUI: the dark and light palettes of the README hero images.
export module gfc.ui:theme;

import std;
import :color;

export namespace gfc::ui {

/// The available themes.
enum class ThemeKind : std::uint8_t
{
    DARK,
    LIGHT,
};

/// The opacity steps of the design, from barely visible to almost opaque. Tints, overlays and borders use
/// these steps instead of ad-hoc alpha values, so all widgets have the same visual weight.
namespace opacity {
inline constexpr float FAINT = 0.03F;      ///< Zebra stripes of tables.
inline constexpr float SUBTLE = 0.15F;     ///< Tinted backgrounds (badges, rubber band).
inline constexpr float SOFT = 0.25F;       ///< Selected rows and headers.
inline constexpr float MEDIUM = 0.4F;      ///< Pressed headers, text selection, modal dimming.
inline constexpr float STRONG = 0.6F;      ///< Pressed buttons, tinted borders.
inline constexpr float DOMINANT = 0.8F;    ///< Borders on tinted backgrounds.
inline constexpr float NEAR_OPAQUE = 0.9F; ///< Links, which must stay readable over the grid.
} // namespace opacity

/// Number of accent colours for node categories.
inline constexpr std::size_t CATEGORY_COLORS = 6;

/// Every colour the GUI uses, by role. Backends translate it into their style (e.g. ImGuiStyle);
/// nothing outside a palette hard-codes a colour.
struct Palette
{
    Color background;                              ///< Canvas and main window background.
    Color surface;                                 ///< Panels, popups and node bodies.
    Color surface_sunken;                          ///< Title bar and status bar.
    Color control;                                 ///< Input fields, inactive buttons, value bar tracks.
    Color control_hover;                           ///< Hovered controls.
    Color border;                                  ///< Borders and separators.
    Color grid;                                    ///< Dots of the canvas grid.
    Color text;                                    ///< Primary text.
    Color text_muted;                              ///< Secondary text: labels, hints.
    Color text_on_accent;                          ///< Text on accent-coloured surfaces (node headers, buttons).
    Color accent;                                  ///< Selection, focus and primary buttons.
    Color link;                                    ///< Links and pins.
    Color success;                                 ///< Passed checks.
    Color warning;                                 ///< Failed checks of severity warning.
    Color error;                                   ///< Errors and failed checks of severity error.
    Color shadow;                                  ///< Drop shadows.
    std::array<Color, CATEGORY_COLORS> categories; ///< Node header colours, one per node category.

    /// @brief Compares all colours.
    /// @return true if both palettes are equal.
    [[nodiscard]] constexpr bool operator==(const Palette &) const = default;
};

/// The dark palette (docs/media/hero-dark.svg).
inline constexpr Palette DARK_PALETTE{
    .background = "#0d1117"_rgb,
    .surface = "#161b22"_rgb,
    .surface_sunken = "#010409"_rgb,
    .control = "#21262d"_rgb,
    .control_hover = "#30363d"_rgb,
    .border = "#30363d"_rgb,
    .grid = "#21262d"_rgb,
    .text = "#e6edf3"_rgb,
    .text_muted = "#8b949e"_rgb,
    .text_on_accent = "#ffffff"_rgb,
    .accent = "#1f6feb"_rgb,
    .link = "#39c5cf"_rgb,
    .success = "#3fb950"_rgb,
    .warning = "#d29922"_rgb,
    .error = "#f85149"_rgb,
    .shadow = "#00000066"_rgb,
    .categories = { "#1f6feb"_rgb, "#8957e5"_rgb, "#238636"_rgb, "#bd561d"_rgb, "#1b7c83"_rgb, "#bf4b8a"_rgb },
};

/// The light palette (docs/media/hero-light.svg).
inline constexpr Palette LIGHT_PALETTE{
    .background = "#ffffff"_rgb,
    .surface = "#f6f8fa"_rgb,
    .surface_sunken = "#eff2f5"_rgb,
    .control = "#e1e6eb"_rgb,
    .control_hover = "#d0d7de"_rgb,
    .border = "#d0d7de"_rgb,
    .grid = "#d8dee4"_rgb,
    .text = "#1f2328"_rgb,
    .text_muted = "#59636e"_rgb,
    .text_on_accent = "#ffffff"_rgb,
    .accent = "#0969da"_rgb,
    .link = "#1b7c83"_rgb,
    .success = "#1a7f37"_rgb,
    .warning = "#9a6700"_rgb,
    .error = "#d1242f"_rgb,
    .shadow = "#1f232826"_rgb,
    .categories = { "#0969da"_rgb, "#8250df"_rgb, "#1a7f37"_rgb, "#bc4c00"_rgb, "#1b7c83"_rgb, "#bf3989"_rgb },
};

/// @brief Looks up the palette of a theme.
/// @param[in] kind  the theme.
/// @return its palette.
[[nodiscard]] constexpr const Palette & palette(ThemeKind kind) noexcept
{
    return kind == ThemeKind::LIGHT ? LIGHT_PALETTE : DARK_PALETTE;
}

/// @brief Names a theme for menus and logs.
/// @param[in] kind  the theme.
/// @return "Dark" or "Light".
[[nodiscard]] constexpr std::string_view toString(ThemeKind kind) noexcept
{
    return kind == ThemeKind::LIGHT ? "Light" : "Dark";
}

} // namespace gfc::ui
