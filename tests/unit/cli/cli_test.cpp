#include <cstdlib> // EXIT_FAILURE
#include <gtest/gtest.h>

import std;
import gfc.cli;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.io.json;
import gfc.model;

namespace {

using gfc::cli::ExitCode;

/// The observable result of one CLI run.
struct RunResult
{
    ExitCode exit_code; ///< The exit code.
    std::string out;    ///< Everything written to standard output.
    std::string err;    ///< Everything written to standard error.
};

/// @brief Gives the formats the CLI is tested with.
/// @return the JSON format only.
[[nodiscard]] const gfc::data::FormatSet & formats()
{
    static const gfc::data::FormatSet s_FORMATS{ { gfc::io::json::format() } };
    return s_FORMATS;
}

/// @brief Runs the CLI with captured output streams.
/// @param[in] args  the arguments, without the program name.
/// @return the exit code and the captured output.
[[nodiscard]] RunResult run(std::initializer_list<std::string_view> args)
{
    std::ostringstream out;
    std::ostringstream err;
    const ExitCode exit_code = gfc::cli::run(std::span{ args.begin(), args.size() }, { .out = out, .err = err }, formats());
    return { .exit_code = exit_code, .out = out.str(), .err = err.str() };
}

/// @brief Parses command line arguments.
/// @param[in] args  the arguments, without the program name.
/// @return the command, or the usage error.
[[nodiscard]] std::expected<gfc::cli::Command, gfc::cli::UsageError> parse(std::initializer_list<std::string_view> args)
{
    return gfc::cli::parseArguments(std::span{ args.begin(), args.size() });
}

TEST(CliParseArguments, RecognisesCommands)
{
    EXPECT_EQ(parse({ "-h" }), gfc::cli::Command{ gfc::cli::ShowHelp{} });
    EXPECT_EQ(parse({ "--help" }), gfc::cli::Command{ gfc::cli::ShowHelp{} });
    EXPECT_EQ(parse({ "-v" }), gfc::cli::Command{ gfc::cli::ShowVersion{} });
    EXPECT_EQ(parse({ "--version" }), gfc::cli::Command{ gfc::cli::ShowVersion{} });
    EXPECT_EQ(parse({ "validate", "a", "b" }), (gfc::cli::Command{ gfc::cli::Validate{ { "a", "b" } } }));
    EXPECT_EQ(parse({ "evaluate", "a" }), gfc::cli::Command{ gfc::cli::Evaluate{ { "a" } } });
}

TEST(CliParseArguments, RejectsInvalidCommandLines)
{
    const auto message = [](std::initializer_list<std::string_view> args)
    {
        return parse(args).error().message;
    };
    EXPECT_EQ(message({}), "no command given");
    EXPECT_EQ(message({ "-h", "-v" }), "too many arguments");
    EXPECT_EQ(message({ "--bogus" }), "unknown option '--bogus'");
    EXPECT_EQ(message({ "bogus" }), "unknown command 'bogus'");
    EXPECT_EQ(message({ "validate" }), "'validate' needs at least one path");
    EXPECT_EQ(message({ "evaluate", "--fast", "x" }), "unknown option '--fast'");
}

TEST(CliRun, PrintsHelpAndVersion)
{
    const auto help = run({ "--help" });
    EXPECT_EQ(help.exit_code, ExitCode::SUCCESS);
    EXPECT_EQ(help.out, gfc::cli::USAGE);
    EXPECT_TRUE(help.err.empty());

    const auto version = run({ "--version" });
    EXPECT_EQ(version.exit_code, ExitCode::SUCCESS);
    EXPECT_EQ(version.out, std::format("gfc-cli {}\n", gfc::core::build_info::VERSION));
}

TEST(CliRun, ReportsUsageErrors)
{
    const auto result = run({ "--bogus" });
    EXPECT_EQ(result.exit_code, ExitCode::USAGE_ERROR);
    EXPECT_TRUE(result.out.empty());
    EXPECT_TRUE(result.err.starts_with("gfc-cli: unknown option '--bogus'"));
}

TEST(CliRun, ValidatesTheExamples)
{
    const auto result = run({ "validate", GFC_EXAMPLES_DIR });
    EXPECT_EQ(result.exit_code, ExitCode::SUCCESS);
    EXPECT_EQ(result.out, "1 library file(s), 1 flow file(s) checked, 0 error(s)\n");
    EXPECT_TRUE(result.err.empty());
}

TEST(CliRun, EvaluatesTheExamples)
{
    const auto result = run({ "evaluate", GFC_EXAMPLES_DIR });
    EXPECT_EQ(result.exit_code, ExitCode::SUCCESS);
    EXPECT_TRUE(result.out.contains("Generator 100 kVA (gen: supply.generator)\n"));
    EXPECT_TRUE(result.out.contains("        Food court distributor (food: distributor.sub_32a)\n"));
    EXPECT_TRUE(result.out.contains("warning: phase imbalance of 4 kW exceeds 3 kW"));
    EXPECT_TRUE(result.out.contains("10 node(s), 0 error(s), 1 warning(s)"));
}

TEST(CliRun, FailsWhenAnyFlowFails)
{
    // The overloaded flow comes first, so the festival is evaluated after a failure.
    const auto result = run({
        "evaluate",
        GFC_EXAMPLES_DIR "/power/power.events.json",
        GFC_TEST_DATA_DIR "/overloaded.json",
        GFC_EXAMPLES_DIR "/power/festival.json",
    });
    EXPECT_EQ(result.exit_code, ExitCode::VALIDATION_FAILED);
    EXPECT_TRUE(result.out.contains("phase current 41.19 A exceeds the rating of 32 A"));
    EXPECT_TRUE(result.out.contains("phase imbalance of 4 kW exceeds 3 kW"));
}

TEST(CliRun, FailsOnInvalidFiles)
{
    const auto result = run({ "validate", GFC_EXAMPLES_DIR "/power/festival.json" });
    EXPECT_EQ(result.exit_code, ExitCode::VALIDATION_FAILED);
    EXPECT_TRUE(result.err.contains("library 'power.events' is not loaded"));
}

TEST(CliPrintEvaluation, PrintsSharedNodesOnceAndCountsProblems)
{
    gfc::model::Catalog catalog;
    gfc::model::Flow flow;
    flow.nodes.push_back({ .id = "a", .type = "t", .label = {}, .parameters = {} });
    flow.nodes.push_back({ .id = "b", .type = "t", .label = "B", .parameters = {} });
    flow.nodes.push_back({ .id = "c", .type = "t", .label = {}, .parameters = {} });
    flow.links.push_back({
        .from = { .node = "a", .pin = "x", .index = 0 },
        .to = { .node = "b", .pin = "in", .index = 0 },
    });
    flow.links.push_back({
        .from = { .node = "a", .pin = "y", .index = 0 },
        .to = { .node = "c", .pin = "in", .index = 0 },
    });

    gfc::engine::Evaluation evaluation;
    evaluation.nodes.resize(3);
    evaluation.nodes.at(1).checks.push_back({ .severity = gfc::core::Severity::ERROR, .passed = false, .message = "bad" });
    evaluation.nodes.at(1).checks.push_back({ .severity = gfc::core::Severity::INFO, .passed = false, .message = "note" });
    evaluation.nodes.at(2).diagnostics.push_back(gfc::core::error({}, "broken"));

    std::ostringstream out;
    const auto summary = gfc::cli::printEvaluation(out, catalog, flow, evaluation);
    EXPECT_EQ(summary.errors, 2U);
    EXPECT_EQ(summary.warnings, 0U);
    EXPECT_EQ(out.str(), "B (b: t)\n  error: bad\n  info: note\n    a (a: t)\nc (c: t)\n  error: broken\n    a (a, see above)\n");
}

/// Stream buffer that fails every write, to provoke stream errors.
class FailingStreamBuffer : public std::streambuf
{
protected:
    /// @brief Refuses every character.
    /// @param[in] character  the character that does not fit into the buffer (ignored).
    /// @return end-of-file, which marks the stream as failed.
    int_type overflow([[maybe_unused]] int_type character) override
    {
        return traits_type::eof();
    }
};

TEST(CliRunMain, PassesArgumentsWithoutProgramName)
{
    std::array<char, 8> program{ "gfc-cli" };
    std::array<char, 10> option{ "--version" };
    const std::array<char *, 2> argv{ program.data(), option.data() };

    std::ostringstream out;
    std::ostringstream err;
    EXPECT_EQ(gfc::cli::runMain(argv, { .out = out, .err = err }, formats()), 0);
    EXPECT_TRUE(out.str().starts_with("gfc-cli "));
}

TEST(CliRunMain, ConvertsExceptionsIntoFailure)
{
    std::array<char, 8> program{ "gfc-cli" };
    std::array<char, 7> option{ "--help" };
    const std::array<char *, 2> argv{ program.data(), option.data() };

    FailingStreamBuffer failing_buffer;
    std::ostream out{ &failing_buffer };
    out.exceptions(std::ios_base::badbit);
    std::ostringstream err;

    EXPECT_EQ(gfc::cli::runMain(argv, { .out = out, .err = err }, formats()), EXIT_FAILURE);
}

} // namespace
