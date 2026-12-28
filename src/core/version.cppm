/// @file
/// @brief Versions as defined by Semantic Versioning 2.0 (https://semver.org), e.g. the version of a library.
export module gfc.core:version;

import std;
import :text;

export namespace gfc::core {

/// @brief A semantic version `MAJOR.MINOR.PATCH`, with an optional pre-release such as `-beta.2`.
///
/// Build metadata (`+20260101`) is allowed in the text but not kept, because it says nothing about which of two
/// versions is the newer one.
struct Version
{
    std::uint64_t major{};   ///< Raised by a change that breaks what uses the versioned thing.
    std::uint64_t minor{};   ///< Raised by an addition; while `major` is 0, also by a change that breaks something.
    std::uint64_t patch{};   ///< Raised by a correction.
    std::string pre_release; ///< Identifiers separated by dots, e.g. `beta.2`; empty for a release.

    /// @brief Tells whether two versions are the same.
    /// @param[in] other  the other version.
    /// @return true if all members are equal.
    [[nodiscard]] bool operator==(const Version & other) const = default;
};

} // namespace gfc::core

namespace gfc::core::detail {

/// @brief Tells whether a character is a decimal digit.
/// @param[in] character  the character.
/// @return true for 0 to 9.
[[nodiscard]] constexpr bool isVersionDigit(char character) noexcept
{
    return character >= '0' && character <= '9';
}

/// @brief Tells whether a character may appear in a pre-release or in build metadata.
/// @param[in] character  the character.
/// @return true for digits, ASCII letters and the hyphen.
[[nodiscard]] constexpr bool isVersionCharacter(char character) noexcept
{
    const bool is_letter = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
    return is_letter || isVersionDigit(character) || character == '-';
}

/// @brief A text split at a separator.
struct SplitText
{
    std::string_view head;                ///< The text before the separator, or the whole text if there is none.
    std::optional<std::string_view> tail; ///< The text after the separator, if there is one.
};

/// @brief Splits a text at the first occurrence of a separator.
/// @param[in] text       the text; the parts are views into it.
/// @param[in] separator  the separator.
/// @return the parts without the separator.
[[nodiscard]] constexpr SplitText splitAt(std::string_view text, char separator)
{
    const std::size_t position = text.find(separator);
    if (position == std::string_view::npos)
    {
        return { .head = text, .tail = std::nullopt };
    }
    return { .head = text.substr(0, position), .tail = text.substr(position + 1) };
}

/// @brief Splits a text at its dots.
/// @param[in] text  the text; the parts are views into it.
/// @return the parts, one more than there are dots; some may be empty.
[[nodiscard]] std::vector<std::string_view> versionParts(std::string_view text)
{
    if (text.empty())
    {
        return { text }; // std::views::split would give no part at all
    }
    std::vector<std::string_view> parts;
    for (const auto part : text | std::views::split('.'))
    {
        parts.emplace_back(part);
    }
    return parts;
}

/// @brief Tells whether an identifier is a number.
/// @param[in] identifier  the identifier, not empty.
/// @return true if it has only digits.
[[nodiscard]] constexpr bool isNumeric(std::string_view identifier) noexcept
{
    return std::ranges::all_of(identifier, isVersionDigit);
}

/// @brief Tells whether a number is written with needless leading zeros, which Semantic Versioning forbids.
/// @param[in] digits  the digits.
/// @return true for e.g. `01`, but not for `0`.
[[nodiscard]] constexpr bool hasLeadingZero(std::string_view digits) noexcept
{
    return digits.size() > 1 && digits.starts_with('0');
}

/// @brief Reads one of the three numbers of a version.
/// @param[in] text  its digits.
/// @return the number, or std::nullopt if it is none, has leading zeros or is too large.
[[nodiscard]] std::optional<std::uint64_t> versionNumber(std::string_view text) noexcept
{
    return hasLeadingZero(text) ? std::nullopt : parseWholeNumber<std::uint64_t>(text);
}

/// @brief Tells whether a text may be an identifier of build metadata.
/// @param[in] identifier  the text between two dots.
/// @return true if it is not empty and has only allowed characters.
[[nodiscard]] constexpr bool isBuildIdentifier(std::string_view identifier) noexcept
{
    return !identifier.empty() && std::ranges::all_of(identifier, isVersionCharacter);
}

/// @brief Tells whether a text may be an identifier of a pre-release.
/// @param[in] identifier  the text between two dots.
/// @return true if it may be one of build metadata and is no number with leading zeros.
[[nodiscard]] constexpr bool isPreReleaseIdentifier(std::string_view identifier) noexcept
{
    return isBuildIdentifier(identifier) && !(isNumeric(identifier) && hasLeadingZero(identifier));
}

/// @brief Checks identifiers that are separated by dots.
/// @tparam Predicate  a predicate over identifiers.
/// @param[in] text       the identifiers.
/// @param[in] predicate  the condition every identifier satisfies.
/// @return true if every part of @p text satisfies @p predicate.
template<std::predicate<std::string_view> Predicate>
[[nodiscard]] bool areIdentifiers(std::string_view text, Predicate predicate)
{
    return std::ranges::all_of(versionParts(text), std::move(predicate));
}

/// @brief Compares two identifiers of pre-releases: numbers by their value and before all others, the others as text.
/// @param[in] left   the first identifier.
/// @param[in] right  the second identifier.
/// @return which of them comes later.
[[nodiscard]] constexpr std::strong_ordering compareIdentifiers(std::string_view left, std::string_view right) noexcept
{
    const bool left_is_number = isNumeric(left);
    if (left_is_number != isNumeric(right))
    {
        return left_is_number ? std::strong_ordering::less : std::strong_ordering::greater;
    }
    const std::strong_ordering by_length = left.size() <=> right.size();
    // Without leading zeros the longer number is the larger one, even if it is too large for any type.
    return left_is_number && by_length != std::strong_ordering::equal ? by_length : left <=> right;
}

/// @brief Compares the pre-releases of two versions with the same three numbers.
/// @param[in] left   the first pre-release; empty for a release.
/// @param[in] right  the second pre-release; empty for a release.
/// @return which of them is newer: a release is newer than all its pre-releases.
[[nodiscard]] std::strong_ordering comparePreReleases(std::string_view left, std::string_view right)
{
    if (left.empty() != right.empty())
    {
        return left.empty() ? std::strong_ordering::greater : std::strong_ordering::less;
    }
    const std::vector<std::string_view> left_parts = versionParts(left);
    const std::vector<std::string_view> right_parts = versionParts(right);
    return std::lexicographical_compare_three_way(left_parts.begin(),
                                                  left_parts.end(),
                                                  right_parts.begin(),
                                                  right_parts.end(),
                                                  compareIdentifiers);
}

} // namespace gfc::core::detail

export namespace gfc::core {

/// @brief Tells which of two versions is the newer one (Semantic Versioning, section 11).
/// @param[in] left   the first version.
/// @param[in] right  the second version.
/// @return `greater` if @p left is newer than @p right.
[[nodiscard]] std::strong_ordering operator<=>(const Version & left, const Version & right)
{
    const auto numbers = std::tie(left.major, left.minor, left.patch) <=> std::tie(right.major, right.minor, right.patch);
    return numbers != std::strong_ordering::equal ? numbers : detail::comparePreReleases(left.pre_release, right.pre_release);
}

/// @brief Reads a semantic version.
/// @param[in] text  the text, e.g. `1.2.0` or `2.0.0-beta.1+20260101`.
/// @return the version without its build metadata, or std::nullopt if @p text is no semantic version.
[[nodiscard]] std::optional<Version> parseVersion(std::string_view text)
{
    const auto [precedence, build] = detail::splitAt(text, '+');
    if (build.has_value() && !detail::areIdentifiers(*build, detail::isBuildIdentifier))
    {
        return std::nullopt;
    }
    const auto [core, pre_release] = detail::splitAt(precedence, '-');
    if (pre_release.has_value() && !detail::areIdentifiers(*pre_release, detail::isPreReleaseIdentifier))
    {
        return std::nullopt;
    }
    const std::vector<std::string_view> numbers = detail::versionParts(core);
    constexpr std::size_t NUMBER_COUNT = 3;
    if (numbers.size() != NUMBER_COUNT)
    {
        return std::nullopt;
    }
    const auto major = detail::versionNumber(numbers.at(0));
    const auto minor = detail::versionNumber(numbers.at(1));
    const auto patch = detail::versionNumber(numbers.at(2));
    if (!major.has_value() || !minor.has_value() || !patch.has_value())
    {
        return std::nullopt;
    }
    return Version{ .major = *major, .minor = *minor, .patch = *patch, .pre_release = std::string{ pre_release.value_or("") } };
}

/// @brief Tells whether a version can stand in for another one: it is not older and has no breaking change since.
/// While the first number is 0, the second one counts breaking changes.
/// @param[in] available  the version there is.
/// @param[in] wanted     the version something was made with.
/// @return true e.g. for 1.4.0 instead of 1.2.0 and 0.2.5 instead of 0.2.0, but not for 0.3.0 instead of 0.2.0.
[[nodiscard]] bool isCompatible(const Version & available, const Version & wanted)
{
    const bool no_breaking_change = available.major == wanted.major && (wanted.major != 0 || available.minor == wanted.minor);
    return no_breaking_change && available >= wanted;
}

} // namespace gfc::core
