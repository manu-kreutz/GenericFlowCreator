module;

#include "gfc/contracts.hpp"

/// Colours, written as hex literals that are checked at compile time (LNG-001).
export module gfc.ui:color;

import std;

export namespace gfc::ui {

/// Largest value of an 8-bit colour channel: full intensity, or fully opaque for alpha.
inline constexpr std::uint8_t CHANNEL_MAX = std::numeric_limits<std::uint8_t>::max();

/// An 8-bit sRGB colour with alpha.
struct Color
{
    std::uint8_t r{};              ///< Red.
    std::uint8_t g{};              ///< Green.
    std::uint8_t b{};              ///< Blue.
    std::uint8_t a{ CHANNEL_MAX }; ///< Alpha (CHANNEL_MAX = opaque).

    /// @brief Replaces the alpha channel.
    /// @param[in] opacity  the new opacity from 0 (transparent) to 1 (opaque); clamped.
    /// @return the colour with the new alpha.
    /// @pre @p opacity is a number (not NaN).
    [[nodiscard]] constexpr Color withAlpha(float opacity) const GFC_PRE(!std::isnan(opacity))
    {
        const float clamped = std::clamp(opacity, 0.0F, 1.0F);
        // Opacity in [0, 1] to an 8-bit channel: a = round(opacity · CHANNEL_MAX).
        const auto alpha = static_cast<std::uint8_t>(std::lround(clamped * static_cast<float>(CHANNEL_MAX)));
        return { .r = r, .g = g, .b = b, .a = alpha };
    }

    /// @brief Converts a channel to a float.
    /// @param[in] channel  the channel value.
    /// @return the channel from 0 to 1.
    [[nodiscard]] static constexpr float normalized(std::uint8_t channel) noexcept
    {
        // 8-bit channel to [0, 1]: c / CHANNEL_MAX.
        return static_cast<float>(channel) / static_cast<float>(CHANNEL_MAX);
    }

    /// @brief Compares all channels.
    /// @return true if both colours are equal.
    [[nodiscard]] constexpr bool operator==(const Color &) const = default;
};

/// @brief Mixes two colours channel by channel.
/// @param[in] from  the colour at @p t = 0.
/// @param[in] to    the colour at @p t = 1.
/// @param[in] t     the mix ratio; clamped to [0, 1].
/// @return the mixed colour.
/// @pre @p t is a number (not NaN).
[[nodiscard]] constexpr Color mix(Color from, Color to, float t) GFC_PRE(!std::isnan(t))
{
    const float clamped = std::clamp(t, 0.0F, 1.0F);
    // Linear interpolation of each 8-bit channel, rounded: c = round(c_from + (c_to − c_from) · t).
    // The channels are sRGB-encoded, so this is a perceptual mix, not a physically linear one.
    const auto channel = [clamped](std::uint8_t lhs, std::uint8_t rhs)
    {
        const float value = static_cast<float>(lhs) + ((static_cast<float>(rhs) - static_cast<float>(lhs)) * clamped);
        return static_cast<std::uint8_t>(std::lround(value));
    };
    return { .r = channel(from.r, to.r), .g = channel(from.g, to.g), .b = channel(from.b, to.b), .a = channel(from.a, to.a) };
}

namespace detail {

/// @brief Reads one hexadecimal digit.
/// @param[in] digit  the character.
/// @return its value, or std::nullopt if it is not a hexadecimal digit.
[[nodiscard]] constexpr std::optional<std::uint8_t> hexDigit(char digit) noexcept
{
    constexpr int FIRST_LETTER_VALUE = 10; // 'a' and 'A' stand for 10, up to 'f' and 'F' for 15
    if (digit >= '0' && digit <= '9')
    {
        return static_cast<std::uint8_t>(digit - '0');
    }
    if (digit >= 'a' && digit <= 'f')
    {
        return static_cast<std::uint8_t>(digit - 'a' + FIRST_LETTER_VALUE);
    }
    if (digit >= 'A' && digit <= 'F')
    {
        return static_cast<std::uint8_t>(digit - 'A' + FIRST_LETTER_VALUE);
    }
    return std::nullopt;
}

} // namespace detail

/// @brief Parses "#rrggbb" or "#rrggbbaa".
/// @param[in] text  the colour text.
/// @return the colour, or std::nullopt if @p text is malformed.
[[nodiscard]] constexpr std::optional<Color> parseColor(std::string_view text) noexcept
{
    constexpr std::size_t RGB_LENGTH = std::string_view{ "#rrggbb" }.size();
    constexpr std::size_t RGBA_LENGTH = std::string_view{ "#rrggbbaa" }.size();
    constexpr int HEX_BASE = 16;
    constexpr std::size_t DIGITS_PER_CHANNEL = 2;
    if (!text.starts_with('#') || (text.size() != RGB_LENGTH && text.size() != RGBA_LENGTH))
    {
        return std::nullopt;
    }
    // r, g, b, a; the alpha stays opaque when the text has no alpha digits.
    std::array<std::uint8_t, RGBA_LENGTH / DIGITS_PER_CHANNEL> channels{ 0, 0, 0, CHANNEL_MAX };
    for (std::size_t index = 0; index + 1 < text.size(); index += DIGITS_PER_CHANNEL)
    {
        const auto high = detail::hexDigit(text.at(index + 1));
        const auto low = detail::hexDigit(text.at(index + 2)); // in range: the size is odd, so a pair always follows '#'
        if (!high.has_value() || !low.has_value())
        {
            return std::nullopt;
        }
        // Two hexadecimal digits form one byte: value = HEX_BASE · high + low.
        channels.at(index / DIGITS_PER_CHANNEL) = static_cast<std::uint8_t>((*high * HEX_BASE) + *low);
    }
    const auto [red, green, blue, alpha] = channels;
    return Color{ .r = red, .g = green, .b = blue, .a = alpha };
}

/// Colour literals, e.g. `"#161b22"_rgb`.
inline namespace literals {

/// @brief A colour literal; malformed text is a compile-time error.
/// @param[in] text    the colour as "#rrggbb" or "#rrggbbaa".
/// @param[in] length  the length of @p text.
/// @return the colour.
consteval Color operator""_rgb(const char * text, std::size_t length)
{
    const auto color = parseColor({ text, length });
    if (!color.has_value())
    {
        throw "colour literals must be written as #rrggbb or #rrggbbaa"; // NOLINT(hicpp-exception-baseclass,bugprone-std-exception-baseclass):
                                                                         // consteval diagnostic only
    }
    return *color;
}

} // namespace literals

} // namespace gfc::ui
