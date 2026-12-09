export module gfc.expr:types;

import std;
import gfc.core;
import gfc.units;

export namespace gfc::expr {

/// @brief Tells whether an element of a boolean value is true.
///
/// Booleans are stored as 1.0 (true) and 0.0 (false); the threshold in between keeps the test exact.
/// @param[in] element  an element of a boolean value.
/// @return true if @p element represents true.
[[nodiscard]] constexpr bool isTrue(double element) noexcept
{
    constexpr double TRUE_THRESHOLD = 0.5;
    return element > TRUE_THRESHOLD;
}

/// Whether a value is a physical quantity or a truth value.
enum class Category : std::uint8_t
{
    QUANTITY,
    BOOLEAN,
};

/// The static type of a formula or symbol.
///
/// A quantity has a dimension and optionally a named kind. A value can be a scalar or a vector over
/// an index set (e.g. one power per phase L1/L2/L3); operations work element-wise and broadcast
/// scalars.
struct Type
{
    Category category{ Category::QUANTITY }; ///< Quantity or boolean.
    units::Dimension dimension;              ///< Dimension (dimensionless for booleans).
    std::optional<units::KindId> kind;       ///< Named kind, empty for unnamed quantities and booleans.
    std::optional<std::string> index_set;    ///< Index set name for vectors, empty for scalars.
    std::size_t size{ 1 };                   ///< Number of elements (size of the index set, 1 for scalars).

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Type &) const = default;
};

/// @brief Creates the type of a scalar quantity.
/// @param[in] registry  the registry @p kind belongs to (provides its dimension).
/// @param[in] kind      the quantity kind.
/// @return a scalar quantity type of @p kind.
[[nodiscard]] Type quantityType(const units::Registry & registry, units::KindId kind)
{
    return {
        .category = Category::QUANTITY,
        .dimension = registry.kind(kind).dimension,
        .kind = kind,
        .index_set = std::nullopt,
        .size = 1,
    };
}

/// @brief Creates the type of a scalar boolean.
/// @return the scalar boolean type.
[[nodiscard]] Type booleanType()
{
    return { .category = Category::BOOLEAN, .dimension = {}, .kind = std::nullopt, .index_set = std::nullopt, .size = 1 };
}

/// A name a formula can refer to.
struct Symbol
{
    Type type;                             ///< Type of the symbol (of one pin for pin groups).
    std::optional<std::size_t> group_size; ///< Number of pins if the symbol is a pin group field ("pin[*].field").

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Symbol &) const = default;
};

/// Everything a formula may refer to while it is checked: symbols by scope key (see `keyOf`) and
/// index sets by name.
struct Scope
{
    std::map<std::string, Symbol, std::less<>> symbols;                      ///< Symbols by key.
    std::map<std::string, std::vector<std::string>, std::less<>> index_sets; ///< Labels of each index set.
};

/// A runtime value: one SI value per element (booleans are 0 or 1).
struct Value
{
    std::vector<double> elements; ///< The elements; one for scalars.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Value &) const = default;
};

/// @brief Checks whether a value of one type may be used where another type is expected.
/// @param[in] from  the type of the value.
/// @param[in] to    the expected type.
/// @return true if a value of type @p from can be stored where @p to is expected: same category and
///         dimension, the kind of @p from is unnamed or equal, and the shape is equal or @p from is a
///         scalar (broadcast).
[[nodiscard]] bool isAssignable(const Type & from, const Type & to) noexcept
{
    if (from.category != to.category || from.dimension != to.dimension)
    {
        return false;
    }
    if (from.kind.has_value() && from.kind != to.kind)
    {
        return false;
    }
    return !from.index_set.has_value() || from.index_set == to.index_set;
}

/// @brief Describes a type for diagnostics, e.g. "power[phases]" or "unnamed m^2*kg*s^-3".
/// @param[in] type      the type.
/// @param[in] registry  the known kinds.
/// @return the description.
[[nodiscard]] std::string describe(const Type & type, const units::Registry & registry)
{
    std::string text;
    if (type.category == Category::BOOLEAN)
    {
        text = "boolean";
    }
    else if (type.kind.has_value() && registry.contains(*type.kind))
    {
        text = registry.kind(*type.kind).name;
    }
    else
    {
        text = std::format("unnamed {}", units::toString(type.dimension));
    }
    if (type.index_set.has_value())
    {
        text += std::format("[{}]", *type.index_set);
    }
    return text;
}

} // namespace gfc::expr
