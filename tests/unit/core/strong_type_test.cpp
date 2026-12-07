#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

using Meters = gfc::core::StrongType<int, struct MetersTag>;
using Name = gfc::core::StrongType<std::string, struct NameTag>;

static_assert(!std::is_convertible_v<int, Meters>, "construction must be explicit");
static_assert(!std::is_convertible_v<Meters, gfc::core::StrongType<int, struct OtherTag>>, "different tags must not convert");
static_assert(Meters{ 3 }.get() == 3, "usable at compile time");
static_assert(Meters{ 1 } < Meters{ 2 }, "ordering is forwarded");

TEST(StrongType, StoresValue)
{
    const Name name{ "node" };
    EXPECT_EQ(name.get(), "node");
}

TEST(StrongType, MovesValueOutOfRvalue)
{
    Name name{ std::string(64, 'x') };
    const std::string value = std::move(name).get();
    EXPECT_EQ(value.size(), 64U);
}

TEST(StrongType, ComparesByValue)
{
    EXPECT_TRUE(Meters{ 5 } == Meters{ 5 });
    EXPECT_FALSE(Meters{ 5 } == Meters{ 6 });
    EXPECT_EQ(Meters{ 5 } <=> Meters{ 6 }, std::strong_ordering::less);
    EXPECT_EQ(Meters{ 6 } <=> Meters{ 5 }, std::strong_ordering::greater);
    EXPECT_EQ(Meters{ 5 } <=> Meters{ 5 }, std::strong_ordering::equal);
}

TEST(StrongType, ComparesNonTrivialValues)
{
    EXPECT_TRUE(Name{ "a" } == Name{ "a" });
    EXPECT_FALSE(Name{ "a" } == Name{ "b" });
    EXPECT_FALSE(Name{ "a" } == Name{ "ab" });
    EXPECT_EQ(Name{ "a" } <=> Name{ "b" }, std::strong_ordering::less);
}

} // namespace
