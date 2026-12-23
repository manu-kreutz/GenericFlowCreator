#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

/// A record with a key, to look up by projection.
struct Entry
{
    std::string name; ///< The key.
    int value{};      ///< The payload.
};

TEST(Lookup, FindsFirstByProjection)
{
    const std::vector<Entry> entries{ { .name = "a", .value = 1 }, { .name = "b", .value = 2 }, { .name = "b", .value = 3 } };
    const auto found = gfc::core::findFirst(entries, std::string_view{ "b" }, &Entry::name);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->value, 2);
    EXPECT_FALSE(gfc::core::findFirst(entries, std::string_view{ "c" }, &Entry::name).has_value());
}

TEST(Lookup, FindsFirstByPredicate)
{
    const std::vector<int> numbers{ 1, 4, 6 };
    EXPECT_EQ(gfc::core::findFirstIf(numbers,
                                     [](int number)
                                     {
                                         return number % 2 == 0;
                                     })
                  .value(),
              4);
    EXPECT_FALSE(gfc::core::findFirstIf(numbers,
                                        [](int number)
                                        {
                                            return number > 6;
                                        })
                     .has_value());
}

TEST(Lookup, ReadsAlternativeOfVariant)
{
    const std::variant<int, std::string> text{ std::string{ "x" } };
    EXPECT_EQ(gfc::core::alternative<std::string>(text).value(), "x");
    EXPECT_FALSE(gfc::core::alternative<int>(text).has_value());
}

TEST(Lookup, NumbersElements)
{
    const std::vector<std::string> names{ "a", "b" };
    std::vector<std::size_t> positions;
    for (const auto [index, name] : gfc::core::indexed(names))
    {
        positions.push_back(index);
        EXPECT_EQ(name, names.at(index));
    }
    EXPECT_EQ(positions, (std::vector<std::size_t>{ 0, 1 }));
}

TEST(PositionIndex, FindsTheFirstElementWithAKey)
{
    const std::vector<std::string> names{ "b", "a", "b" };
    const gfc::core::PositionIndex<std::string_view> index{ names, std::identity{} };
    EXPECT_EQ(index.find(std::string_view{ "b" }), 0U);
    EXPECT_EQ(index.find(std::string{ "a" }), 1U);
    EXPECT_EQ(index.find(std::string_view{ "c" }), std::nullopt);
}

TEST(PositionIndex, GrowsWithTheList)
{
    gfc::core::PositionIndex<std::string> index;
    EXPECT_TRUE(index.append("a"));
    EXPECT_FALSE(index.append("a")); // counts as an element, but the first one is found
    EXPECT_TRUE(index.append("b"));
    EXPECT_EQ(index.find(std::string_view{ "a" }), 0U);
    EXPECT_EQ(index.find(std::string_view{ "b" }), 2U);
}

} // namespace
