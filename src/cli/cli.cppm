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

/// What a run of the CLI printed and how it ended. A value, so running the CLI needs no stream references
/// (LNG-011) and tests read the output directly.
struct Report
{
    ExitCode exit_code{}; ///< The exit code.
    std::string out;      ///< Regular output.
    std::string err;      ///< Error messages.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Report &) const = default;
};

/// What the validate and evaluate commands do after loading (LNG-016).
enum class CheckMode : std::uint8_t
{
    VALIDATE, ///< Only check the documents.
    EVALUATE, ///< Check the documents, then evaluate every flow.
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

/// @brief Parses an information request: help or version, without further arguments.
/// @param[in] args  command line arguments without the program name; the first is -h, --help, -v or --version.
/// @return ShowHelp or ShowVersion, or a usage error if more arguments follow.
[[nodiscard]] std::expected<Command, UsageError> parseInformationRequest(std::span<const std::string_view> args)
{
    if (args.size() > 1)
    {
        return std::unexpected{ UsageError{ "too many arguments" } };
    }
    const std::string_view option = args.front();
    if (option == "-h" || option == "--help")
    {
        return ShowHelp{};
    }
    return ShowVersion{};
}

/// @brief Parses a command that takes paths: validate or evaluate.
/// @param[in] args  command line arguments without the program name; the first is the command.
/// @return Validate or Evaluate with the paths, or a usage error for an option or a missing path.
[[nodiscard]] std::expected<Command, UsageError> parsePathCommand(std::span<const std::string_view> args)
{
    const std::string_view command = args.front();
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
        return parseInformationRequest(args);
    }
    if (command == "validate" || command == "evaluate")
    {
        return parsePathCommand(args);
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

/// A node of the result tree that is still to be printed.
struct PendingNode
{
    std::size_t node{};              ///< Index of the node in the flow.
    std::size_t depth{};             ///< Depth in the tree (0 for a root).
    std::optional<std::size_t> link; ///< Index of the link over which it feeds its parent (none for a root).
};

/// The shape of the result tree of a flow: which nodes are its roots and which nodes feed which. Built once,
/// so printing a node does not search all nodes and links.
class ResultTree
{
public:
    /// @brief Finds the roots and the feeding nodes.
    /// @param[in] flow  a flow whose links refer to its nodes.
    explicit ResultTree(const model::Flow & flow) :
        _feeds(flow.nodes.size()),
        _is_root(flow.nodes.size(), true)
    {
        const core::PositionIndex<std::string_view> nodes{ flow.nodes, &model::Node::id };
        for (const auto [index, link] : core::indexed(flow.links))
        {
            const std::size_t source = nodes.find(link.from.node).value();
            const std::size_t target = nodes.find(link.to.node).value();
            _feeds.at(target).push_back({ .link = index, .source = source });
            _is_root.at(source) = false;
        }
    }

    /// @brief The nodes whose outputs are not linked (e.g. the supply).
    /// @return the root nodes, in flow order.
    [[nodiscard]] std::vector<PendingNode> roots() const
    {
        const auto is_root = [this](std::size_t node)
        {
            return _is_root.at(node);
        };
        const auto pending = [](std::size_t node)
        {
            return PendingNode{ .node = node, .depth = 0, .link = std::nullopt };
        };
        return std::views::iota(std::size_t{ 0 }, _is_root.size()) | std::views::filter(is_root) | std::views::transform(pending)
               | std::ranges::to<std::vector>();
    }

    /// @brief The nodes that feed a node, i.e. whose outputs are linked to its inputs.
    /// @param[in] fed  the fed node in the result tree.
    /// @return the feeding nodes one level deeper, with the links they feed over, in link order.
    [[nodiscard]] std::vector<PendingNode> feedingNodes(const PendingNode & fed) const
    {
        const auto pending = [&fed](const Feed & feed)
        {
            return PendingNode{ .node = feed.source, .depth = fed.depth + 1, .link = feed.link };
        };
        return _feeds.at(fed.node) | std::views::transform(pending) | std::ranges::to<std::vector>();
    }

private:
    /// A link into a node.
    struct Feed
    {
        std::size_t link{};   ///< Index of the link in the flow.
        std::size_t source{}; ///< Index of the node the link comes from.
    };

    std::vector<std::vector<Feed>> _feeds; ///< Per node: the links into it, in flow order.
    std::vector<bool> _is_root;            ///< Per node: whether no link leaves it.
};

/// Number of tree levels that are indented. Deeper nodes show their level as a number instead: in a long chain
/// the indentation would otherwise take far more space than the results.
constexpr std::size_t INDENTED_LEVELS = 32;

/// @brief The indentation of a node in the result tree.
/// @param[in] depth  the depth of the node (0 for a root).
/// @return the spaces before its lines.
[[nodiscard]] std::string indentation(std::size_t depth)
{
    constexpr std::size_t INDENT_WIDTH = 4;
    const std::size_t width = std::min(depth, INDENTED_LEVELS) * INDENT_WIDTH;
    return std::format("{:{}}", "", width);
}

/// @brief The name of a node in the result tree: its label or, without one, its id.
/// @param[in] node   the node.
/// @param[in] depth  its depth, which is written in front if the indentation does not show it.
/// @return the name.
[[nodiscard]] std::string nodeName(const model::Node & node, std::size_t depth)
{
    const std::string & label = node.label.empty() ? node.id : node.label;
    return depth <= INDENTED_LEVELS ? label : std::format("[level {}] {}", depth, label);
}

/// @brief Prints the values, failed checks and errors of one node or link.
/// @tparam Result  engine::NodeResult or engine::LinkResult.
/// @param[in,out] out      where to print.
/// @param[in] indent       the indentation of the node's or link's line.
/// @param[in] catalog      the loaded libraries (for formatting values).
/// @param[in] result       the evaluation result of the node or link.
/// @return the number of errors and warnings of the node or link.
template<typename Result>
    requires std::same_as<Result, engine::NodeResult> || std::same_as<Result, engine::LinkResult>
EvaluationSummary printResult(std::ostream & out, std::string_view indent, const model::Catalog & catalog, const Result & result)
{
    EvaluationSummary summary;
    for (const engine::NamedValue & value : result.values)
    {
        const std::string text = engine::formatValue(value.type, value.value, catalog);
        std::println(out, "{}  {} = {}", indent, value.name, text);
    }
    const auto failed = [](const engine::CheckOutcome & outcome)
    {
        return !outcome.passed;
    };
    for (const engine::CheckOutcome & check : result.checks | std::views::filter(failed))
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

/// @brief Prints a link with a type above the node it feeds: its type and pins, then its values, failed
/// checks and errors.
/// @param[in,out] out      where to print.
/// @param[in] indent       the indentation of the link's line.
/// @param[in] catalog      the loaded libraries.
/// @param[in] result       the evaluation result of the link.
/// @return the number of errors and warnings of the link.
EvaluationSummary printLink(std::ostream & out, std::string_view indent, const model::Catalog & catalog, const engine::LinkResult & result)
{
    const auto type = catalog.findLinkType(result.type);
    const std::string_view title = type.has_value() ? std::string_view{ type->title } : std::string_view{ result.type };
    const std::string caption = result.caption.empty() ? std::string{} : std::format(" · {}", result.caption);
    std::println(out, "{}via {}{} ({}: {})", indent, title, caption, result.link, result.type);
    return printResult(out, indent, catalog, result);
}

/// @brief Prints the result tree of a flow: every node with its values and failed checks, followed by the
/// nodes that feed it (indented), each after the link with a type it feeds over. Nodes reachable on several
/// paths are printed once; nodes deeper than INDENTED_LEVELS show their level as a number.
/// @param[in,out] out         where to print.
/// @param[in] catalog     the loaded libraries.
/// @param[in] flow        the flow.
/// @param[in] evaluation  its evaluation.
/// @return the number of errors and warnings.
EvaluationSummary
    printEvaluation(std::ostream & out, const model::Catalog & catalog, const model::Flow & flow, const engine::Evaluation & evaluation)
{
    EvaluationSummary summary;
    const auto add = [&summary](const EvaluationSummary & part)
    {
        summary.errors += part.errors;
        summary.warnings += part.warnings;
    };
    const ResultTree tree{ flow };
    const core::PositionIndex<model::PinRef> link_results{ evaluation.links, &engine::LinkResult::to };
    // Explicit stack instead of recursion; reversed so the first root is printed first.
    auto stack = tree.roots() | std::views::reverse | std::ranges::to<std::vector>();
    std::vector<bool> printed(flow.nodes.size(), false);
    while (!stack.empty())
    {
        const PendingNode pending = stack.back();
        stack.pop_back();
        const model::Node & node = flow.nodes.at(pending.node);
        const std::string indent = indentation(pending.depth);
        const auto result_position = pending.link.and_then(
            [&](std::size_t link)
            {
                return link_results.find(flow.links.at(link).to);
            });
        if (result_position.has_value())
        {
            add(printLink(out, indent, catalog, evaluation.links.at(*result_position)));
        }
        const std::string name = nodeName(node, pending.depth);
        if (printed.at(pending.node))
        {
            std::println(out, "{}{} ({}, see above)", indent, name, node.id);
            continue;
        }
        printed.at(pending.node) = true;
        std::println(out, "{}{} ({}: {})", indent, name, node.id, node.type);
        add(printResult(out, indent, catalog, evaluation.nodes.at(pending.node)));
        stack.append_range(tree.feedingNodes(pending) | std::views::reverse);
    }
    return summary;
}

/// @brief Prints diagnostics, one per line.
/// @param[in] diagnostics  the diagnostics.
/// @param[in,out] err      where they are written to.
void printDiagnostics(const core::Diagnostics & diagnostics, std::ostream & err)
{
    for (const core::Diagnostic & diagnostic : diagnostics)
    {
        std::println(err, "{}", core::format(diagnostic));
    }
}

/// @brief Prints a one-line summary of the loaded documents.
/// @param[in] workspace  the loaded documents.
/// @param[in,out] out    where the summary is written to.
/// @return the number of errors found while loading.
std::size_t printValidationSummary(const app::Workspace & workspace, std::ostream & out)
{
    const auto counted = std::ranges::count(workspace.diagnostics, core::Severity::ERROR, &core::Diagnostic::severity);
    const auto error_count = static_cast<std::size_t>(counted);
    std::println(out,
                 "{} library file(s), {} flow file(s) checked, {} error(s)",
                 workspace.library_count,
                 workspace.flow_count,
                 error_count);
    return error_count;
}

/// What evaluating the loaded flows found.
struct FlowsOutcome
{
    bool failed{};                   ///< Whether any flow has errors.
    std::vector<std::string> errors; ///< Messages of flows that could not be evaluated at all.
};

/// @brief Evaluates every loaded flow and prints its result tree.
/// @param[in] workspace  the loaded documents.
/// @param[in,out] out    where the results are written to.
/// @return whether a flow has errors, and the messages of flows that could not be evaluated.
FlowsOutcome printEvaluations(const app::Workspace & workspace, std::ostream & out)
{
    FlowsOutcome outcome;
    for (const auto & [path, flow] : workspace.flows)
    {
        std::println(out, "\n{}", path.string());
        const auto evaluation = engine::evaluate(workspace.catalog, flow);
        if (!evaluation.has_value()) // GCOVR_EXCL_BR_LINE: decodeFlow rejects cycles and unknown nodes
        {
            outcome.errors.push_back(std::format("{}: error: {}", path.string(), evaluation.error())); // GCOVR_EXCL_LINE
            outcome.failed = true;                                                                     // GCOVR_EXCL_LINE
            continue;                                                                                  // GCOVR_EXCL_LINE
        }
        const EvaluationSummary summary = printEvaluation(out, workspace.catalog, flow, *evaluation);
        const auto typed_links = static_cast<std::size_t>(std::ranges::count_if(flow.links, &model::Link::typed));
        const std::string links = typed_links == 0 ? std::string{} : std::format(", {} link(s) with a type", typed_links);
        std::println(out, "{} node(s){}, {} error(s), {} warning(s)", flow.nodes.size(), links, summary.errors, summary.warnings);
        outcome.failed = outcome.failed || summary.errors > 0;
    }
    return outcome;
}

/// @brief Loads documents, reports their errors and, in evaluate mode, evaluates every flow.
/// @param[in] paths    files and directories.
/// @param[in] mode     whether the flows are evaluated, too.
/// @param[in] formats  the supported file formats.
/// @return the output and the exit code: VALIDATION_FAILED if any document or flow has errors.
[[nodiscard]] Report check(std::span<const std::filesystem::path> paths, CheckMode mode, const data::FormatSet & formats)
{
    const app::Workspace workspace = app::load(paths, formats);
    std::ostringstream out;
    std::ostringstream err;
    printDiagnostics(workspace.diagnostics, err);
    const std::size_t error_count = printValidationSummary(workspace, out);
    const FlowsOutcome flows = mode == CheckMode::EVALUATE ? printEvaluations(workspace, out) : FlowsOutcome{};
    for (const std::string & error : flows.errors)
    {
        std::println(err, "{}", error); // GCOVR_EXCL_LINE: decodeFlow rejects cycles and unknown nodes
    }
    const bool failed = error_count > 0 || flows.failed;
    return {
        .exit_code = failed ? ExitCode::VALIDATION_FAILED : ExitCode::SUCCESS,
        .out = std::move(out).str(),
        .err = std::move(err).str(),
    };
}

/// @brief Runs the CLI.
/// @param[in] args     command line arguments without the program name.
/// @param[in] formats  the supported file formats.
/// @return what the CLI printed and its exit code.
[[nodiscard]] Report run(std::span<const std::string_view> args, const data::FormatSet & formats)
{
    const auto command = parseArguments(args);
    if (!command.has_value())
    {
        std::string message = std::format("gfc-cli: {}\n\n{}", command.error().message, USAGE);
        return { .exit_code = ExitCode::USAGE_ERROR, .out = {}, .err = std::move(message) };
    }
    if (std::holds_alternative<ShowHelp>(*command))
    {
        return { .exit_code = ExitCode::SUCCESS, .out = std::string{ USAGE }, .err = {} };
    }
    if (std::holds_alternative<ShowVersion>(*command))
    {
        std::string version = std::format("gfc-cli {}\n", core::build_info::VERSION);
        return { .exit_code = ExitCode::SUCCESS, .out = std::move(version), .err = {} };
    }
    if (const auto validate = core::alternative<Validate>(*command))
    {
        return check(validate->paths, CheckMode::VALIDATE, formats);
    }
    const auto & evaluate = std::get<Evaluate>(*command);
    return check(evaluate.paths, CheckMode::EVALUATE, formats);
}

/// @brief Entry point of gfc-cli: runs the CLI, prints its report to the standard streams and turns any
/// escaping exception into an error exit code.
/// @param[in] argv     the arguments as passed to `main` (including the program name).
/// @param[in] formats  the supported file formats.
/// @return the process exit code.
[[nodiscard]] int runMain(std::span<char * const> argv, const data::FormatSet & formats) noexcept
{
    try
    {
        std::vector<std::string_view> args;
        args.reserve(argv.size());
        std::ranges::copy(argv | std::views::drop(1), std::back_inserter(args));

        const Report report = run(args, formats);
        // Errors first: diagnostics come before the summary that counts them.
        std::print(std::cerr, "{}", report.err);
        std::print(std::cout, "{}", report.out);
        std::cout.flush();
        return std::to_underlying(report.exit_code);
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
