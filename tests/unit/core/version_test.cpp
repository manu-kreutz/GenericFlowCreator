// Semantic versions: reading, order and compatibility.
#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

/// @brief Reads a version that must be valid.
/// @param[in] text  the text.
/// @return the version; throws std::bad_optional_access, which fails the test, if @p text is none.
[[nodiscard]] gfc::core::Version version(std::string_view text)
{
    return gfc::core::parseVersion(text).value();
}

TEST(Version, ReadsNumbersAndPreRelease)
{
    const gfc::core::Version release = version("1.20.3");
    EXPECT_EQ(release.major, 1U);
    EXPECT_EQ(release.minor, 20U);
    EXPECT_EQ(release.patch, 3U);
    EXPECT_TRUE(release.pre_release.empty());
    EXPECT_EQ(version("0.0.0"), gfc::core::Version{});
    EXPECT_EQ(version("1.0.0-beta.2").pre_release, "beta.2");
    EXPECT_EQ(version("1.0.0--").pre_release, "-");
    EXPECT_EQ(version("1.0.0-0A.a-b").pre_release, "0A.a-b");
}

TEST(Version, LeavesOutBuildMetadata)
{
    EXPECT_EQ(version("1.0.0+20260101"), version("1.0.0"));
    EXPECT_EQ(version("1.0.0-rc.1+001.sha-5"), version("1.0.0-rc.1"));
}

TEST(Version, RefusesOtherTexts)
{
    for (const std::string_view text : {
             "",       "1",          "1.2",        "1.2.3.4",   "v1.2.3",    "1.2.x",     " 1.2.3",   "1.2.3 ",
             "1..3",   "-1.2.3",     "1.-2.3",     "01.2.3",    "1.02.3",    "1.2.03",    "1.2.3-",   "1.2.3-a.",
             "1.2.3+", "1.2.3+a..b", "1.2.3-01.a", "1.2.3-a_b", "1.2.3+a_b", "1.2.3+a+b", "1.2.3-a[", "1.2.3-{",
         })
    {
        EXPECT_FALSE(gfc::core::parseVersion(text).has_value()) << text;
    }
}

TEST(Version, RefusesNumbersThatAreTooLarge)
{
    EXPECT_TRUE(gfc::core::parseVersion("18446744073709551615.0.0").has_value()); // the largest 64-bit number
    EXPECT_FALSE(gfc::core::parseVersion("18446744073709551616.0.0").has_value());
}

TEST(Version, OrdersLikeSemanticVersioning)
{
    // Section 11 of the specification, completed by numbers and by an identifier too long for a 64-bit number.
    const std::vector<std::string_view> ascending{
        "0.9.9",
        "1.0.0-alpha",
        "1.0.0-alpha.1",
        "1.0.0-alpha.99999999999999999999",
        "1.0.0-alpha.beta",
        "1.0.0-beta",
        "1.0.0-beta.2",
        "1.0.0-beta.11",
        "1.0.0-rc.1",
        "1.0.0-rc.2",
        "1.0.0",
        "1.0.1",
        "1.2.0",
        "1.10.0",
        "2.0.0",
    };
    for (const auto [older, newer] : ascending | std::views::adjacent<2>)
    {
        EXPECT_LT(version(older), version(newer)) << older << " and " << newer;
        EXPECT_GT(version(newer), version(older)) << older << " and " << newer;
    }
}

TEST(Version, FitsIfNotOlderAndWithoutBreakingChange)
{
    EXPECT_TRUE(gfc::core::isCompatible(version("1.2.0"), version("1.2.0")));
    EXPECT_TRUE(gfc::core::isCompatible(version("1.4.0"), version("1.2.3")));
    EXPECT_TRUE(gfc::core::isCompatible(version("1.2.0"), version("1.2.0-rc.1")));
    EXPECT_FALSE(gfc::core::isCompatible(version("1.2.0-rc.1"), version("1.2.0")));
    EXPECT_FALSE(gfc::core::isCompatible(version("1.2.2"), version("1.2.3")));
    EXPECT_FALSE(gfc::core::isCompatible(version("2.0.0"), version("1.2.3")));
    EXPECT_FALSE(gfc::core::isCompatible(version("1.2.3"), version("2.0.0")));
}

TEST(Version, CountsBreakingChangesInTheSecondNumberBeforeOne)
{
    EXPECT_TRUE(gfc::core::isCompatible(version("0.2.5"), version("0.2.0")));
    EXPECT_FALSE(gfc::core::isCompatible(version("0.3.0"), version("0.2.0")));
    EXPECT_FALSE(gfc::core::isCompatible(version("0.2.0"), version("0.2.5")));
    EXPECT_FALSE(gfc::core::isCompatible(version("1.2.0"), version("0.2.0")));
}

} // namespace
