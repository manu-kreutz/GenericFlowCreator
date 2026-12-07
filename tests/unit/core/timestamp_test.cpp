#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

using namespace std::chrono_literals;

TEST(Timestamp, FormatsUtcTimePoint)
{
    const std::chrono::sys_seconds time_point = std::chrono::sys_days{ 2026y / std::chrono::December / 5d } + 13h + 4min + 5s;
    EXPECT_EQ(gfc::core::formatFileTimestamp(time_point), "2026_12_05_13-04-05");
}

TEST(Timestamp, CurrentTimestampHasFileTimestampFormat)
{
    const std::regex pattern{ R"(\d{4}_\d{2}_\d{2}_\d{2}-\d{2}-\d{2})" };
    EXPECT_TRUE(std::regex_match(gfc::core::currentFileTimestamp(), pattern));
}

} // namespace
