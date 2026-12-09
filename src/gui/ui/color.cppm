/// Colours, written as hex literals that are checked at compile time (LNG-001).
export module gfc.ui:color;

import std;

export namespace gfc::ui {

/// An 8-bit sRGB colour with alpha.
struct Color
{
    std::uint8_t r{};      ///< Red.
    std::uint8_t g{};      ///< Green.
    std::uint8_t b{};      ///< Blue.
    std::uint8_t a{ 255 }; ///< Alpha (255 = opaque).

    /// @brief Replaces the alpha channel.
    /// @param[in] opacity  the new opacity from 0 (transparent) to 1 (opaque); clamped.
    /// @return the colour with the new alpha.
    [[nodiscard]] constexpr Color withAlpha(float opacity) const noexcept
    {
        const float clamped = std::clamp(opacity, 0.0F, 1.0F);
        return { .r = r, .g = g, .b = b, .a = static_cast<std::uint8_t>(std::lround(clamped * 255.0F)) };
    }

    /// @brief Converts a channel to a float.
    /// @param[in] channel  the channel value.
    /// @return the channel from 0 to 1.
    [[nodiscard]] static constexpr float normalized(std::uint8_t channel) noexcept
    {
        return static_cast<float>(channel) / 255.0F;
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
[[nodiscard]] constexpr Color mix(Color from, Color to, float t) noexcept
{
    const float clamped = std::clamp(t, 0.0F, 1.0F);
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
    if (digit >= '0' && digit <= '9')
    {
        return static_cast<std::uint8_t>(digit - '0');
    }
    if (digit >= 'a' && digit <= 'f')
    {
        return static_cast<std::uint8_t>(digit - 'a' + 10);
    }
    if (digit >= 'A' && digit <= 'F')
    {
        return static_cast<std::uint8_t>(digit - 'A' + 10);
    }
    return std::nullopt;
}

} // namespace detail

/// @brief Parses "#rrggbb" or "#rrggbbaa".
/// @param[in] text  the colour text.
/// @return the colour, or std::nullopt if @p text is malformed.
[[nodiscard]] constexpr std::optional<Color> parseColor(std::string_view text) noexcept
{
    if (!text.starts_with('#') || (text.size() != 7 && text.size() != 9))
    {
        return std::nullopt;
    }
    std::array<std::uint8_t, 4> channels{ 0, 0, 0, 255 };
    for (std::size_t index = 0; index + 1 < text.size(); index += 2)
    {
        const auto high = detail::hexDigit(text[index + 1]);
        const auto low = detail::hexDigit(text[index + 2]); // in range: the size is odd, so a pair always follows '#'
        if (!high.has_value() || !low.has_value())
        {
            return std::nullopt;
        }
        channels.at(index / 2) = static_cast<std::uint8_t>((*high * 16) + *low);
    }
    return Color{ .r = channels[0], .g = channels[1], .b = channels[2], .a = channels[3] };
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
        throw "colour literals must be written as #rrggbb or #rrggbbaa"; // NOLINT(hicpp-exception-baseclass): consteval diagnostic only
    }
    return *color;
}

} // namespace literals

} // namespace gfc::ui
