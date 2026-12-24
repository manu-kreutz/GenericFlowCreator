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
    ///
    /// The values are compared exactly on purpose: this tells whether a parameter was changed, not whether two
    /// results are the same up to rounding.
    /// @param[in] other  the quantity to compare with.
    /// @return true if value, dimension and kind are equal.
    [[nodiscard]] bool operator==(const Quantity & other) const noexcept
    {
        return std::equal_to<>{}(value, other.value) && dimension == other.dimension && kind == other.kind;
    }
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

namespace detail {

/// How a unit symbol combines with the unit expression before it.
enum class Combination : std::uint8_t
{
    MULTIPLY, ///< `*`, or the first symbol.
    DIVIDE,   ///< `/`.
};

/// @brief Creates a parse error result.
/// @param[in] message  what is wrong.
/// @param[in] column   1-based column of the problem.
/// @return the error, ready to be returned as an unexpected result.
[[nodiscard]] std::unexpected<ParseError> parseError(std::string message, std::size_t column)
{
    return std::unexpected{ ParseError{ .message = std::move(message), .column = column } };
}

/// A factor u^p of a unit expression.
struct Factor
{
    Unit unit;                   ///< The unit u.
    int power{};                 ///< The power p, negated for a division.
    std::size_t symbol_column{}; ///< Where the unit symbol starts (for errors).
};

/// Reads a unit expression from left to right: one factor (symbol and optional power) per step.
class UnitParser
{
public:
    /// @brief Starts reading a unit expression.
    /// @param[in] text  the unit expression.
    explicit UnitParser(std::string_view text) :
        _text{ text }
    {}

    /// @brief Reads the whole expression.
    /// @param[in] registry  the known units.
    /// @return the factor, dimension and (for a single symbol) kind, or the parse error.
    [[nodiscard]] std::expected<UnitExpression, ParseError> parse(const Registry & registry)
    {
        Combination combination = Combination::MULTIPLY;
        while (true)
        {
            const auto factor = readFactor(registry, combination);
            if (!factor.has_value())
            {
                return std::unexpected{ factor.error() };
            }
            skipSpaces();
            if (rest().empty())
            {
                return finish();
            }
            const auto next = readCombination();
            if (!next.has_value())
            {
                return std::unexpected{ next.error() };
            }
            combination = *next;
        }
    }

private:
    /// @brief The text not read yet.
    /// @return the rest of the expression.
    [[nodiscard]] std::string_view rest() const noexcept
    {
        return std::string_view{ _text }.substr(_position);
    }

    /// @brief The column of the next character.
    /// @return the 1-based column.
    [[nodiscard]] std::size_t column() const noexcept
    {
        return _position + 1;
    }

    /// @brief Skips spaces and tabs.
    void skipSpaces()
    {
        _position += core::prefixLength(rest(), isSpace);
    }

    /// @brief Reads one factor: a unit symbol, optionally raised to an integer power, and combines it into
    /// the result.
    /// @param[in] registry     the known units.
    /// @param[in] combination  whether the factor multiplies or divides.
    /// @return nothing, or the parse error.
    [[nodiscard]] std::expected<void, ParseError> readFactor(const Registry & registry, Combination combination)
    {
        skipSpaces();
        const std::size_t symbol_column = column();
        const auto unit = readUnit(registry);
        if (!unit.has_value())
        {
            return std::unexpected{ unit.error() };
        }
        const auto power = readPower();
        if (!power.has_value())
        {
            return std::unexpected{ power.error() };
        }
        if (!isSupportedExponent(*power)) // checked first: the smallest int has no negative
        {
            return parseError("dimension exponent out of range", symbol_column);
        }
        const int signed_power = combination == Combination::DIVIDE ? -*power : *power;
        const Factor factor{ .unit = *unit, .power = signed_power, .symbol_column = symbol_column };
        return include(registry, factor);
    }

    /// @brief Reads a unit symbol.
    /// @param[in] registry  the known units.
    /// @return the unit, or the parse error.
    [[nodiscard]] std::expected<Unit, ParseError> readUnit(const Registry & registry)
    {
        const auto is_symbol_character = [](char character)
        {
            return !isSpace(character) && !isUnitOperator(character);
        };
        const std::size_t symbol_column = column();
        const std::string_view symbol = rest().substr(0, core::prefixLength(rest(), is_symbol_character));
        _position += symbol.size();
        if (symbol.empty())
        {
            return parseError("unit symbol expected", symbol_column);
        }
        const auto unit = registry.findUnit(symbol);
        if (!unit.has_value())
        {
            return parseError(std::format("unknown unit '{}'", symbol), symbol_column);
        }
        ++_symbol_count;
        return *unit;
    }

    /// @brief Reads an optional power `^n` after a unit symbol.
    /// @return the power (1 if there is none), or the parse error.
    [[nodiscard]] std::expected<int, ParseError> readPower()
    {
        skipSpaces();
        if (!rest().starts_with('^'))
        {
            return 1;
        }
        ++_position;
        skipSpaces();
        const auto exponent = core::parseNumber<int>(rest());
        if (!exponent.has_value() || exponent->value == 0)
        {
            return parseError("non-zero integer exponent expected", column());
        }
        _position += exponent->length;
        _raised = true;
        return exponent->value;
    }

    /// @brief Combines a factor u^p into the result.
    /// @param[in] registry  the known units.
    /// @param[in] factor    the unit u with its power p.
    /// @return nothing, or the error if an exponent of the dimension leaves the supported range.
    [[nodiscard]] std::expected<void, ParseError> include(const Registry & registry, const Factor & factor)
    {
        // An expression u₁^p₁ · u₂^p₂ · … has the dimension Σ pᵢ·dim(uᵢ) (as exponent vectors) and the factor
        // Π fᵢ^pᵢ to the coherent SI unit; a division contributes its power negated.
        const auto multiply_result = [this](const Dimension & powered)
        {
            return _result.dimension.multipliedBy(powered);
        };
        const Dimension & unit_dimension = registry.kind(factor.unit.kind).dimension;
        const std::optional<Dimension> combined = unit_dimension.raisedTo(factor.power).and_then(multiply_result);
        if (!combined.has_value())
        {
            return parseError("dimension exponent out of range", factor.symbol_column);
        }
        _result.dimension = *combined;
        _result.factor *= std::pow(factor.unit.factor, factor.power);
        _result.kind = factor.unit.kind;
        return {};
    }

    /// @brief Reads the operator between two factors.
    /// @return how the next factor combines, or the parse error.
    [[nodiscard]] std::expected<Combination, ParseError> readCombination()
    {
        if (rest().starts_with('*'))
        {
            ++_position;
            return Combination::MULTIPLY;
        }
        if (rest().starts_with('/'))
        {
            ++_position;
            return Combination::DIVIDE;
        }
        return parseError("'*' or '/' expected", column());
    }

    /// @brief Completes the result after the last factor.
    /// @return the unit expression, or the error if its factor is not finite and positive.
    [[nodiscard]] std::expected<UnitExpression, ParseError> finish()
    {
        // Only a single symbol without a power names a kind; "kW^2" or "V*A" are unnamed quantities.
        if (_symbol_count != 1 || _raised)
        {
            _result.kind.reset();
        }
        if (!std::isfinite(_result.factor) || _result.factor <= 0.0)
        {
            constexpr std::size_t WHOLE_EXPRESSION = 1;
            return parseError("unit factor out of range", WHOLE_EXPRESSION);
        }
        return _result;
    }

    std::string _text;           ///< The unit expression.
    std::size_t _position{};     ///< Index of the next character to read.
    UnitExpression _result;      ///< The expression read so far.
    std::size_t _symbol_count{}; ///< Number of unit symbols read so far.
    bool _raised{};              ///< Whether a symbol had a power.
};

} // namespace detail

/// @brief Parses a unit expression: unit symbols joined by `*` and `/`, each optionally raised to an integer
/// power with `^` (e.g. "kW", "ohm/m", "kg*m/s^2"). Every symbol must be known to @p registry.
/// @param[in] text      the unit expression.
/// @param[in] registry  the known units.
/// @return the factor, dimension and (for a single symbol) kind, or the parse error.
[[nodiscard]] std::expected<UnitExpression, ParseError> parseUnit(std::string_view text, const Registry & registry)
{
    detail::UnitParser parser{ text };
    return parser.parse(registry);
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
        const std::size_t number_column = leading_spaces + 1;
        return detail::parseError("number expected", number_column);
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
        // The unit parser counts columns from the start of the unit text.
        unit.error().column += unit_start;
        return std::unexpected{ std::move(unit.error()) };
    }
    // value in the coherent SI unit = number · factor of the unit
    const double value = number * unit->factor;
    if (!std::isfinite(value))
    {
        constexpr std::size_t WHOLE_TEXT = 1;
        return detail::parseError("value out of range", WHOLE_TEXT);
    }
    return Quantity{ .value = value, .dimension = unit->dimension, .kind = unit->kind };
}

namespace detail {

/// @brief Chooses the display unit for a value: the largest display unit of the kind that is not larger
/// than the value (e.g. kW for 52 300 W), or the smallest one if all are larger.
/// @param[in] magnitude  the absolute value in the coherent SI unit, > 0.
/// @param[in] kind       the kind, or none for a value without a kind.
/// @param[in] registry   the known units.
/// @return the display unit, or std::nullopt if the kind has none.
[[nodiscard]] core::OptionalRef<Unit> displayUnit(double magnitude, std::optional<KindId> kind, const Registry & registry)
{
    const auto is_candidate = [&](const Unit & unit)
    {
        return unit.kind == kind && unit.display;
    };
    const auto fits = [&](const Unit & unit)
    {
        return magnitude >= unit.factor;
    };
    auto candidates = registry.units() | std::views::filter(is_candidate);
    auto fitting = candidates | std::views::filter(fits);
    const auto extreme = [](auto && units, auto compare) -> core::OptionalRef<Unit>
    {
        const auto found = std::ranges::max_element(units, compare, &Unit::factor);
        if (found == std::ranges::end(units))
        {
            return std::nullopt;
        }
        return *found;
    };
    const auto smallest_candidate = [&]
    {
        return extreme(candidates, std::ranges::greater{});
    };
    return extreme(fitting, std::ranges::less{}).or_else(smallest_candidate);
}

} // namespace detail

/// @brief Formats an SI value in the most readable display unit of its kind, e.g. "52.3 kVA" or "230 V".
/// Unnamed values use the first kind with the same dimension; if there is none, SI base units.
/// @param[in] value      value in the coherent SI unit.
/// @param[in] dimension  its dimension.
/// @param[in] kind       its kind, if named.
/// @param[in] registry   the known units.
/// @return the formatted value with SIGNIFICANT_DIGITS significant digits.
[[nodiscard]] std::string formatValue(double value, const Dimension & dimension, std::optional<KindId> kind, const Registry & registry)
{
    constexpr int SIGNIFICANT_DIGITS = 4;
    constexpr std::string_view DIMENSIONLESS_SYMBOL = "1";
    if (!kind.has_value())
    {
        kind = registry.findKindByDimension(dimension);
    }
    // Zero is shown in the unit with factor closest to 1 (e.g. "0 W", not "0 mW").
    const double magnitude = std::islessgreater(value, 0.0) ? std::abs(value) : 1.0;
    const core::OptionalRef<Unit> unit = detail::displayUnit(magnitude, kind, registry);
    if (!unit.has_value())
    {
        if (dimension.isDimensionless())
        {
            return std::format("{:.{}g}", value, SIGNIFICANT_DIGITS);
        }
        return std::format("{:.{}g} {}", value, SIGNIFICANT_DIGITS, toString(dimension));
    }
    // value in the display unit = SI value / factor of the display unit
    const double shown = value / unit->factor;
    if (unit->symbol == DIMENSIONLESS_SYMBOL)
    {
        return std::format("{:.{}g}", shown, SIGNIFICANT_DIGITS);
    }
    return std::format("{:.{}g} {}", shown, SIGNIFICANT_DIGITS, unit->symbol);
}

/// @brief Names the coherent SI unit in which values are stored, e.g. "W" for a power.
/// Unnamed values use the first kind with the same dimension, as in `formatValue`.
/// @param[in] dimension  the dimension of the value.
/// @param[in] kind       its kind, if named.
/// @param[in] registry   the known units.
/// @return the unit of the kind with factor 1; if there is none, the SI base units, e.g. "m*s^-1".
[[nodiscard]] std::string coherentUnit(const Dimension & dimension, std::optional<KindId> kind, const Registry & registry)
{
    static constexpr double COHERENT_FACTOR = 1.0;
    if (!kind.has_value())
    {
        kind = registry.findKindByDimension(dimension);
    }
    const auto is_coherent = [&kind](const Unit & unit)
    {
        return unit.kind == kind && std::equal_to<>{}(unit.factor, COHERENT_FACTOR);
    };
    const auto unit = core::findFirstIf(registry.units(), is_coherent);
    return unit.has_value() ? unit->symbol : toString(dimension);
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
