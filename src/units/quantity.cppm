export module gfc.units:quantity;

import std;
import gfc.core;
import :dimension;
import :registry;

export namespace gfc::units {

/// A physical value whose kind is only known at runtime (values from definition files and formulas).
///
/// The value is always stored in the coherent SI unit of its dimension. `kind` is empty for results of
/// multiplications and divisions ("unnamed" quantities); those are compatible with any kind of the
/// same dimension. Arithmetic is checked in `gfc.expr`, conversions use the factors of the registry,
/// which mp-units computed (UNT-004).
struct Quantity
{
    double value{};             ///< Value in the coherent SI unit.
    Dimension dimension;        ///< Dimension of the value.
    std::optional<KindId> kind; ///< Named kind, or empty for an unnamed quantity.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Quantity &) const = default;
};

/// A failed parse of a unit or quantity text.
struct ParseError
{
    std::string message;  ///< What is wrong.
    std::size_t column{}; ///< 1-based column of the problem in the parsed text.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const ParseError &) const = default;
};

/// The result of parsing a unit expression such as "kW", "ohm/m" or "m/s^2".
struct UnitExpression
{
    double factor{ 1.0 };       ///< Factor to the coherent SI unit.
    Dimension dimension;        ///< Dimension of the unit.
    std::optional<KindId> kind; ///< Kind, if the expression is a single unit symbol.
};

namespace detail {

/// @brief Tells whether a character is a space inside quantities and unit expressions.
/// @param[in] character  the character.
/// @return true for space and tab.
[[nodiscard]] constexpr bool isSpace(char character) noexcept
{
    return character == ' ' || character == '\t';
}

/// @brief Tells whether a character joins unit symbols.
/// @param[in] character  the character.
/// @return true for '*', '/' and '^'.
[[nodiscard]] constexpr bool isUnitOperator(char character) noexcept
{
    return character == '*' || character == '/' || character == '^';
}

} // namespace detail

/// @brief Parses a unit expression: unit symbols joined by `*` and `/`, each optionally raised to an integer
/// power with `^` (e.g. "kW", "ohm/m", "kg*m/s^2"). Every symbol must be known to @p registry.
/// @param[in] text      the unit expression.
/// @param[in] registry  the known units.
/// @return the factor, dimension and (for a single symbol) kind, or the parse error.
[[nodiscard]] std::expected<UnitExpression, ParseError> parseUnit(std::string_view text, const Registry & registry)
{
    UnitExpression result;
    std::string_view rest = text;
    std::size_t symbol_count = 0;
    bool divide = false;
    bool raised = false;

    const auto skip_spaces = [&]
    {
        rest.remove_prefix(core::prefixLength(rest, detail::isSpace));
    };
    const auto column = [&]
    {
        return text.size() - rest.size() + 1;
    };
    const auto is_symbol_character = [](char character)
    {
        return !detail::isSpace(character) && !detail::isUnitOperator(character);
    };

    while (true)
    {
        skip_spaces();
        const std::size_t symbol_column = column();
        const std::string_view symbol = rest.substr(0, core::prefixLength(rest, is_symbol_character));
        rest.remove_prefix(symbol.size());
        if (symbol.empty())
        {
            return std::unexpected{ ParseError{ .message = "unit symbol expected", .column = symbol_column } };
        }
        const auto unit = registry.findUnit(symbol);
        if (!unit.has_value())
        {
            return std::unexpected{ ParseError{ .message = std::format("unknown unit '{}'", symbol), .column = symbol_column } };
        }

        int power = 1;
        skip_spaces();
        if (rest.starts_with('^'))
        {
            rest.remove_prefix(1);
            skip_spaces();
            const auto exponent = core::parseNumber<int>(rest);
            if (!exponent.has_value() || exponent->value == 0)
            {
                return std::unexpected{ ParseError{ .message = "non-zero integer exponent expected", .column = column() } };
            }
            power = exponent->value;
            rest.remove_prefix(exponent->length);
            raised = true;
        }

        const int signed_power = divide ? -power : power;
        const std::optional<Dimension> combined = registry.kind(unit->kind)
                                                      .dimension.raisedTo(signed_power)
                                                      .and_then(
                                                          [&](const Dimension & powered)
                                                          {
                                                              return result.dimension.multipliedBy(powered);
                                                          });
        if (!combined.has_value())
        {
            return std::unexpected{ ParseError{ .message = "dimension exponent out of range", .column = symbol_column } };
        }
        result.dimension = *combined;
        result.factor *= std::pow(unit->factor, signed_power);
        result.kind = unit->kind;
        ++symbol_count;

        skip_spaces();
        if (rest.empty())
        {
            break;
        }
        if (!rest.starts_with('*') && !rest.starts_with('/'))
        {
            return std::unexpected{ ParseError{ .message = "'*' or '/' expected", .column = column() } };
        }
        divide = rest.starts_with('/');
        rest.remove_prefix(1);
    }

    if (symbol_count != 1 || raised)
    {
        result.kind.reset();
    }
    if (!std::isfinite(result.factor) || result.factor <= 0.0)
    {
        return std::unexpected{ ParseError{ .message = "unit factor out of range", .column = 1 } };
    }
    return result;
}

/// @brief Parses a quantity such as "2.5 kW", "230 V", "16 mm2", "3 m/s^2" or "0.95" (dimensionless).
/// A single unit symbol gives the quantity the unit's kind; compound units give an unnamed quantity.
/// @param[in] text      the quantity text: a number, optionally followed by a unit expression.
/// @param[in] registry  the known units.
/// @return the quantity in coherent SI units, or the parse error.
[[nodiscard]] std::expected<Quantity, ParseError> parseQuantity(std::string_view text, const Registry & registry)
{
    const std::size_t leading_spaces = core::prefixLength(text, detail::isSpace);
    const auto parsed = core::parseNumber<double>(text.substr(leading_spaces));
    if (!parsed.has_value() || !std::isfinite(parsed->value))
    {
        return std::unexpected{ ParseError{ .message = "number expected", .column = leading_spaces + 1 } };
    }
    const double number = parsed->value;

    const std::size_t number_end = leading_spaces + parsed->length;
    const std::size_t unit_start = number_end + core::prefixLength(text.substr(number_end), detail::isSpace);
    std::string_view unit_text = text.substr(unit_start);
    unit_text.remove_suffix(core::suffixLength(unit_text, detail::isSpace));
    if (unit_text.empty())
    {
        return Quantity{ .value = number, .dimension = Dimension{}, .kind = std::nullopt };
    }

    auto unit = parseUnit(unit_text, registry);
    if (!unit.has_value())
    {
        unit.error().column += unit_start;
        return std::unexpected{ std::move(unit.error()) };
    }
    const double value = number * unit->factor;
    if (!std::isfinite(value))
    {
        return std::unexpected{ ParseError{ .message = "value out of range", .column = 1 } };
    }
    return Quantity{ .value = value, .dimension = unit->dimension, .kind = unit->kind };
}

/// @brief Formats an SI value in the most readable display unit of its kind, e.g. "52.3 kVA" or "230 V".
/// Unnamed values use the first kind with the same dimension; if there is none, SI base units.
/// @param[in] value      value in the coherent SI unit.
/// @param[in] dimension  its dimension.
/// @param[in] kind       its kind, if named.
/// @param[in] registry   the known units.
/// @return the formatted value with 4 significant digits.
[[nodiscard]] std::string formatValue(double value, const Dimension & dimension, std::optional<KindId> kind, const Registry & registry)
{
    if (!kind.has_value())
    {
        kind = registry.findKindByDimension(dimension);
    }
    // Zero is shown in the unit with factor closest to 1 (e.g. "0 W", not "0 mW").
    const double magnitude = std::islessgreater(value, 0.0) ? std::abs(value) : 1.0;
    // The largest display unit not larger than the value; if every unit is larger, the smallest one.
    auto candidates = registry.units()
                      | std::views::filter(
                          [&](const Unit & unit)
                          {
                              return unit.kind == kind && unit.display;
                          });
    auto fitting = candidates
                   | std::views::filter(
                       [&](const Unit & unit)
                       {
                           return magnitude >= unit.factor;
                       });
    const auto extreme = [](auto && units, auto compare) -> core::OptionalRef<Unit>
    {
        const auto found = std::ranges::max_element(units, compare, &Unit::factor);
        if (found == std::ranges::end(units))
        {
            return std::nullopt;
        }
        return *found;
    };
    const core::OptionalRef<Unit> best = extreme(fitting, std::ranges::less{})
                                             .or_else(
                                                 [&]
                                                 {
                                                     return extreme(candidates, std::ranges::greater{});
                                                 });
    if (!best.has_value())
    {
        return dimension.isDimensionless() ? std::format("{:.4g}", value) : std::format("{:.4g} {}", value, toString(dimension));
    }
    if (best->symbol == "1")
    {
        return std::format("{:.4g}", value / best->factor);
    }
    return std::format("{:.4g} {}", value / best->factor, best->symbol);
}

/// @brief Formats a quantity, see `formatValue`.
/// @param[in] quantity  the quantity.
/// @param[in] registry  the known units.
/// @return the formatted quantity.
[[nodiscard]] std::string formatQuantity(const Quantity & quantity, const Registry & registry)
{
    return formatValue(quantity.value, quantity.dimension, quantity.kind, registry);
}

} // namespace gfc::units
