export module gfc.units:dimension;

import std;

export namespace gfc::units {

/// The seven SI base dimensions (ISO 80000-1), in the order of the SI base units m, kg, s, A, K, mol, cd.
enum class BaseDimension : std::uint8_t
{
    LENGTH,
    MASS,
    TIME,
    ELECTRIC_CURRENT,
    TEMPERATURE,
    AMOUNT_OF_SUBSTANCE,
    LUMINOUS_INTENSITY,
};

/// Number of SI base dimensions: one more than the last enumerator.
inline constexpr std::size_t BASE_DIMENSION_COUNT = std::to_underlying(BaseDimension::LUMINOUS_INTENSITY) + 1;

/// Largest absolute exponent a dimension may have; keeps results of user formulas bounded.
inline constexpr int MAX_EXPONENT = 32;

/// @brief Checks an exponent against the supported range.
/// @param[in] exponent  the exponent.
/// @return true if |@p exponent| ≤ MAX_EXPONENT.
[[nodiscard]] constexpr bool isSupportedExponent(int exponent) noexcept
{
    return exponent >= -MAX_EXPONENT && exponent <= MAX_EXPONENT;
}

/// @brief Functions that compute a result exponent from the exponents of two dimensions.
/// @tparam Operation  the function type.
template<typename Operation>
concept ExponentOperation =
    std::regular_invocable<const Operation &, int, int> && std::same_as<std::invoke_result_t<const Operation &, int, int>, int>;

/// Exponents of the SI base dimensions, e.g. voltage = L²·M·T⁻³·I⁻¹.
///
/// The runtime counterpart of an mp-units dimension. Every dimension of the built-in catalogue is
/// verified against mp-units at compile time (see `:catalogue`). Operations that could leave the
/// supported exponent range return `std::nullopt` instead of overflowing, because their operands may
/// come from user formulas.
class Dimension
{
public:
    /// Exponent array type, indexed by `BaseDimension`.
    using Exponents = std::array<std::int8_t, BASE_DIMENSION_COUNT>;

    /// The dimension of a dimensionless quantity (all exponents 0).
    constexpr Dimension() noexcept = default;

    /// @brief Creates a dimension from its exponents.
    /// @param[in] exponents  exponent of every base dimension.
    /// @pre every exponent is within ±MAX_EXPONENT; not checked, because GCC cannot evaluate contracts of
    ///      constexpr functions imported from a module (D-16).
    constexpr explicit Dimension(const Exponents & exponents) noexcept :
        _exponents{ exponents }
    {}

    /// @brief Creates the dimension of one SI base dimension.
    /// @param[in] base  a base dimension.
    /// @return the dimension consisting of @p base with exponent 1.
    [[nodiscard]] static constexpr Dimension of(BaseDimension base) noexcept
    {
        Exponents exponents{};
        exponents.at(std::to_underlying(base)) = 1;
        return Dimension{ exponents };
    }

    /// @brief Reads the exponent of one base dimension.
    /// @param[in] base  the base dimension.
    /// @return the exponent of @p base.
    [[nodiscard]] constexpr int exponent(BaseDimension base) const noexcept
    {
        return _exponents.at(std::to_underlying(base));
    }

    /// @brief Gives access to all exponents.
    /// @return all exponents.
    [[nodiscard]] constexpr const Exponents & exponents() const noexcept
    {
        return _exponents;
    }

    /// @brief Checks whether the dimension is dimensionless.
    /// @return true if all exponents are 0.
    [[nodiscard]] constexpr bool isDimensionless() const noexcept
    {
        return std::ranges::all_of(_exponents,
                                   [](std::int8_t exponent)
                                   {
                                       return exponent == 0;
                                   });
    }

    /// @brief Multiplies two dimensions (adds their exponents).
    /// @param[in] other  the second factor.
    /// @return the product of both dimensions, or `std::nullopt` if an exponent leaves the supported range.
    [[nodiscard]] constexpr std::optional<Dimension> multipliedBy(const Dimension & other) const noexcept
    {
        return combine(other,
                       [](int lhs, int rhs)
                       {
                           return lhs + rhs;
                       });
    }

    /// @brief Divides two dimensions (subtracts their exponents).
    /// @param[in] other  the divisor.
    /// @return the quotient of both dimensions, or `std::nullopt` if an exponent leaves the supported range.
    [[nodiscard]] constexpr std::optional<Dimension> dividedBy(const Dimension & other) const noexcept
    {
        return combine(other,
                       [](int lhs, int rhs)
                       {
                           return lhs - rhs;
                       });
    }

    /// @brief Raises the dimension to an integer power (multiplies all exponents).
    /// @param[in] power  integer exponent.
    /// @return this dimension raised to @p power, or `std::nullopt` if an exponent leaves the supported range.
    [[nodiscard]] constexpr std::optional<Dimension> raisedTo(int power) const noexcept
    {
        if (!isSupportedExponent(power))
        {
            return std::nullopt;
        }
        return combine(Dimension{},
                       [power](int lhs, int /*unused*/)
                       {
                           return lhs * power;
                       });
    }

    /// @brief Takes a root of the dimension (divides all exponents).
    /// @param[in] degree  root degree, > 0.
    /// @return the @p degree-th root, or `std::nullopt` if an exponent is not divisible by @p degree.
    [[nodiscard]] constexpr std::optional<Dimension> root(int degree) const noexcept
    {
        if (degree <= 0
            || std::ranges::any_of(_exponents,
                                   [degree](std::int8_t exponent)
                                   {
                                       return exponent % degree != 0;
                                   }))
        {
            return std::nullopt;
        }
        // Dividing exponents that are divisible by a positive degree cannot leave the range.
        Exponents rooted{};
        std::ranges::transform(_exponents,
                               rooted.begin(),
                               [degree](std::int8_t exponent)
                               {
                                   return static_cast<std::int8_t>(exponent / degree);
                               });
        return Dimension{ rooted };
    }

    /// @brief Compares all exponents.
    /// @return true if both dimensions are equal.
    [[nodiscard]] constexpr bool operator==(const Dimension &) const = default;

private:
    /// @brief Combines the exponents of two dimensions pairwise.
    /// @tparam Operation  a function int(int own, int other).
    /// @param[in] other      the second dimension.
    /// @param[in] operation  computes a result exponent from a pair of exponents.
    /// @return the combined dimension, or std::nullopt if an exponent leaves ±MAX_EXPONENT.
    template<ExponentOperation Operation>
    [[nodiscard]] constexpr std::optional<Dimension> combine(const Dimension & other, Operation operation) const noexcept
    {
        Exponents result{};
        for (auto && [combined, own, theirs] : std::views::zip(result, _exponents, other._exponents))
        {
            const int value = operation(own, theirs);
            if (!isSupportedExponent(value))
            {
                return std::nullopt;
            }
            combined = static_cast<std::int8_t>(value);
        }
        return Dimension{ result };
    }

    Exponents _exponents{}; ///< Exponent per base dimension, indexed by BaseDimension.
};

/// @brief Formats a dimension in SI base units, e.g. "m^2*kg*s^-3*A^-1"; "1" if dimensionless.
/// @param[in] dimension  the dimension to format.
/// @return the textual representation.
[[nodiscard]] std::string toString(const Dimension & dimension)
{
    static constexpr std::array<std::string_view, BASE_DIMENSION_COUNT> SYMBOLS{ "m", "kg", "s", "A", "K", "mol", "cd" };
    constexpr std::string_view DIMENSIONLESS = "1";

    // Exponents are stored as std::int8_t, a number type here; widened to int for formatting.
    const auto widened = [](std::int8_t stored_exponent)
    {
        return int{ stored_exponent };
    };
    std::string text;
    const auto exponents = dimension.exponents() | std::views::transform(widened);
    for (const auto [symbol, exponent] : std::views::zip(SYMBOLS, exponents))
    {
        if (exponent == 0)
        {
            continue;
        }
        if (!text.empty())
        {
            text += '*';
        }
        text += symbol;
        if (exponent != 1)
        {
            text += std::format("^{}", exponent);
        }
    }
    return text.empty() ? std::string{ DIMENSIONLESS } : text;
}

} // namespace gfc::units
