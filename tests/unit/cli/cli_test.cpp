#include <cstdlib> // EXIT_FAILURE
#include <gtest/gtest.h>

import std;
import gfc.app;
import gfc.cli;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.io.json;
import gfc.model;

namespace {

using gfc::cli::ExitCode;

/// @brief Gives the formats the CLI is tested with.
/// @return the JSON format only.
[[nodiscard]] const gfc::data::FormatSet & formats()
{
    static const gfc::data::FormatSet s_FORMATS{ { gfc::io::json::format() } };
    return s_FORMATS;
}

/// @brief Runs the CLI.
/// @param[in] args  the arguments, without the program name.
/// @return the exit code and the output.
[[nodiscard]] gfc::cli::Report run(std::initializer_list<std::string_view> args)
{
    const std::span arguments{ args.begin(), args.size() };
    return gfc::cli::run(arguments, formats());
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

TEST(CliParseArguments, ReadsTheOutputFormatAtAnyPlace)
{
    const gfc::cli::Command expected = gfc::cli::Evaluate{ .paths = { "a", "b" }, .output = "json" };
    EXPECT_EQ(parse({ "evaluate", "--format", "json", "a", "b" }), expected);
    EXPECT_EQ(parse({ "evaluate", "a", "--format", "json", "b" }), expected);
    EXPECT_EQ(parse({ "evaluate", "a", "b", "--format", "text", "--format", "json" }), expected); // the last one counts
    EXPECT_EQ(parse({ "validate", "a", "--format", "text" }), gfc::cli::Command{ gfc::cli::Validate{ { "a" } } });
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
    EXPECT_EQ(message({ "evaluate", "x", "--format" }), "'--format' needs a value");
    EXPECT_EQ(message({ "evaluate", "--format", "json" }), "'evaluate' needs at least one path");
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

TEST(CliRun, RejectsUnknownOutputFormats)
{
    for (const std::string_view format : { "xml", "JSON", "x.json", "" })
    {
        const auto result = run({ "validate", "--format", format, GFC_EXAMPLES_DIR });
        EXPECT_EQ(result.exit_code, ExitCode::USAGE_ERROR);
        EXPECT_TRUE(result.out.empty());
        EXPECT_TRUE(result.err.starts_with(std::format("gfc-cli: unknown format '{}'\n", format))) << result.err;
    }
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
    EXPECT_TRUE(result.out.contains("        via H07RN-F 5G4 · 75 m (food.supply -> main.outlets[1]: cable.h07rn_f.5g4)\n"));
    EXPECT_TRUE(result.out.contains("          warning: voltage drop of 7.831 % exceeds 3 %\n"));
    EXPECT_TRUE(result.out.contains("\nChecks of the flow: 2 of 2 passed\n"
                                    "10 node(s), 8 link(s) with a type, 0 error(s), 2 warning(s)\n"));
}

TEST(CliRun, EvaluatesTheChecksOfAFlow)
{
    const auto result = run({ "evaluate", GFC_TEST_DATA_DIR "/report" });
    EXPECT_EQ(result.exit_code, ExitCode::VALIDATION_FAILED);
    EXPECT_TRUE(result.out.contains("\nChecks of the flow: 0 of 2 passed\n"
                                    "  error: 66.67 W is more than 50 W\n"
                                    "  error: check 'sum(b.broken) <= 1': node 'b' could not be evaluated\n"));
    EXPECT_TRUE(result.err.empty()) << result.err;
}

TEST(CliRun, FailsIfOnlyACheckOfTheFlowFails)
{
    const auto result = run({ "evaluate", GFC_TEST_DATA_DIR "/report/library.json", GFC_TEST_DATA_DIR "/deleted_node.json" });
    EXPECT_EQ(result.exit_code, ExitCode::VALIDATION_FAILED);
    EXPECT_TRUE(result.out.contains("\nChecks of the flow: 0 of 1 passed\n")) << result.out;
    EXPECT_TRUE(result.out.ends_with("\n1 node(s), 1 error(s), 0 warning(s)\n")) << result.out;
}

TEST(CliRun, ValidatesTheChecksOfAFlow)
{
    const auto result = run({ "validate", GFC_TEST_DATA_DIR "/report", GFC_TEST_DATA_DIR "/deleted_node.json" });
    EXPECT_EQ(result.exit_code, ExitCode::VALIDATION_FAILED);
    EXPECT_EQ(result.out, "1 library file(s), 2 flow file(s) checked, 1 error(s)\n");
    EXPECT_TRUE(result.err.ends_with("deleted_node.json:/checks/0/condition:20: error: node 'c' does not exist\n")) << result.err;
}

TEST(CliRun, FailsWhenAnyFlowFails)
{
    // The overloaded flow comes first, so the festival is evaluated after a failure.
    const auto result = run({
        "evaluate",
        GFC_EXAMPLES_DIR "/libraries/power.events.json",
        GFC_TEST_DATA_DIR "/overloaded.json",
        GFC_EXAMPLES_DIR "/flows/festival.json",
    });
    EXPECT_EQ(result.exit_code, ExitCode::VALIDATION_FAILED);
    EXPECT_TRUE(result.out.contains("phase current 41.19 A exceeds the rating of 32 A"));
    EXPECT_TRUE(result.out.contains("phase imbalance of 4 kW exceeds 3 kW"));
}

TEST(CliRun, FailsOnInvalidFiles)
{
    // A flow without its library: there is none in its folder or in a folder "libraries" next to it.
    const auto result = run({ "validate", GFC_TEST_DATA_DIR "/overloaded.json" });
    EXPECT_EQ(result.exit_code, ExitCode::VALIDATION_FAILED);
    EXPECT_TRUE(result.err.contains("library 'power.events' is not loaded"));
}

TEST(CliRun, ValidatesAFlowWithoutNamingItsLibrary)
{
    // The library is in the folder "libraries" next to the flow's folder.
    const auto result = run({ "validate", GFC_EXAMPLES_DIR "/flows/festival.json" });
    EXPECT_EQ(result.exit_code, ExitCode::SUCCESS) << result.err;
}

/// @brief Runs a command with JSON output and reads the report.
/// @param[in] args  the arguments, without the program name.
/// @return the report document; null if the output is no JSON.
[[nodiscard]] gfc::data::Value reportOf(std::initializer_list<std::string_view> args)
{
    const auto result = run(args);
    EXPECT_TRUE(result.err.empty()) << result.err;
    return gfc::io::json::Json::parse(result.out, "report").value_or(gfc::data::Value{});
}

TEST(CliReport, ListsTheDiagnosticsOfInvalidFiles)
{
    constexpr std::string_view INVALID_FOLDER = GFC_TEST_DATA_DIR "/invalid";
    const auto report = reportOf({ "validate", "--format", "json", "/no/such/file", INVALID_FOLDER });

    EXPECT_EQ(report.find("format")->asString(), gfc::cli::REPORT_FORMAT);
    EXPECT_EQ(report.find("command")->asString(), "validate");
    EXPECT_EQ(report.find("valid")->asBool(), false);
    EXPECT_EQ(report.find("library_files")->asNumber(), 1.0);
    EXPECT_TRUE(report.find("flows")->asArray()->empty());
    const gfc::data::Array diagnostics = report.find("diagnostics")->asArray().value();
    ASSERT_EQ(diagnostics.size(), 3U);
    EXPECT_EQ(diagnostics.at(0),
              gfc::data::object({
                  { .key = "severity", .value = { "error" } },
                  { .key = "message", .value = { "no such file or directory" } },
                  { .key = "source", .value = { "/no/such/file" } },
              }));
    EXPECT_EQ(diagnostics.at(1).find("pointer")->asString(), "/node_types/0/outputs/out.P");
    EXPECT_EQ(diagnostics.at(1).find("column")->asNumber(), 3.0);
}

TEST(CliReport, HoldsTheExactValuesInSiUnits)
{
    const auto report = reportOf({ "evaluate", "--format", "json", GFC_TEST_DATA_DIR "/report" });

    const std::vector<std::filesystem::path> paths{ GFC_TEST_DATA_DIR "/report" };
    const auto workspace = gfc::app::load(paths, formats());
    const auto evaluation = gfc::engine::evaluate(workspace.catalog, workspace.flows.front().second);
    ASSERT_TRUE(evaluation.has_value());
    const double third = evaluation->nodes.front().values.at(1).value.elements.front();
    ASSERT_EQ(third, 100.0 / 3.0); // 0.1 kW / 3: not a number that a few digits could hold

    const gfc::data::Value & source = report.find("flows")->asArray()->front().find("nodes")->asArray()->front();
    EXPECT_EQ(source.find("values")->asArray()->at(1),
              gfc::data::object({
                  { .key = "name", .value = { "third" } },
                  { .key = "kind", .value = { "power" } },
                  { .key = "value", .value = { third } },
                  { .key = "unit", .value = { "W" } },
              }));
    const gfc::data::Value per_side = gfc::data::object({ { .key = "left", .value = { third } }, { .key = "right", .value = { third } } });
    EXPECT_EQ(source.find("outputs")->asArray()->front().find("value"), per_side);
}

TEST(CliReport, ShowsTruthValuesLinksAndEvaluationErrors)
{
    const auto report = reportOf({ "evaluate", "--format", "json", GFC_TEST_DATA_DIR "/report" });

    EXPECT_EQ(report.find("valid")->asBool(), false); // a division by zero
    const gfc::data::Value & flow = report.find("flows")->asArray()->front();
    const gfc::data::Value & sink = flow.find("nodes")->asArray()->at(1);
    EXPECT_FALSE(sink.find("label").has_value());
    const gfc::data::Value & used = sink.find("values")->asArray()->at(1);
    EXPECT_EQ(used.find("value"), gfc::data::object({ { .key = "left", .value = { true } }, { .key = "right", .value = { true } } }));
    EXPECT_FALSE(used.find("unit").has_value());
    EXPECT_EQ(sink.find("diagnostics")->asArray()->front().find("message")->asString(), "broken: division by zero");

    const gfc::data::Value & link = flow.find("links")->asArray()->front();
    EXPECT_EQ(link.find("from")->asString(), "a.out");
    EXPECT_EQ(link.find("to")->asString(), "b.in[1]");
    EXPECT_EQ(link.find("caption")->asString(), "50 m");
    EXPECT_EQ(link.find("checks")->asArray()->front(),
              gfc::data::object({
                  { .key = "severity", .value = { "warning" } },
                  { .key = "passed", .value = { false } },
                  { .key = "message", .value = { "50 m is long" } },
              }));
}

TEST(CliReport, ShowsTheChecksOfAFlow)
{
    const auto report = reportOf({ "evaluate", "--format", "json", GFC_TEST_DATA_DIR "/report" });

    const gfc::data::Value & flow = report.find("flows")->asArray()->front();
    const gfc::data::Array checks = flow.find("checks")->asArray().value();
    ASSERT_EQ(checks.size(), 1U);
    EXPECT_EQ(checks.front(),
              gfc::data::object({
                  { .key = "severity", .value = { "error" } },
                  { .key = "passed", .value = { false } },
                  { .key = "message", .value = { "66.67 W is more than 50 W" } },
              }));
    const gfc::data::Array diagnostics = flow.find("diagnostics")->asArray().value();
    ASSERT_EQ(diagnostics.size(), 1U);
    EXPECT_EQ(diagnostics.front(),
              gfc::data::object({
                  { .key = "severity", .value = { "error" } },
                  { .key = "message", .value = { "check 'sum(b.broken) <= 1': node 'b' could not be evaluated" } },
                  { .key = "pointer", .value = { "/checks/1/condition" } },
                  { .key = "column", .value = { 5.0 } },
              }));
}

TEST(CliReport, EndsLikeTheTextOutput)
{
    const auto exit_codes = [](std::string_view command, std::string_view path)
    {
        return std::pair{ run({ command, path }).exit_code, run({ command, path, "--format", "json" }).exit_code };
    };
    const std::pair success{ ExitCode::SUCCESS, ExitCode::SUCCESS };
    const std::pair failure{ ExitCode::VALIDATION_FAILED, ExitCode::VALIDATION_FAILED };
    EXPECT_EQ(exit_codes("evaluate", GFC_EXAMPLES_DIR), success); // warnings only
    EXPECT_EQ(exit_codes("validate", GFC_TEST_DATA_DIR "/report"), success);
    EXPECT_EQ(exit_codes("evaluate", GFC_TEST_DATA_DIR "/report"), failure);
    EXPECT_EQ(exit_codes("validate", GFC_TEST_DATA_DIR "/invalid"), failure);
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
        .type = {},
        .label = {},
        .parameters = {},
    });
    flow.links.push_back({
        .from = { .node = "a", .pin = "y", .index = 0 },
        .to = { .node = "c", .pin = "in", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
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

TEST(CliPrintEvaluation, StopsIndentingALongChain)
{
    constexpr std::size_t LENGTH = 100;
    gfc::model::Flow flow;
    flow.nodes = std::views::iota(std::size_t{ 0 }, LENGTH)
                 | std::views::transform(
                     [](std::size_t index)
                     {
                         return gfc::model::Node{ .id = std::format("n{}", index), .type = "t", .label = {}, .parameters = {} };
                     })
                 | std::ranges::to<std::vector>();
    for (const auto & [fed, feeding] : flow.nodes | std::views::pairwise)
    {
        flow.links.push_back({
            .from = { .node = feeding.id, .pin = "x", .index = 0 },
            .to = { .node = fed.id, .pin = "in", .index = 0 },
            .type = {},
            .label = {},
            .parameters = {},
        });
    }
    gfc::engine::Evaluation evaluation;
    evaluation.nodes.resize(LENGTH);

    std::ostringstream out;
    static_cast<void>(gfc::cli::printEvaluation(out, gfc::model::Catalog{}, flow, evaluation));

    const std::string deepest_indentation = std::format("\n{:128}", "");
    EXPECT_TRUE(out.str().contains(deepest_indentation + "n32 (n32: t)" + deepest_indentation + "[level 33] n33 (n33: t)\n")) << out.str();
    EXPECT_TRUE(out.str().ends_with(deepest_indentation + "[level 99] n99 (n99: t)\n")) << out.str();
}

TEST(CliPrintEvaluation, NamesALinkOfAnUnknownTypeByTheTypeId)
{
    gfc::model::Flow flow;
    flow.nodes.push_back({ .id = "a", .type = "t", .label = {}, .parameters = {} });
    flow.nodes.push_back({ .id = "b", .type = "t", .label = {}, .parameters = {} });
    gfc::model::Link cable;
    cable.from = { .node = "a", .pin = "x", .index = 0 };
    cable.to = { .node = "b", .pin = "in", .index = 0 };
    cable.type = "cable";
    flow.links.push_back(cable);

    gfc::engine::Evaluation evaluation;
    evaluation.nodes.resize(2);
    gfc::engine::LinkResult result;
    result.to = cable.to;
    result.link = "a.x -> b.in";
    result.type = "cable";
    result.diagnostics.push_back(gfc::core::error({}, "unknown link type 'cable'"));
    evaluation.links.push_back(result);

    std::ostringstream out;
    const auto summary = gfc::cli::printEvaluation(out, gfc::model::Catalog{}, flow, evaluation);

    EXPECT_EQ(summary.errors, 1U);
    EXPECT_TRUE(out.str().contains("via cable (a.x -> b.in: cable)\n")) << out.str(); // no title and no caption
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

/// @brief Runs the entry point of gfc-cli with standard output sent to a buffer.
/// @param[in] argv        the arguments, including the program name.
/// @param[in,out] buffer  receives standard output.
/// @param[in] exceptions  the states of standard output that throw while the entry point runs.
/// @return the exit code.
[[nodiscard]] int runMainInto(std::span<char * const> argv, std::streambuf & buffer, std::ios_base::iostate exceptions)
{
    // std::basic_ios::rdbuf exchanges stream buffers by pointer; the original is restored at once below.
    std::streambuf * const original_buffer = std::cout.rdbuf(&buffer);
    const std::ios_base::iostate original_exceptions = std::cout.exceptions();
    std::cout.exceptions(exceptions);
    const int exit_code = gfc::cli::runMain(argv, formats());
    std::cout.exceptions(std::ios_base::goodbit);
    std::cout.rdbuf(original_buffer);
    std::cout.clear();
    std::cout.exceptions(original_exceptions);
    return exit_code;
}

TEST(CliRunMain, PassesArgumentsWithoutProgramName)
{
    std::array<char, 8> program{ "gfc-cli" };
    std::array<char, 10> option{ "--version" };
    const std::array<char *, 2> argv{ program.data(), option.data() };

    std::stringbuf out;
    EXPECT_EQ(runMainInto(argv, out, std::ios_base::goodbit), 0);
    EXPECT_TRUE(out.str().starts_with("gfc-cli "));
}

TEST(CliRunMain, ConvertsExceptionsIntoFailure)
{
    std::array<char, 8> program{ "gfc-cli" };
    std::array<char, 7> option{ "--help" };
    const std::array<char *, 2> argv{ program.data(), option.data() };

    FailingStreamBuffer failing_buffer;
    EXPECT_EQ(runMainInto(argv, failing_buffer, std::ios_base::badbit), EXIT_FAILURE);
}

} // namespace
