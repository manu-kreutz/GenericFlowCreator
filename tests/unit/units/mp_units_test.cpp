// Verifies that mp-units (DEP-001) is usable with the project toolchain and flags.
#include <gtest/gtest.h>
#include <mp-units/systems/si.h>

import std;

namespace {

using namespace mp_units;
using namespace mp_units::si::unit_symbols;

static_assert(1 * km == 1'000 * m);
static_assert(!std::is_convertible_v<quantity<si::metre>, quantity<si::second>>, "dimensions must not mix");

TEST(Units, ConvertsBetweenUnits)
{
    constexpr quantity SPEED = 72. * km / h;
    EXPECT_DOUBLE_EQ(SPEED.numerical_value_in(m / s), 20.);
}

} // namespace
