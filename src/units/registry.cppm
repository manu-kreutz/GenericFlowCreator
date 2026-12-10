module;

#include "gfc/contracts.hpp"

export module gfc.units:registry;

import std;
import gfc.core;
import :catalogue;
import :dimension;

export namespace gfc::units {

/// Identifies a quantity kind inside a `Registry`.
using KindId = core::StrongType<std::uint16_t, struct KindIdTag>;

/// A quantity kind: a physical meaning with a dimension. Kinds with equal dimensions (power and
/// apparent power) are still distinct and cannot be added or compared.
struct Kind
{
    std::string name;    ///< Name used in definition files, e.g. "apparent_power".
    Dimension dimension; ///< Dimension of the kind.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Kind &) const = default;
};

/// A unit of a kind.
struct Unit
{
    std::string symbol; ///< Unique symbol, e.g. "kVA".
    KindId kind;        ///< The kind the unit belongs to.
    double factor{};    ///< value_in_coherent_SI = value_in_unit * factor.
    bool display{};     ///< Whether results may be shown in this unit.

    /// @brief Compares all members.
    ///
    /// The factors are compared exactly on purpose: the same definition always yields the same factor,
    /// so any difference means a different unit (e.g. two libraries defining one symbol differently).
    /// @param[in] other  the unit to compare with.
    /// @return true if symbol, kind, factor and display flag are equal.
    [[nodiscard]] bool operator==(const Unit & other) const noexcept
    {
        return symbol == other.symbol && kind == other.kind && std::equal_to<>{}(factor, other.factor) && display == other.display;
    }
};

/// @brief Checks a unit symbol that a definition file wants to add.
/// @param[in] symbol  the proposed unit symbol.
/// @return true if @p symbol may be used as a unit symbol added by a definition file: an ASCII
///         identifier (letter or '_' first, then letters, digits, '_'), so it can appear in formulas.
[[nodiscard]] constexpr bool isValidUnitSymbol(std::string_view symbol) noexcept
{
    const auto is_letter = [](char character)
    {
        return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
    };
    const auto is_digit = [](char character)
    {
        return character >= '0' && character <= '9';
    };

    return !symbol.empty() && is_letter(symbol.front())
           && std::ranges::all_of(symbol,
                                  [&](char character)
                                  {
                                      return is_letter(character) || is_digit(character);
                                  });
}

/// The set of known quantity kinds and units (UNT-005), a regular value type.
///
/// `builtin()` creates it from the compile-time catalogue, whose dimensions and factors mp-units
/// verified. Definition files may add kinds (built from existing dimensions) and units; nothing can
/// change an existing entry.
class Registry
{
public:
    /// @brief Creates the registry of the built-in, mp-units verified catalogue.
    /// @return a registry with all kinds and units of the built-in catalogue.
    [[nodiscard]] static Registry builtin()
    {
        Registry registry;
        for (const KindDefinition & kind : catalogue::KINDS)
        {
            registry._kinds.push_back({ .name = std::string{ kind.name }, .dimension = kind.dimension });
        }
        for (const UnitDefinition & unit : catalogue::UNITS)
        {
            const std::optional<KindId> kind = registry.findKind(unit.kind);
            GFC_ASSERT(kind.has_value());
            registry._units.push_back(
                { .symbol = std::string{ unit.symbol }, .kind = *kind, .factor = unit.factor, .display = unit.display });
        }
        return registry;
    }

    /// @brief Looks up a kind by name.
    /// @param[in] name  the kind name, e.g. "power".
    /// @return the kind called @p name, if it exists.
    [[nodiscard]] std::optional<KindId> findKind(std::string_view name) const noexcept
    {
        const auto found = std::ranges::find(_kinds, name, &Kind::name);
        if (found == _kinds.end())
        {
            return std::nullopt;
        }
        return KindId{ static_cast<std::uint16_t>(std::distance(_kinds.begin(), found)) };
    }

    /// @brief Looks up a kind by dimension.
    /// @param[in] dimension  the dimension to search for.
    /// @return the first kind with dimension @p dimension, if any (used to display unnamed results).
    [[nodiscard]] std::optional<KindId> findKindByDimension(const Dimension & dimension) const noexcept
    {
        const auto found = std::ranges::find(_kinds, dimension, &Kind::dimension);
        if (found == _kinds.end())
        {
            return std::nullopt;
        }
        return KindId{ static_cast<std::uint16_t>(std::distance(_kinds.begin(), found)) };
    }

    /// @brief Checks whether a kind id belongs to this registry.
    /// @param[in] id  the kind id to check.
    /// @return true if @p id identifies a kind of this registry.
    [[nodiscard]] bool contains(KindId id) const noexcept
    {
        return id.get() < _kinds.size();
    }

    /// @brief Gives access to a kind.
    /// @param[in] id  a kind of this registry.
    /// @pre `contains(id)`
    /// @return the kind.
    [[nodiscard]] const Kind & kind(KindId id) const GFC_PRE(contains(id))
    {
        return _kinds.at(id.get());
    }

    /// @brief Looks up a unit.
    /// @param[in] symbol  the unit symbol, e.g. "kW".
    /// @return the unit with symbol @p symbol, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Unit> findUnit(std::string_view symbol) const
    {
        return core::findFirst(_units, symbol, &Unit::symbol);
    }

    /// @brief Lists the known kinds, indexed by `KindId`.
    /// @return all kinds.
    [[nodiscard]] std::span<const Kind> kinds() const noexcept
    {
        return _kinds;
    }

    /// @brief Lists the known units.
    /// @return all units.
    [[nodiscard]] std::span<const Unit> units() const noexcept
    {
        return _units;
    }

    /// @brief Adds a kind. Adding an existing kind with the same dimension is allowed and returns it.
    /// @param[in] name       kind name, an identifier.
    /// @param[in] dimension  its dimension.
    /// @return the id of the kind, or a description why it cannot be added.
    [[nodiscard]] std::expected<KindId, std::string> addKind(const std::string & name, const Dimension & dimension)
    {
        if (!isValidUnitSymbol(name))
        {
            return std::unexpected{ std::format("'{}' is not a valid kind name", name) };
        }
        if (const std::optional<KindId> existing = findKind(name))
        {
            if (kind(*existing).dimension != dimension)
            {
                return std::unexpected{
                    std::format("kind '{}' already exists with dimension {}", name, toString(kind(*existing).dimension))
                };
            }
            return *existing;
        }
        if (_kinds.size() >= std::numeric_limits<std::uint16_t>::max()) // GCOVR_EXCL_BR_LINE: would need 65535 kinds in a test
        {
            return std::unexpected{ std::string{ "too many kinds" } }; // GCOVR_EXCL_LINE: would need 65535 kinds in a test
        }
        _kinds.push_back({ .name = name, .dimension = dimension });
        return KindId{ static_cast<std::uint16_t>(_kinds.size() - 1) };
    }

    /// @brief Adds a unit. Adding an identical existing unit is allowed.
    /// @param[in] unit  the unit; its kind must belong to this registry.
    /// @return nothing, or a description why it cannot be added.
    [[nodiscard]] std::expected<void, std::string> addUnit(const Unit & unit)
    {
        if (!isValidUnitSymbol(unit.symbol))
        {
            return std::unexpected{ std::format("'{}' is not a valid unit symbol", unit.symbol) };
        }
        if (!contains(unit.kind))
        {
            return std::unexpected{ std::format("unit '{}' refers to an unknown kind", unit.symbol) };
        }
        if (!std::isfinite(unit.factor) || unit.factor <= 0.0)
        {
            return std::unexpected{ std::format("unit '{}' needs a finite, positive factor", unit.symbol) };
        }
        if (const auto existing = findUnit(unit.symbol))
        {
            if (*existing != unit)
            {
                return std::unexpected{ std::format("unit '{}' already exists with a different definition", unit.symbol) };
            }
            return {};
        }
        _units.push_back(unit);
        return {};
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Registry &) const = default;

private:
    std::vector<Kind> _kinds; ///< All kinds; a KindId is an index into this vector.
    std::vector<Unit> _units; ///< All units.
};

} // namespace gfc::units
