#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

using gfc::core::EnvVarName;
using gfc::core::Overwrite;

static_assert(gfc::core::isValidEnvVarName("PATH"));
static_assert(!gfc::core::isValidEnvVarName(""));
static_assert(!gfc::core::isValidEnvVarName("A=B"));
static_assert(!gfc::core::isValidEnvVarName(std::string_view{ "A\0B", 3 }));

TEST(Environment, ReturnsNulloptForUnsetVariable)
{
    EXPECT_FALSE(gfc::core::getEnvVariable(EnvVarName{ "GFC_TEST_SURELY_NOT_SET" }).has_value());
}

TEST(Environment, SetAndGetRoundTrip)
{
    const EnvVarName name{ "GFC_TEST_ROUND_TRIP" };
    ASSERT_TRUE(gfc::core::setEnvVariable(name, "value", Overwrite::YES).has_value());
    EXPECT_EQ(gfc::core::getEnvVariable(name), "value");
}

TEST(Environment, OverwriteNoKeepsExistingValue)
{
    const EnvVarName name{ "GFC_TEST_NO_OVERWRITE" };
    ASSERT_TRUE(gfc::core::setEnvVariable(name, "first", Overwrite::YES).has_value());
    ASSERT_TRUE(gfc::core::setEnvVariable(name, "second", Overwrite::NO).has_value());
    EXPECT_EQ(gfc::core::getEnvVariable(name), "first");
}

TEST(Environment, OverwriteYesReplacesValue)
{
    const EnvVarName name{ "GFC_TEST_OVERWRITE" };
    ASSERT_TRUE(gfc::core::setEnvVariable(name, "first", Overwrite::YES).has_value());
    ASSERT_TRUE(gfc::core::setEnvVariable(name, "second", Overwrite::YES).has_value());
    EXPECT_EQ(gfc::core::getEnvVariable(name), "second");
}

TEST(EnvironmentContracts, GetRejectsInvalidName)
{
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::core::getEnvVariable(EnvVarName{ "" })));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::core::getEnvVariable(EnvVarName{ "A=B" })));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::core::getEnvVariable(EnvVarName{ std::string{ "A\0B", 3 } })));
}

TEST(EnvironmentContracts, SetRejectsInvalidArguments)
{
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::core::setEnvVariable(EnvVarName{ "" }, "x", Overwrite::YES)));
    EXPECT_CONTRACT_VIOLATION(
        static_cast<void>(gfc::core::setEnvVariable(EnvVarName{ "GFC_TEST_NUL" }, std::string{ "a\0b", 3 }, Overwrite::YES)));
}

} // namespace
