#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

/// @brief Reads a whole text file.
/// @param[in] path  the file.
/// @return the file content; empty if the file cannot be read.
[[nodiscard]] std::string readFile(const std::filesystem::path & path)
{
    std::ifstream file{ path };
    return { std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
}

using namespace std::chrono_literals;

constexpr std::chrono::sys_seconds START_TIME = std::chrono::sys_days{ 2026y / std::chrono::December / 5d } + 13h + 4min + 5s;

TEST(ResolveLogFilePath, DirectoryGetsTimestampedFileName)
{
    EXPECT_EQ(gfc::log::resolveLogFilePath("/var/log/gfc/", START_TIME),
              std::filesystem::path{ "/var/log/gfc/2026_12_05_13-04-05_gfc.log" });
}

TEST(ResolveLogFilePath, FilePathIsUsedAsIs)
{
    EXPECT_EQ(gfc::log::resolveLogFilePath("/tmp/my.log", START_TIME), std::filesystem::path{ "/tmp/my.log" });
}

TEST(ResolveLogFilePathContracts, RejectsEmptyPath)
{
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::log::resolveLogFilePath("", START_TIME)));
}

TEST(Logger, WritesAllLevelsWithCallSite)
{
    gfc::log::trace("trace {}", 1);
    gfc::log::debug("debug {}", 2);
    gfc::log::info("info {}", 3);
    gfc::log::warn("warn {}", 4);
    gfc::log::error("error {}", 5);
    const std::uint_least32_t line = std::source_location::current().line() + 1;
    gfc::log::critical("critical {}", 6);

    auto & logger = gfc::log::Logger::instance();
    logger.flush();

    const std::string content = readFile(logger.filePath());
    for (const std::string_view expected : { "[trace] ", "[debug] ", "[info] ", "[warning] ", "[error] ", "[critical] " })
    {
        EXPECT_TRUE(content.contains(expected)) << expected;
    }
    EXPECT_TRUE(content.contains(std::format("logger_test.cpp:{}] critical 6", line))) << content;
}

} // namespace
