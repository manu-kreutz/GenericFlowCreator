export module gfc.core:diagnostics;

import std;

export namespace gfc::core {

/// Severity of a diagnostic, declared in rank order: a later severity is more serious (LNG-016).
enum class Severity : std::uint8_t
{
    INFO,
    WARNING,
    ERROR,
};

/// @brief Names a severity.
/// @param[in] severity  the severity to name.
/// @return the lower-case name of @p severity ("info", "warning", "error").
[[nodiscard]] constexpr std::string_view toString(Severity severity) noexcept
{
    switch (severity) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
    {
    case Severity::INFO:
        return "info";
    case Severity::WARNING:
        return "warning";
    case Severity::ERROR:
        return "error";
    }
    std::unreachable();
}

/// Where a diagnostic refers to: a source document, a position inside it and optionally a column
/// inside a formula.
struct Location
{
    std::string source;                ///< File path or logical name of the document, e.g. "flow".
    std::string pointer;               ///< JSON pointer (RFC 6901) into the document; empty = whole document.
    std::optional<std::size_t> column; ///< 1-based column inside a formula, if the diagnostic refers to one.

    /// @brief Descends into an object member.
    /// @param[in] key  name of an object member or array index.
    /// @return this location extended by one JSON pointer segment (with `~` and `/` escaped).
    [[nodiscard]] Location child(std::string_view key) const
    {
        // RFC 6901, section 3: '~' is written as "~0" and '/' as "~1" inside a reference token.
        constexpr std::string_view ESCAPED_TILDE = "~0";
        constexpr std::string_view ESCAPED_SLASH = "~1";
        std::string escaped;
        escaped.reserve(key.size());
        for (const char character : key)
        {
            if (character == '~')
            {
                escaped += ESCAPED_TILDE;
            }
            else if (character == '/')
            {
                escaped += ESCAPED_SLASH;
            }
            else
            {
                escaped += character;
            }
        }
        return { .source = source, .pointer = std::format("{}/{}", pointer, escaped), .column = std::nullopt };
    }

    /// @brief Descends into an array element.
    /// @param[in] index  array index.
    /// @return this location extended by the array index @p index.
    [[nodiscard]] Location child(std::size_t index) const
    {
        return child(std::to_string(index));
    }

    /// @brief Points into the formula at this location.
    /// @param[in] formula_column  1-based column inside the formula at this location.
    /// @return this location with the column set.
    [[nodiscard]] Location at(std::size_t formula_column) const
    {
        return { .source = source, .pointer = pointer, .column = formula_column };
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Location &) const = default;
};

/// A located message produced while loading, editing or evaluating (LNG-006).
struct Diagnostic
{
    Severity severity{ Severity::ERROR }; ///< How serious the problem is.
    std::string message;                  ///< Human-readable description.
    Location location;                    ///< Where the problem is.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Diagnostic &) const = default;
};

/// A list of diagnostics.
using Diagnostics = std::vector<Diagnostic>;

/// @brief Creates an error diagnostic.
/// @param[in] location  where the error is.
/// @param[in] message   the description.
/// @return the diagnostic.
[[nodiscard]] Diagnostic error(Location location, std::string message)
{
    return { .severity = Severity::ERROR, .message = std::move(message), .location = std::move(location) };
}

/// @brief Creates a warning diagnostic.
/// @param[in] location  where the problem is.
/// @param[in] message   the description.
/// @return the diagnostic.
[[nodiscard]] Diagnostic warning(Location location, std::string message)
{
    return { .severity = Severity::WARNING, .message = std::move(message), .location = std::move(location) };
}

/// @brief Checks a list of diagnostics for errors.
/// @param[in] diagnostics  the diagnostics to check.
/// @return true if @p diagnostics contains at least one error.
[[nodiscard]] bool hasErrors(const Diagnostics & diagnostics) noexcept
{
    return std::ranges::any_of(diagnostics,
                               [](const Diagnostic & diagnostic)
                               {
                                   return diagnostic.severity == Severity::ERROR;
                               });
}

/// @brief Formats a diagnostic as `source:pointer:column: severity: message` (empty parts are left out).
/// @param[in] diagnostic  the diagnostic to format.
/// @return the formatted line.
[[nodiscard]] std::string format(const Diagnostic & diagnostic)
{
    std::string where = diagnostic.location.source;
    if (!diagnostic.location.pointer.empty())
    {
        where += where.empty() ? diagnostic.location.pointer : ":" + diagnostic.location.pointer;
    }
    if (diagnostic.location.column.has_value())
    {
        where += std::format(":{}", *diagnostic.location.column);
    }
    if (where.empty())
    {
        return std::format("{}: {}", toString(diagnostic.severity), diagnostic.message);
    }
    return std::format("{}: {}: {}", where, toString(diagnostic.severity), diagnostic.message);
}

} // namespace gfc::core
