module;

#include <cstdio>  // std::fputs, stderr (no-throw error output)
#include <cstdlib> // EXIT_FAILURE

export module gfc.cli;

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.model;

export namespace gfc::cli {

/// Process exit codes of gfc-cli (CLI-003).
enum class ExitCode : std::uint8_t
{
    SUCCESS = 0,
    VALIDATION_FAILED = 1,
    USAGE_ERROR = 2,
};

/// Show the usage text.
struct ShowHelp
{
    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const ShowHelp &) const = default;
};

/// Show the version.
struct ShowVersion
{
    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const ShowVersion &) const = default;
};

/// Validate library and flow documents (CLI-002).
struct Validate
{
    std::vector<std::filesystem::path> paths; ///< Files and directories.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Validate &) const = default;
};

/// Validate documents and evaluate every flow (CLI-006).
struct Evaluate
{
    std::vector<std::filesystem::path> paths; ///< Files and directories.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Evaluate &) const = default;
};

/// What the user asked the CLI to do.
using Command = std::variant<ShowHelp, ShowVersion, Validate, Evaluate>;

/// Output streams of the CLI (parameter object, LNG-005).
struct Streams
{
    std::reference_wrapper<std::ostream> out; ///< regular output
    std::reference_wrapper<std::ostream> err; ///< error messages
};

/// A command line that could not be understood.
struct UsageError
{
    std::string message; ///< Human-readable description of the problem.
};

/// Usage text printed for --help (CLI-005).
inline constexpr std::string_view USAGE{ "Usage: gfc-cli COMMAND [PATH...]\n"
                                         "       gfc-cli -h | --help | -v | --version\n"
                                         "\n"
                                         "Commands:\n"
                                         "  validate PATH...   Check library and flow files (directories are searched recursively)\n"
                                         "  evaluate PATH...   Check the files, then evaluate every flow and print its results\n"
                                         "\n"
                                         "Libraries are loaded first, then every flow is checked against all loaded libraries.\n"
                                         "Exit codes: 0 = valid, 1 = errors found, 2 = usage error.\n" };

/// @brief Parses the command line arguments (without the program name).
/// @param[in] args  command line arguments without the program name.
/// @return the requested command or a description of the usage error.
[[nodiscard]] std::expected<Command, UsageError> parseArguments(std::span<const std::string_view> args)
{
    if (args.empty())
    {
        return std::unexpected{ UsageError{ "no command given" } };
    }

    const std::string_view command = args.front();
    if (command == "-h" || command == "--help" || command == "-v" || command == "--version")
    {
        if (args.size() > 1)
        {
            return std::unexpected{ UsageError{ "too many arguments" } };
        }
        if (command == "-h" || command == "--help")
        {
            return ShowHelp{};
        }
        return ShowVersion{};
    }

    if (command == "validate" || command == "evaluate")
    {
        std::vector<std::filesystem::path> paths;
        for (const std::string_view argument : args | std::views::drop(1))
        {
            if (argument.starts_with('-'))
            {
                return std::unexpected{ UsageError{ std::format("unknown option '{}'", argument) } };
            }
            paths.emplace_back(argument);
        }
        if (paths.empty())
        {
            return std::unexpected{ UsageError{ std::format("'{}' needs at least one path", command) } };
        }
        if (command == "validate")
        {
            return Validate{ std::move(paths) };
        }
        return Evaluate{ std::move(paths) };
    }

    if (command.starts_with('-'))
    {
        return std::unexpected{ UsageError{ std::format("unknown option '{}'", command) } };
    }
    return std::unexpected{ UsageError{ std::format("unknown command '{}'", command) } };
}

/// Counts of problems found while printing an evaluation.
struct EvaluationSummary
{
    std::size_t errors{};   ///< Evaluation errors and failed checks of severity error.
    std::size_t warnings{}; ///< Failed checks of severity warning.
};

/// @brief Finds the nodes whose outputs are not linked (e.g. the supply): the roots of the result tree.
/// @param[in] flow  the flow.
/// @return the indices of the root nodes, in flow order.
[[nodiscard]] std::vector<std::size_t> rootNodes(const model::Flow & flow)
{
    const auto is_root = [&](std::size_t index)
    {
        return std::ranges::none_of(flow.links,
                                    [&](const model::Link & link)
                                    {
                                        return link.from.node == flow.nodes.at(index).id;
                                    });
    };
    return std::views::iota(std::size_t{ 0 }, flow.nodes.size()) | std::views::filter(is_root) | std::ranges::to<std::vector>();
}

/// @brief Finds the nodes that feed a node, i.e. whose outputs are linked to its inputs.
/// @param[in] flow   the flow.
/// @param[in] index  the index of the fed node.
/// @return the indices of the feeding nodes, in link order.
[[nodiscard]] std::vector<std::size_t> feedingNodes(const model::Flow & flow, std::size_t index)
{
    const auto position = [&](const model::Link & link)
    {
        return static_cast<std::size_t>(std::distance(flow.nodes.begin(), std::ranges::find(flow.nodes, link.from.node, &model::Node::id)));
    };
    return flow.links
           | std::views::filter(
               [&](const model::Link & link)
               {
                   return link.to.node == flow.nodes.at(index).id;
               })
           | std::views::transform(position) | std::ranges::to<std::vector>();
}

/// @brief Prints the values, failed checks and errors of one node.
/// @param[in,out] out      where to print.
/// @param[in] indent       the indentation of the node's line.
/// @param[in] catalog      the loaded libraries (for formatting values).
/// @param[in] result       the evaluation result of the node.
/// @return the number of errors and warnings of the node.
EvaluationSummary
    printNodeResult(std::ostream & out, std::string_view indent, const model::Catalog & catalog, const engine::NodeResult & result)
{
    EvaluationSummary summary;
    for (const engine::NamedValue & value : result.values)
    {
        std::println(out, "{}  {} = {}", indent, value.name, engine::formatValue(value.type, value.value, catalog));
    }
    for (const engine::CheckOutcome & check : result.checks
                                                  | std::views::filter(
                                                      [](const engine::CheckOutcome & outcome)
                                                      {
                                                          return !outcome.passed;
                                                      }))
    {
        std::println(out, "{}  {}: {}", indent, core::toString(check.severity), check.message);
        summary.errors += check.severity == core::Severity::ERROR ? 1 : 0;
        summary.warnings += check.severity == core::Severity::WARNING ? 1 : 0;
    }
    for (const core::Diagnostic & diagnostic : result.diagnostics)
    {
        std::println(out, "{}  error: {}", indent, diagnostic.message);
        ++summary.errors;
    }
    return summary;
}

/// @brief Prints the result tree of a flow: every node with its values and failed checks, followed by the
/// nodes that feed it (indented). Nodes reachable on several paths are printed once.
/// @param[in,out] out         where to print.
/// @param[in] catalog     the loaded libraries.
/// @param[in] flow        the flow.
/// @param[in] evaluation  its evaluation.
/// @return the number of errors and warnings.
EvaluationSummary
    printEvaluation(std::ostream & out, const model::Catalog & catalog, const model::Flow & flow, const engine::Evaluation & evaluation)
{
    EvaluationSummary summary;
    // Explicit stack of (node index, depth) instead of recursion; reversed so the first root is printed first.
    auto stack = rootNodes(flow) | std::views::reverse
                 | std::views::transform(
                     [](std::size_t index)
                     {
                         return std::pair{ index, std::size_t{ 0 } };
                     })
                 | std::ranges::to<std::vector>();
    std::vector<bool> printed(flow.nodes.size(), false);
    while (!stack.empty())
    {
        const auto [index, depth] = stack.back();
        stack.pop_back();
        const model::Node & node = flow.nodes.at(index);
        const std::string indent(depth * 4, ' ');
        const std::string_view label = node.label.empty() ? std::string_view{ node.id } : std::string_view{ node.label };
        if (printed.at(index))
        {
            std::println(out, "{}{} ({}, see above)", indent, label, node.id);
            continue;
        }
        printed.at(index) = true;
        std::println(out, "{}{} ({}: {})", indent, label, node.id, node.type);
        const EvaluationSummary node_summary = printNodeResult(out, indent, catalog, evaluation.nodes.at(index));
        summary.errors += node_summary.errors;
        summary.warnings += node_summary.warnings;
        for (const std::size_t child : feedingNodes(flow, index) | std::views::reverse)
        {
            stack.emplace_back(child, depth + 1);
        }
    }
    return summary;
}

/// @brief Runs the CLI.
/// @param[in] args     command line arguments without the program name.
/// @param[in] streams  where output and error messages are written to.
/// @param[in] formats  the supported file formats.
/// @return the exit code of the CLI.
[[nodiscard]] ExitCode run(std::span<const std::string_view> args, const Streams & streams, const data::FormatSet & formats)
{
    const auto command = parseArguments(args);

    if (!command.has_value())
    {
        std::print(streams.err.get(), "gfc-cli: {}\n\n{}", command.error().message, USAGE);
        return ExitCode::USAGE_ERROR;
    }

    if (std::holds_alternative<ShowHelp>(*command))
    {
        std::print(streams.out.get(), "{}", USAGE);
        return ExitCode::SUCCESS;
    }
    if (std::holds_alternative<ShowVersion>(*command))
    {
        std::println(streams.out.get(), "gfc-cli {}", core::build_info::VERSION);
        return ExitCode::SUCCESS;
    }

    const bool evaluate = std::holds_alternative<Evaluate>(*command);
    const std::vector<std::filesystem::path> & paths = evaluate ? std::get<Evaluate>(*command).paths : std::get<Validate>(*command).paths;
    const app::Workspace workspace = app::load(paths, formats);

    for (const core::Diagnostic & diagnostic : workspace.diagnostics)
    {
        std::println(streams.err.get(), "{}", core::format(diagnostic));
    }
    const std::size_t error_count =
        static_cast<std::size_t>(std::ranges::count(workspace.diagnostics, core::Severity::ERROR, &core::Diagnostic::severity));
    std::println(streams.out.get(),
                 "{} library file(s), {} flow file(s) checked, {} error(s)",
                 workspace.library_count,
                 workspace.flow_count,
                 error_count);
    bool failed = error_count > 0;

    if (evaluate)
    {
        for (const auto & [path, flow] : workspace.flows)
        {
            std::println(streams.out.get(), "\n{}", path.string());
            const auto evaluation = engine::evaluate(workspace.catalog, flow);
            if (!evaluation.has_value()) // GCOVR_EXCL_BR_LINE: decodeFlow rejects cycles and unknown nodes
            {
                std::println(streams.err.get(),
                             "{}: error: {}",
                             path.string(),
                             evaluation.error()); // GCOVR_EXCL_LINE: decodeFlow rejects cycles
                failed = true;                    // GCOVR_EXCL_LINE
                continue;                         // GCOVR_EXCL_LINE
            }
            const EvaluationSummary summary = printEvaluation(streams.out.get(), workspace.catalog, flow, *evaluation);
            std::println(streams.out.get(), "{} node(s), {} error(s), {} warning(s)", flow.nodes.size(), summary.errors, summary.warnings);
            failed = failed || summary.errors > 0;
        }
    }
    return failed ? ExitCode::VALIDATION_FAILED : ExitCode::SUCCESS;
}

/// @brief Entry point of gfc-cli: runs the CLI and turns any escaping exception into an error exit code.
/// @param[in] argv     the arguments as passed to `main` (including the program name).
/// @param[in] streams  where output and error messages are written to.
/// @param[in] formats  the supported file formats.
/// @return the process exit code.
[[nodiscard]] int runMain(std::span<char * const> argv, const Streams & streams, const data::FormatSet & formats) noexcept
{
    try
    {
        std::vector<std::string_view> args;
        args.reserve(argv.size());
        std::ranges::copy(argv | std::views::drop(1), std::back_inserter(args));

        return std::to_underlying(run(args, streams, formats));
    }
    catch (const std::exception & exception)
    {
        static_cast<void>(std::fputs("gfc-cli: fatal error: ", stderr));
        static_cast<void>(std::fputs(exception.what(), stderr));
        static_cast<void>(std::fputs("\n", stderr));
    }
    catch (...) // GCOVR_EXCL_BR_LINE: only reachable if a dependency throws a type not derived from std::exception
    {
        static_cast<void>(std::fputs("gfc-cli: fatal error: unknown exception\n", stderr));
    }
    return EXIT_FAILURE;
}

} // namespace gfc::cli
