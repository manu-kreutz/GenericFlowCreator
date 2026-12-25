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

/// @brief A user's environment without a configured log path.
/// @return only HOME is set.
[[nodiscard]] gfc::log::LogEnvironment homeOnly()
{
    return { .log_path = std::nullopt, .built_in = {}, .xdg_state_home = std::nullopt, .local_app_data = std::nullopt, .home = "/home/me" };
}

/// @brief Decides where the log is written, as a path: the separators differ between the systems.
/// @param[in] environment  the environment variables and the built-in directory.
/// @return the directory or file; std::nullopt if none is known.
[[nodiscard]] std::optional<std::filesystem::path> destination(const gfc::log::LogEnvironment & environment)
{
    return gfc::log::logDestination(environment);
}

TEST(LogDestination, PrefersTheConfiguredPathThenTheUsersFolder)
{
    gfc::log::LogEnvironment environment = homeOnly();
    EXPECT_EQ(destination(environment), "/home/me/.local/state/GenericFlowCreator/log/");
    environment.local_app_data = "/local";
    EXPECT_EQ(destination(environment), "/local/GenericFlowCreator/log/");
    environment.xdg_state_home = "/state";
    EXPECT_EQ(destination(environment), "/state/GenericFlowCreator/log/");
    environment.built_in = "/opt/log/";
    EXPECT_EQ(destination(environment), "/opt/log/");
    environment.log_path = "/tmp/my.log";
    EXPECT_EQ(destination(environment), "/tmp/my.log");
}

TEST(LogDestination, IgnoresEmptyVariables)
{
    gfc::log::LogEnvironment environment = homeOnly();
    environment.log_path = "";
    environment.xdg_state_home = "";
    EXPECT_EQ(destination(environment), "/home/me/.local/state/GenericFlowCreator/log/");
    environment.home = "";
    EXPECT_EQ(destination(environment), std::nullopt);
}

// Every test runs in a process of its own, so this one creates the process wide logger itself.
TEST(Logger, WritesIntoAFolderNamedInAnotherLanguage)
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "gfc_logger_test_B\u00FChne \u6F14\u51FA";
    const std::string log_path = (folder / "").string();
    ASSERT_TRUE(gfc::core::setEnvVariable(gfc::core::EnvVarName{ "GFC_LOG_PATH" }, log_path, gfc::core::Overwrite::YES).has_value());

    gfc::log::info("written");
    gfc::log::Logger::instance().flush();

    const std::filesystem::path file = gfc::log::Logger::instance().filePath();
    EXPECT_EQ(file.parent_path(), folder);
    EXPECT_TRUE(readFile(file).contains("written"));
}

// This test needs a process of its own, too.
TEST(Logger, WritesToTheErrorOutputIfTheFileCannotBeWritten)
{
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "gfc_logger_test_no_folder";
    std::ofstream{ file } << "a file, so no folder can be created here";
    const std::string log_path = (file / "log" / "").string();
    ASSERT_TRUE(gfc::core::setEnvVariable(gfc::core::EnvVarName{ "GFC_LOG_PATH" }, log_path, gfc::core::Overwrite::YES).has_value());

    ::testing::internal::CaptureStderr();
    gfc::log::info("still {}", "running");
    gfc::log::Logger::instance().flush();
    const std::string output = ::testing::internal::GetCapturedStderr();
    std::filesystem::remove(file);

    EXPECT_TRUE(gfc::log::Logger::instance().filePath().empty());
    EXPECT_TRUE(output.contains("cannot be written, logging to the error output")) << output;
    EXPECT_TRUE(output.contains(log_path)) << output;
    EXPECT_TRUE(output.contains("still running")) << output;
}

} // namespace
