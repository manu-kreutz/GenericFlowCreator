module;

// mp-units is used through its headers in the global module fragment (D-11, OP-7).
#include <mp-units/systems/isq.h>
#include <mp-units/systems/si.h>

export module gfc.units:catalogue;

import std;
import :dimension;

namespace gfc::units::detail {

namespace mp = mp_units;

/// @brief Raises an mp-units base dimension to an integer power.
///
/// mp-units only accepts positive powers, so negative ones are formed as `1 / base^-E`.
/// @tparam E      the exponent; may be zero or negative.
/// @tparam Base   the mp-units dimension type of @p base.
/// @param[in] base  an mp-units base dimension, e.g. `mp::isq::dim_length`.
/// @return the mp-units dimension `base^E`.
template<int E, mp::Dimension Base>
consteval auto dimensionPower(Base base)
{
    if constexpr (E == 0)
    {
        return mp::dimension_one;
    }
    else if constexpr (E == 1)
    {
        return base;
    }
    else if constexpr (E < 0)
    {
        return mp::dimension_one / dimensionPower<-E>(base);
    }
    else
    {
        return mp::pow<E>(base);
    }
}

/// @brief The mp-units dimension with the given exponents of the seven ISQ base dimensions.
/// @tparam L   exponent of length.
/// @tparam M   exponent of mass.
/// @tparam T   exponent of time.
/// @tparam I   exponent of electric current.
/// @tparam TH  exponent of thermodynamic temperature.
/// @tparam N   exponent of amount of substance.
/// @tparam J   exponent of luminous intensity.
template<int L, int M, int T, int I, int TH, int N, int J>
inline constexpr auto MP_DIMENSION =
    dimensionPower<L>(mp::isq::dim_length) * dimensionPower<M>(mp::isq::dim_mass) * dimensionPower<T>(mp::isq::dim_time)
    * dimensionPower<I>(mp::isq::dim_electric_current) * dimensionPower<TH>(mp::isq::dim_thermodynamic_temperature)
    * dimensionPower<N>(mp::isq::dim_amount_of_substance) * dimensionPower<J>(mp::isq::dim_luminous_intensity);

/// @brief Runtime dimension of the quantity specification @p QS. The exponents are written out once and
/// checked against mp-units at compile time, so the runtime type system cannot disagree with it.
/// @tparam QS  an mp-units quantity specification, e.g. `mp::isq::power`.
/// @tparam L   exponent of length.
/// @tparam M   exponent of mass.
/// @tparam T   exponent of time.
/// @tparam I   exponent of electric current.
/// @tparam TH  exponent of thermodynamic temperature.
/// @tparam N   exponent of amount of substance.
/// @tparam J   exponent of luminous intensity.
/// @return the runtime dimension with these exponents; compilation fails if mp-units disagrees.
template<mp::QuantitySpec auto QS, int L, int M, int T, int I, int TH = 0, int N = 0, int J = 0>
consteval Dimension checkedDimension()
{
    static_assert(QS.dimension == MP_DIMENSION<L, M, T, I, TH, N, J>, "catalogue dimension disagrees with mp-units");
    return Dimension{ Dimension::Exponents{ L, M, T, I, TH, N, J } };
}

/// @brief Factor that converts a value in @p UNIT into the coherent SI unit @p SI_UNIT, computed by mp-units.
/// Forming `QS[UNIT]` fails to compile if the unit does not fit the quantity specification.
/// @tparam QS       an mp-units quantity specification, e.g. `mp::isq::power`.
/// @tparam UNIT     the unit to convert from, e.g. `mp::si::kilo<mp::si::watt>`.
/// @tparam SI_UNIT  the coherent SI unit of @p QS, e.g. `mp::si::watt`.
/// @return the value of one @p UNIT expressed in @p SI_UNIT, e.g. 1000 for kW.
template<mp::QuantitySpec auto QS, mp::Unit auto UNIT, mp::Unit auto SI_UNIT>
consteval double checkedFactor()
{
    return mp::delta<QS[UNIT]>(1.0).numerical_value_in(SI_UNIT);
}

} // namespace gfc::units::detail

export namespace gfc::units {

/// A quantity kind of the built-in catalogue.
struct KindDefinition
{
    std::string_view name; ///< Name used in definition files, e.g. "voltage".
    Dimension dimension;   ///< Dimension, verified against mp-units.
};

/// A unit of the built-in catalogue.
struct UnitDefinition
{
    std::string_view symbol; ///< Symbol used in definition files and formulas, e.g. "kW".
    std::string_view kind;   ///< Name of the kind the unit belongs to.
    double factor;           ///< value_in_coherent_SI = value_in_unit * factor, computed by mp-units.
    bool display;            ///< Whether results may be shown in this unit.
};

namespace catalogue {

namespace mp = mp_units;
namespace isq = mp_units::isq;
namespace si = mp_units::si;

/// Built-in quantity kinds (UNT-005). Extend by adding an entry and its units below.
inline constexpr std::array KINDS{
    KindDefinition{ .name = "dimensionless", .dimension = detail::checkedDimension<mp::dimensionless, 0, 0, 0, 0>() },
    KindDefinition{ .name = "length", .dimension = detail::checkedDimension<isq::length, 1, 0, 0, 0>() },
    KindDefinition{ .name = "area", .dimension = detail::checkedDimension<isq::area, 2, 0, 0, 0>() },
    KindDefinition{ .name = "mass", .dimension = detail::checkedDimension<isq::mass, 0, 1, 0, 0>() },
    KindDefinition{ .name = "duration", .dimension = detail::checkedDimension<isq::duration, 0, 0, 1, 0>() },
    KindDefinition{ .name = "frequency", .dimension = detail::checkedDimension<isq::frequency, 0, 0, -1, 0>() },
    KindDefinition{ .name = "temperature", .dimension = detail::checkedDimension<isq::thermodynamic_temperature, 0, 0, 0, 0, 1>() },
    KindDefinition{ .name = "current", .dimension = detail::checkedDimension<isq::electric_current, 0, 0, 0, 1>() },
    KindDefinition{ .name = "voltage", .dimension = detail::checkedDimension<isq::voltage, 2, 1, -3, -1>() },
    KindDefinition{ .name = "resistance", .dimension = detail::checkedDimension<isq::resistance, 2, 1, -3, -2>() },
    KindDefinition{ .name = "power", .dimension = detail::checkedDimension<isq::active_power, 2, 1, -3, 0>() },
    KindDefinition{ .name = "apparent_power", .dimension = detail::checkedDimension<isq::apparent_power, 2, 1, -3, 0>() },
    KindDefinition{ .name = "reactive_power", .dimension = detail::checkedDimension<isq::reactive_power, 2, 1, -3, 0>() },
    KindDefinition{ .name = "energy", .dimension = detail::checkedDimension<isq::energy, 2, 1, -2, 0>() },
};

/// Built-in units. Symbols are unique; formulas may use every symbol that is a plain identifier.
inline constexpr std::array UNITS{
    UnitDefinition{
        .symbol = "1",
        .kind = "dimensionless",
        .factor = detail::checkedFactor<mp::dimensionless, mp::one, mp::one>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "%",
        .kind = "dimensionless",
        .factor = detail::checkedFactor<mp::dimensionless, mp::percent, mp::one>(),
        .display = false,
    },

    UnitDefinition{
        .symbol = "mm",
        .kind = "length",
        .factor = detail::checkedFactor<isq::length, si::milli<si::metre>, si::metre>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "cm",
        .kind = "length",
        .factor = detail::checkedFactor<isq::length, si::centi<si::metre>, si::metre>(),
        .display = false,
    },
    UnitDefinition{
        .symbol = "m",
        .kind = "length",
        .factor = detail::checkedFactor<isq::length, si::metre, si::metre>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "km",
        .kind = "length",
        .factor = detail::checkedFactor<isq::length, si::kilo<si::metre>, si::metre>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "mm2",
        .kind = "area",
        .factor = detail::checkedFactor<isq::area, mp::square(si::milli<si::metre>), mp::square(si::metre)>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "m2",
        .kind = "area",
        .factor = detail::checkedFactor<isq::area, mp::square(si::metre), mp::square(si::metre)>(),
        .display = true,
    },

    UnitDefinition{ .symbol = "g", .kind = "mass", .factor = detail::checkedFactor<isq::mass, si::gram, si::kilogram>(), .display = true },
    UnitDefinition{
        .symbol = "kg",
        .kind = "mass",
        .factor = detail::checkedFactor<isq::mass, si::kilogram, si::kilogram>(),
        .display = true,
    },
    UnitDefinition{ .symbol = "t", .kind = "mass", .factor = detail::checkedFactor<isq::mass, si::tonne, si::kilogram>(), .display = true },

    UnitDefinition{
        .symbol = "s",
        .kind = "duration",
        .factor = detail::checkedFactor<isq::duration, si::second, si::second>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "min",
        .kind = "duration",
        .factor = detail::checkedFactor<isq::duration, si::minute, si::second>(),
        .display = false,
    },
    UnitDefinition{
        .symbol = "h",
        .kind = "duration",
        .factor = detail::checkedFactor<isq::duration, si::hour, si::second>(),
        .display = false,
    },
    UnitDefinition{
        .symbol = "d",
        .kind = "duration",
        .factor = detail::checkedFactor<isq::duration, si::day, si::second>(),
        .display = false,
    },

    UnitDefinition{
        .symbol = "Hz",
        .kind = "frequency",
        .factor = detail::checkedFactor<isq::frequency, si::hertz, si::hertz>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kHz",
        .kind = "frequency",
        .factor = detail::checkedFactor<isq::frequency, si::kilo<si::hertz>, si::hertz>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "K",
        .kind = "temperature",
        .factor = detail::checkedFactor<isq::thermodynamic_temperature, si::kelvin, si::kelvin>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "mA",
        .kind = "current",
        .factor = detail::checkedFactor<isq::electric_current, si::milli<si::ampere>, si::ampere>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "A",
        .kind = "current",
        .factor = detail::checkedFactor<isq::electric_current, si::ampere, si::ampere>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kA",
        .kind = "current",
        .factor = detail::checkedFactor<isq::electric_current, si::kilo<si::ampere>, si::ampere>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "mV",
        .kind = "voltage",
        .factor = detail::checkedFactor<isq::voltage, si::milli<si::volt>, si::volt>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "V",
        .kind = "voltage",
        .factor = detail::checkedFactor<isq::voltage, si::volt, si::volt>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kV",
        .kind = "voltage",
        .factor = detail::checkedFactor<isq::voltage, si::kilo<si::volt>, si::volt>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "mohm",
        .kind = "resistance",
        .factor = detail::checkedFactor<isq::resistance, si::milli<si::ohm>, si::ohm>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "ohm",
        .kind = "resistance",
        .factor = detail::checkedFactor<isq::resistance, si::ohm, si::ohm>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kohm",
        .kind = "resistance",
        .factor = detail::checkedFactor<isq::resistance, si::kilo<si::ohm>, si::ohm>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "W",
        .kind = "power",
        .factor = detail::checkedFactor<isq::active_power, si::watt, si::watt>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kW",
        .kind = "power",
        .factor = detail::checkedFactor<isq::active_power, si::kilo<si::watt>, si::watt>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "MW",
        .kind = "power",
        .factor = detail::checkedFactor<isq::active_power, si::mega<si::watt>, si::watt>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "VA",
        .kind = "apparent_power",
        .factor = detail::checkedFactor<isq::apparent_power, si::volt * si::ampere, si::volt * si::ampere>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kVA",
        .kind = "apparent_power",
        .factor = detail::checkedFactor<isq::apparent_power, si::kilo<si::volt> * si::ampere, si::volt * si::ampere>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "MVA",
        .kind = "apparent_power",
        .factor = detail::checkedFactor<isq::apparent_power, si::mega<si::volt> * si::ampere, si::volt * si::ampere>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "var",
        .kind = "reactive_power",
        .factor = detail::checkedFactor<isq::reactive_power, si::volt * si::ampere, si::volt * si::ampere>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kvar",
        .kind = "reactive_power",
        .factor = detail::checkedFactor<isq::reactive_power, si::kilo<si::volt> * si::ampere, si::volt * si::ampere>(),
        .display = true,
    },

    UnitDefinition{
        .symbol = "J",
        .kind = "energy",
        .factor = detail::checkedFactor<isq::energy, si::joule, si::joule>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "kJ",
        .kind = "energy",
        .factor = detail::checkedFactor<isq::energy, si::kilo<si::joule>, si::joule>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "MJ",
        .kind = "energy",
        .factor = detail::checkedFactor<isq::energy, si::mega<si::joule>, si::joule>(),
        .display = true,
    },
    UnitDefinition{
        .symbol = "Wh",
        .kind = "energy",
        .factor = detail::checkedFactor<isq::energy, si::watt * si::hour, si::joule>(),
        .display = false,
    },
    UnitDefinition{
        .symbol = "kWh",
        .kind = "energy",
        .factor = detail::checkedFactor<isq::energy, si::kilo<si::watt> * si::hour, si::joule>(),
        .display = false,
    },
    UnitDefinition{
        .symbol = "MWh",
        .kind = "energy",
        .factor = detail::checkedFactor<isq::energy, si::mega<si::watt> * si::hour, si::joule>(),
        .display = false,
    },
};

} // namespace catalogue

} // namespace gfc::units
