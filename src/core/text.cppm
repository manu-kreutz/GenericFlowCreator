/// @file
/// @brief Text helpers on string views: number parsing (the only place where `std::from_chars` pointers
/// are used, LNG-011) and UTF-8 validation.
export module gfc.core:text;

import std;

namespace gfc::core::detail {

inline constexpr std::uint8_t ASCII_MASK = 0x80U;         ///< Lead byte 0xxxxxxx: 1-byte sequence.
inline constexpr std::uint8_t TWO_BYTE_MASK = 0xE0U;      ///< Lead byte 110xxxxx: 2-byte sequence ...
inline constexpr std::uint8_t TWO_BYTE_BITS = 0xC0U;      ///< ... identified by these bits.
inline constexpr std::uint8_t THREE_BYTE_MASK = 0xF0U;    ///< Lead byte 1110xxxx: 3-byte sequence ...
inline constexpr std::uint8_t THREE_BYTE_BITS = 0xE0U;    ///< ... identified by these bits.
inline constexpr std::uint8_t FOUR_BYTE_MASK = 0xF8U;     ///< Lead byte 11110xxx: 4-byte sequence ...
inline constexpr std::uint8_t FOUR_BYTE_BITS = 0xF0U;     ///< ... identified by these bits.
inline constexpr std::uint8_t LEAD_PAYLOAD = 0x7FU;       ///< Shifted right by the length: payload bits of a lead byte.
inline constexpr std::uint8_t CONTINUATION_MASK = 0xC0U;  ///< Continuation byte 10xxxxxx ...
inline constexpr std::uint8_t CONTINUATION_BITS = 0x80U;  ///< ... identified by these bits.
inline constexpr std::uint8_t CONTINUATION_VALUE = 0x3FU; ///< Payload bits of a continuation byte.
inline constexpr unsigned BITS_PER_CONTINUATION = 6U;     ///< Payload bits per continuation byte.
inline constexpr char32_t TWO_BYTE_MINIMUM = 0x80U;       ///< Smallest code point of a 2-byte sequence (no overlong forms).
inline constexpr char32_t THREE_BYTE_MINIMUM = 0x800U;    ///< Smallest code point of a 3-byte sequence.
inline constexpr char32_t FOUR_BYTE_MINIMUM = 0x10000U;   ///< Smallest code point of a 4-byte sequence.
inline constexpr char32_t SURROGATE_FIRST = 0xD800U;      ///< First UTF-16 surrogate (not a character).
inline constexpr char32_t SURROGATE_LAST = 0xDFFFU;       ///< Last UTF-16 surrogate.
inline constexpr char32_t CODE_POINT_MAX = 0x10FFFFU;     ///< Largest Unicode code point.

/// @brief Reads the length of a UTF-8 sequence from its lead byte (RFC 3629, section 4).
/// @param[in] lead  the first byte of the sequence.
/// @return 1 to 4, or 0 if @p lead cannot start a sequence.
[[nodiscard]] constexpr std::size_t utf8Length(std::uint8_t lead) noexcept
{
    if ((lead & ASCII_MASK) == 0)
    {
        return 1;
    }
    if ((lead & TWO_BYTE_MASK) == TWO_BYTE_BITS)
    {
        return 2;
    }
    if ((lead & THREE_BYTE_MASK) == THREE_BYTE_BITS)
    {
        return 3;
    }
    if ((lead & FOUR_BYTE_MASK) == FOUR_BYTE_BITS)
    {
        return 4;
    }
    return 0;
}

/// @brief Returns the smallest code point a sequence of a given length may encode.
/// @param[in] length  the sequence length, 2 to 4.
/// @return the smallest code point; smaller ones in this length are overlong forms.
[[nodiscard]] constexpr char32_t utf8Minimum(std::size_t length) noexcept
{
    if (length == 2)
    {
        return TWO_BYTE_MINIMUM;
    }
    return length == 3 ? THREE_BYTE_MINIMUM : FOUR_BYTE_MINIMUM;
}

/// @brief Decodes the UTF-8 sequence at the start of a text.
/// @param[in] text  the text, not empty.
/// @return the length of the valid sequence at the start of @p text, or 0 if it is not valid UTF-8.
[[nodiscard]] constexpr std::size_t utf8SequenceLength(std::string_view text) noexcept
{
    const auto lead = static_cast<std::uint8_t>(text.front());
    const std::size_t length = utf8Length(lead);
    if (length <= 1)
    {
        return length;
    }
    if (text.size() < length)
    {
        return 0;
    }
    char32_t code = static_cast<char32_t>(lead) & (static_cast<char32_t>(LEAD_PAYLOAD) >> length);
    for (const char byte : text.substr(1, length - 1))
    {
        const auto continuation = static_cast<std::uint8_t>(byte);
        if ((continuation & CONTINUATION_MASK) != CONTINUATION_BITS)
        {
            return 0;
        }
        code = (code << BITS_PER_CONTINUATION) | (continuation & CONTINUATION_VALUE);
    }
    const bool valid = code >= utf8Minimum(length) && code <= CODE_POINT_MAX && (code < SURROGATE_FIRST || code > SURROGATE_LAST);
    return valid ? length : 0;
}

} // namespace gfc::core::detail

export namespace gfc::core {

/// @brief Checks whether a text is valid UTF-8 (RFC 3629: no overlong forms, no surrogates, nothing
/// above U+10FFFF). Every text that ends up in a file must be valid, because the file formats store
/// UTF-8 only.
/// @param[in] text  the text to check.
/// @return true if @p text is valid UTF-8.
[[nodiscard]] constexpr bool isUtf8(std::string_view text) noexcept
{
    while (!text.empty())
    {
        const std::size_t length = detail::utf8SequenceLength(text);
        if (length == 0)
        {
            return false;
        }
        text.remove_prefix(length);
    }
    return true;
}

/// @brief A number read from the start of a text.
/// @tparam T  the arithmetic type.
template<typename T>
    requires std::is_arithmetic_v<T>
struct NumberPrefix
{
    T value{};            ///< The number.
    std::size_t length{}; ///< Number of characters it occupies.
};

/// @brief Reads a number from the start of a text (no leading spaces, no '+' sign, locale independent).
/// @tparam T  an integral or floating-point type.
/// @param[in] text  the text, e.g. "2.5 kW".
/// @return the number and its length, or std::nullopt if @p text does not start with a number that
///         fits into @p T.
template<typename T>
    requires std::is_arithmetic_v<T>
[[nodiscard]] std::optional<NumberPrefix<T>> parseNumber(std::string_view text) noexcept
{
    T value{};
    const auto [end, error] = std::from_chars(std::to_address(text.begin()), std::to_address(text.end()), value);
    if (error != std::errc{})
    {
        return std::nullopt;
    }
    return NumberPrefix<T>{ .value = value, .length = static_cast<std::size_t>(end - std::to_address(text.begin())) };
}

/// @brief Reads a number that spans a whole text.
/// @tparam T  an integral or floating-point type.
/// @param[in] text  the text, e.g. "42".
/// @return the number, or std::nullopt if @p text is not exactly one number that fits into @p T.
template<typename T>
    requires std::is_arithmetic_v<T>
[[nodiscard]] std::optional<T> parseWholeNumber(std::string_view text) noexcept
{
    const auto prefix = parseNumber<T>(text);
    if (!prefix.has_value() || prefix->length != text.size())
    {
        return std::nullopt;
    }
    return prefix->value;
}

/// @brief Counts the leading characters of a text that satisfy a predicate.
/// @tparam Predicate  a predicate over characters.
/// @param[in] text       the text.
/// @param[in] predicate  the condition every counted character satisfies.
/// @return the length of the longest prefix of @p text whose characters all satisfy @p predicate.
template<std::predicate<char> Predicate>
[[nodiscard]] constexpr std::size_t prefixLength(std::string_view text, Predicate predicate)
{
    return static_cast<std::size_t>(std::ranges::distance(text | std::views::take_while(std::move(predicate))));
}

/// @brief Counts the trailing characters of a text that satisfy a predicate.
/// @tparam Predicate  a predicate over characters.
/// @param[in] text       the text.
/// @param[in] predicate  the condition every counted character satisfies.
/// @return the length of the longest suffix of @p text whose characters all satisfy @p predicate.
template<std::predicate<char> Predicate>
[[nodiscard]] constexpr std::size_t suffixLength(std::string_view text, Predicate predicate)
{
    return static_cast<std::size_t>(std::ranges::distance(text | std::views::reverse | std::views::take_while(std::move(predicate))));
}

} // namespace gfc::core
