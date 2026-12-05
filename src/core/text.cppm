/// @file
/// @brief Number parsing on string views; the only place where `std::from_chars` pointers are used (LNG-010).
export module gfc.core:text;

import std;

export namespace gfc::core {

/// @brief A number read from the start of a text.
/// @tparam T  the arithmetic type.
template<typename T>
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
{ return static_cast<std::size_t>(std::ranges::distance(text | std::views::take_while(std::move(predicate)))); }

/// @brief Counts the trailing characters of a text that satisfy a predicate.
/// @tparam Predicate  a predicate over characters.
/// @param[in] text       the text.
/// @param[in] predicate  the condition every counted character satisfies.
/// @return the length of the longest suffix of @p text whose characters all satisfy @p predicate.
template<std::predicate<char> Predicate>
[[nodiscard]] constexpr std::size_t suffixLength(std::string_view text, Predicate predicate)
{ return static_cast<std::size_t>(std::ranges::distance(text | std::views::reverse | std::views::take_while(std::move(predicate)))); }

} // namespace gfc::core
