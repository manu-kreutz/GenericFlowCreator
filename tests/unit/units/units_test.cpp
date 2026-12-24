#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.units;

namespace {

using gfc::units::BaseDimension;
using gfc::units::Dimension;
using gfc::units::Registry;

constexpr Dimension POWER{ Dimension::Exponents{ 2, 1, -3, 0, 0, 0, 0 } };

TEST(Dimension, CombinesExponents)
{
    constexpr Dimension LENGTH = Dimension::of(BaseDimension::LENGTH);
    static_assert(LENGTH.exponent(BaseDimension::LENGTH) == 1);
    static_assert(Dimension{}.isDimensionless());
    static_assert(LENGTH.multipliedBy(LENGTH) == LENGTH.raisedTo(2));
    static_assert(LENGTH.dividedBy(LENGTH) == Dimension{});
    static_assert(LENGTH.raisedTo(2)->root(2) == LENGTH);
    EXPECT_FALSE(LENGTH.root(2).has_value());
    EXPECT_FALSE(LENGTH.root(0).has_value());
}

TEST(Dimension, RejectsExponentsOutOfRange)
{
    constexpr Dimension LENGTH = Dimension::of(BaseDimension::LENGTH);
    EXPECT_FALSE(LENGTH.raisedTo(gfc::units::MAX_EXPONENT + 1).has_value());
    EXPECT_FALSE(LENGTH.raisedTo(-gfc::units::MAX_EXPONENT - 1).has_value());
    const Dimension largest = *LENGTH.raisedTo(gfc::units::MAX_EXPONENT);
    EXPECT_FALSE(largest.multipliedBy(LENGTH).has_value());
    EXPECT_FALSE(largest.raisedTo(-1)->dividedBy(LENGTH).has_value());
}

TEST(Dimension, FormatsInSiBaseUnits)
{
    EXPECT_EQ(gfc::units::toString(Dimension{}), "1");
    EXPECT_EQ(gfc::units::toString(POWER), "m^2*kg*s^-3");
    EXPECT_EQ(gfc::units::toString(Dimension::of(BaseDimension::ELECTRIC_CURRENT)), "A");
}

TEST(Catalogue, FactorsComeFromMpUnits)
{
    const Registry registry = Registry::builtin();
    EXPECT_DOUBLE_EQ(registry.findUnit("kW")->factor, 1000.0);
    EXPECT_DOUBLE_EQ(registry.findUnit("mm2")->factor, 1e-6);
    EXPECT_DOUBLE_EQ(registry.findUnit("kWh")->factor, 3.6e6);
    EXPECT_DOUBLE_EQ(registry.findUnit("%")->factor, 0.01);
    EXPECT_EQ(registry.kind(registry.findUnit("kVA")->kind).name, "apparent_power");
    EXPECT_EQ(registry.kind(*registry.findKind("power")).dimension, POWER);
}

TEST(Catalogue, UnitSymbolsAreUnique)
{
    const Registry registry = Registry::builtin();
    std::set<std::string> symbols;
    for (const gfc::units::Unit & unit : registry.units())
    {
        EXPECT_TRUE(symbols.insert(unit.symbol).second) << unit.symbol;
    }
}

TEST(Registry, FindsKinds)
{
    const Registry registry = Registry::builtin();
    EXPECT_FALSE(registry.findKind("nonsense").has_value());
    EXPECT_EQ(registry.kind(*registry.findKindByDimension(POWER)).name, "power");
    EXPECT_FALSE(registry.findKindByDimension(*POWER.raisedTo(3)).has_value());
    EXPECT_FALSE((registry.findUnit("nonsense")).has_value());
    EXPECT_FALSE(registry.contains(gfc::units::KindId{ 9999 }));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(registry.kind(gfc::units::KindId{ 9999 })));
}

TEST(Registry, AddsKindsAndUnits)
{
    Registry registry = Registry::builtin();
    const auto length = *registry.findKind("length");
    const auto resistance = Dimension{ Dimension::Exponents{ 1, 1, -3, -2, 0, 0, 0 } };

    const auto per_metre = registry.addKind("resistance_per_length", resistance);
    ASSERT_TRUE(per_metre.has_value());
    EXPECT_EQ(registry.addKind("resistance_per_length", resistance), per_metre);
    EXPECT_FALSE(registry.addKind("resistance_per_length", POWER).has_value());
    EXPECT_FALSE(registry.addKind("1invalid", POWER).has_value());

    const gfc::units::Unit foot{ .symbol = "ft", .kind = length, .factor = 0.3048, .display = false };
    EXPECT_TRUE(registry.addUnit(foot).has_value());
    EXPECT_TRUE(registry.addUnit(foot).has_value());
    EXPECT_FALSE(registry.addUnit({ .symbol = "ft", .kind = *per_metre, .factor = 0.3048, .display = false }).has_value());
    EXPECT_FALSE(registry.addUnit({ .symbol = "ft", .kind = length, .factor = 0.3048, .display = true }).has_value());
    EXPECT_NE(foot, (gfc::units::Unit{ .symbol = "foot", .kind = length, .factor = 0.3048, .display = false }));
    EXPECT_FALSE(registry.addUnit({ .symbol = "ft", .kind = length, .factor = 0.3, .display = false }).has_value());
    EXPECT_FALSE(registry.addUnit({ .symbol = "f t", .kind = length, .factor = 1.0, .display = false }).has_value());
    EXPECT_FALSE(registry.addUnit({ .symbol = "yd", .kind = gfc::units::KindId{ 9999 }, .factor = 1.0, .display = false }).has_value());
    EXPECT_FALSE(registry.addUnit({ .symbol = "yd", .kind = length, .factor = 0.0, .display = false }).has_value());
    EXPECT_FALSE(registry.addUnit({ .symbol = "yd", .kind = length, .factor = std::numeric_limits<double>::infinity(), .display = false })
                     .has_value());
    EXPECT_NE(registry, Registry::builtin());
}

TEST(ParseQuantity, ParsesNumbersWithUnits)
{
    const Registry registry = Registry::builtin();
    const auto power = gfc::units::parseQuantity(" 2.5 kW ", registry);
    ASSERT_TRUE(power.has_value());
    EXPECT_DOUBLE_EQ(power->value, 2500.0);
    EXPECT_EQ(power->kind, registry.findKind("power"));

    const auto plain = gfc::units::parseQuantity("0.95", registry);
    ASSERT_TRUE(plain.has_value());
    EXPECT_TRUE(plain->dimension.isDimensionless());
    EXPECT_FALSE(plain->kind.has_value());

    const auto acceleration = gfc::units::parseQuantity("3 m / s^2", registry);
    ASSERT_TRUE(acceleration.has_value());
    EXPECT_EQ(acceleration->dimension, *Dimension::of(BaseDimension::LENGTH).dividedBy(*Dimension::of(BaseDimension::TIME).raisedTo(2)));
    EXPECT_FALSE(acceleration->kind.has_value());

    const auto energy = gfc::units::parseQuantity("2 kW*h", registry);
    ASSERT_TRUE(energy.has_value());
    EXPECT_DOUBLE_EQ(energy->value, 7.2e6);
}

TEST(ParseQuantity, ReportsErrorsWithColumn)
{
    const Registry registry = Registry::builtin();
    using gfc::units::ParseError;
    EXPECT_EQ(gfc::units::parseQuantity("kW", registry).error(), (ParseError{ "number expected", 1 }));
    EXPECT_EQ(gfc::units::parseQuantity("inf", registry).error().message, "number expected");
    EXPECT_EQ(gfc::units::parseQuantity("2 parsec", registry).error(), (ParseError{ "unknown unit 'parsec'", 3 }));
    EXPECT_EQ(gfc::units::parseQuantity("2 kW kW", registry).error().message, "'*' or '/' expected");
    EXPECT_EQ(gfc::units::parseQuantity("2 kW*", registry).error().message, "unit symbol expected");
    EXPECT_EQ(gfc::units::parseQuantity("2 m^x", registry).error().message, "non-zero integer exponent expected");
    EXPECT_EQ(gfc::units::parseQuantity("2 m^0", registry).error().message, "non-zero integer exponent expected");
    EXPECT_EQ(gfc::units::parseQuantity("2 m^30*m^30", registry).error().message, "dimension exponent out of range");
    EXPECT_EQ(gfc::units::parseQuantity("1e308 MW", registry).error().message, "value out of range");
    EXPECT_EQ(gfc::units::parseUnit("MW^200", registry).error().message, "dimension exponent out of range");
    // The smallest int has no negative, which a division would need.
    EXPECT_EQ(gfc::units::parseUnit("m/m^-2147483648", registry).error(), (ParseError{ "dimension exponent out of range", 3 }));
    EXPECT_EQ(gfc::units::parseUnit("km^30/mm^30*km^30/mm^30", registry).error().message, "unit factor out of range");
}

TEST(FormatValue, ChoosesReadableUnits)
{
    const Registry registry = Registry::builtin();
    const auto format = [&](std::string_view text)
    {
        return gfc::units::formatQuantity(*gfc::units::parseQuantity(text, registry), registry);
    };
    EXPECT_EQ(format("2500 W"), "2.5 kW");
    EXPECT_EQ(format("0.5 W"), "0.5 W");
    EXPECT_EQ(format("0 V"), "0 V");
    EXPECT_EQ(format("5 mV"), "5 mV");
    EXPECT_EQ(format("16 mm2"), "16 mm2");
    EXPECT_EQ(format("0.95"), "0.95");
    EXPECT_EQ(format("3 m/s"), "3 m*s^-1");
    EXPECT_EQ(format("2 kW*h"), "7.2 MJ");
    EXPECT_EQ(gfc::units::formatValue(1500.0, POWER, std::nullopt, registry), "1.5 kW");
}

TEST(CoherentUnit, IsTheUnitValuesAreStoredIn)
{
    Registry registry = Registry::builtin();
    const auto unit_of = [&registry](std::string_view text)
    {
        const auto quantity = gfc::units::parseQuantity(text, registry);
        return gfc::units::coherentUnit(quantity->dimension, quantity->kind, registry);
    };
    EXPECT_EQ(unit_of("2 kW"), "W");
    EXPECT_EQ(unit_of("2 kVA"), "VA"); // the same dimension, but another kind
    EXPECT_EQ(unit_of("5 g"), "kg");
    EXPECT_EQ(unit_of("20 %"), "1");
    EXPECT_EQ(unit_of("3 V*A"), "W"); // unnamed: the first kind with this dimension, as in formatValue
    EXPECT_EQ(unit_of("3 km/h"), "m*s^-1");

    const auto speed = registry.addKind("speed", gfc::units::parseUnit("m/s", registry)->dimension);
    ASSERT_TRUE(speed.has_value());
    ASSERT_TRUE(registry.addUnit({ .symbol = "knot", .kind = *speed, .factor = 0.5, .display = true }).has_value());
    EXPECT_EQ(unit_of("3 knot"), "m*s^-1"); // the kind has no unit with factor 1
}

TEST(Units, CoversParserCorners)
{
    const Registry registry = Registry::builtin();
    EXPECT_DOUBLE_EQ(gfc::units::parseQuantity("\t2\tkW\t", registry)->value, 2000.0);
    const auto squared = gfc::units::parseQuantity("2 m^2", registry);
    ASSERT_TRUE(squared.has_value());
    EXPECT_FALSE(squared->kind.has_value());
    EXPECT_EQ(gfc::units::parseUnit("kW * h", registry)->kind, std::nullopt);
    EXPECT_EQ(gfc::units::parseUnit("V", registry)->kind, registry.findKind("voltage"));
    EXPECT_EQ(gfc::units::parseUnit("", registry).error().message, "unit symbol expected");
    EXPECT_EQ(gfc::units::parseUnit("m / ", registry).error().message, "unit symbol expected");
    EXPECT_EQ(gfc::units::parseQuantity("", registry).error().message, "number expected");
    EXPECT_EQ(gfc::units::parseQuantity("-", registry).error().message, "number expected");

    constexpr Dimension LENGTH = Dimension::of(BaseDimension::LENGTH);
    EXPECT_FALSE(LENGTH.raisedTo(-gfc::units::MAX_EXPONENT)->dividedBy(LENGTH).has_value());

    EXPECT_TRUE(gfc::units::isValidUnitSymbol("Ab_1"));
    EXPECT_TRUE(gfc::units::isValidUnitSymbol("_z"));
    EXPECT_FALSE(gfc::units::isValidUnitSymbol("a-b"));
    EXPECT_FALSE(gfc::units::isValidUnitSymbol("1a"));
    EXPECT_FALSE(gfc::units::isValidUnitSymbol(""));
}

TEST(Units, CoversFormatterCorners)
{
    const Registry registry = Registry::builtin();
    const auto power = registry.findKind("power");
    EXPECT_EQ(gfc::units::formatValue(-2500.0, POWER, power, registry), "-2.5 kW");
    EXPECT_EQ(gfc::units::formatValue(2.5e9, POWER, power, registry), "2500 MW");
    EXPECT_EQ(gfc::units::formatValue(1e-3, POWER, power, registry), "0.001 W");
    EXPECT_EQ(gfc::units::formatValue(2.0, *POWER.raisedTo(2), std::nullopt, registry), "2 m^4*kg^2*s^-6");
    Registry empty;
    EXPECT_EQ(gfc::units::formatValue(2.0, Dimension{}, std::nullopt, empty), "2");
}

TEST(Dimension, RejectsOverflowInEveryDirection)
{
    const Dimension length = Dimension::of(BaseDimension::LENGTH);
    const Dimension largest = *length.raisedTo(gfc::units::MAX_EXPONENT);
    const Dimension smallest = *length.raisedTo(-gfc::units::MAX_EXPONENT);
    EXPECT_FALSE(largest.multipliedBy(length).has_value());
    EXPECT_FALSE(smallest.multipliedBy(smallest).has_value());
    EXPECT_FALSE(largest.dividedBy(smallest).has_value());
    EXPECT_FALSE(smallest.dividedBy(length).has_value());
}

TEST(Registry, ChecksSymbolCharacterBoundaries)
{
    // Just outside the ranges: '@' < 'A', '[' > 'Z', '`' < 'a', '{' > 'z', '/' < '0', ':' > '9'.
    for (const std::string_view symbol : { "@", "[", "`", "{", "a/", "a:", "a@", "a[", "a`", "a{" })
    {
        EXPECT_FALSE(gfc::units::isValidUnitSymbol(symbol)) << symbol;
    }
    EXPECT_TRUE(gfc::units::isValidUnitSymbol("zZ09"));
}

TEST(Dimension, WritesDimensionlessAsOne)
{
    EXPECT_EQ(gfc::units::toString(Dimension{}), "1");
    EXPECT_EQ(gfc::units::toString(Dimension::of(BaseDimension::TIME)), "s");
}

TEST(ParseUnit, RejectsFactorUnderflow)
{
    // Dimensionless overall, but the factor (1e-384) underflows to zero.
    EXPECT_EQ(gfc::units::parseUnit("mm^32/km^32*mm^32/km^32", gfc::units::Registry::builtin()).error().message,
              "unit factor out of range");
}

} // namespace
