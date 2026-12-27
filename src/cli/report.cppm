/// @file
/// @brief The machine-readable report of gfc-cli (CLI-004): what `validate` and `evaluate` found, as a document
/// tree that any file format can write (ARC-008).
export module gfc.cli:report;

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.expr;
import gfc.model;
import gfc.units;

export namespace gfc::cli {

/// Format tag of the report.
inline constexpr std::string_view REPORT_FORMAT = "gfc.report/1";

/// The evaluation of one of the loaded flows.
struct EvaluatedFlow
{
    std::size_t flow{};            ///< Index of the flow in the workspace.
    engine::Evaluation evaluation; ///< Its results.
};

/// Everything a run of `validate` or `evaluate` found. Every output of the CLI shows the same findings.
struct Findings
{
    std::string command;                  ///< The command: "validate" or "evaluate".
    bool valid{};                         ///< Whether neither a file nor a flow has errors.
    app::Workspace workspace;             ///< The loaded documents and their diagnostics.
    std::vector<EvaluatedFlow> evaluated; ///< The evaluated flows; none after `validate`.
};

} // namespace gfc::cli

namespace gfc::cli::detail {

/// @brief Creates a member that holds a text.
/// @param[in] key   the member name.
/// @param[in] text  the text.
/// @return the member.
[[nodiscard]] data::Member textMember(std::string key, std::string_view text)
{
    return { .key = std::move(key), .value = data::Value{ std::string{ text } } };
}

/// @brief Creates a member that holds a whole number.
/// @param[in] key     the member name.
/// @param[in] number  the number.
/// @return the member.
[[nodiscard]] data::Member countMember(std::string key, std::size_t number)
{
    return { .key = std::move(key), .value = data::Value{ static_cast<double>(number) } };
}

/// @brief Adds a member that holds a text, unless the text is empty.
/// @param[in,out] object  the object.
/// @param[in] key         the member name.
/// @param[in] text        the text.
void addText(data::Object & object, std::string key, std::string_view text)
{
    if (!text.empty())
    {
        object.push_back(textMember(std::move(key), text));
    }
}

/// @brief Encodes a diagnostic.
/// @param[in] diagnostic  the diagnostic.
/// @return its severity and message, and the parts of its location that are known.
[[nodiscard]] data::Value encodeDiagnostic(const core::Diagnostic & diagnostic)
{
    data::Object object;
    object.push_back(textMember("severity", core::toString(diagnostic.severity)));
    object.push_back(textMember("message", diagnostic.message));
    addText(object, "source", diagnostic.location.source);
    addText(object, "pointer", diagnostic.location.pointer);
    if (diagnostic.location.column.has_value())
    {
        object.push_back(countMember("column", *diagnostic.location.column));
    }
    return data::Value{ std::move(object) };
}

/// @brief Encodes the elements of a value: exact numbers in SI units, or truth values.
/// @param[in] value    the value.
/// @param[in] catalog  the labels of the index sets.
/// @return one element, or an object with one element per label, e.g. {"L1": 51.8, "L2": 45.8}.
[[nodiscard]] data::Value encodeElements(const engine::NamedValue & value, const model::Catalog & catalog)
{
    const auto encode = [&value](double element)
    {
        return value.type.category == expr::Category::BOOLEAN ? data::Value{ expr::isTrue(element) } : data::Value{ element };
    };
    if (!value.type.index_set.has_value())
    {
        return encode(value.value.elements.at(0));
    }
    data::Object elements;
    for (const auto & [label, element] : std::views::zip(catalog.index_sets.at(*value.type.index_set), value.value.elements))
    {
        elements.push_back({ .key = label, .value = encode(element) });
    }
    return data::Value{ std::move(elements) };
}

/// @brief Encodes a named value or an output field.
/// @param[in] value    the value.
/// @param[in] catalog  the known kinds, units and index sets.
/// @return its name, its kind if it has one, its exact value, and its SI unit unless it is a truth value.
[[nodiscard]] data::Value encodeValue(const engine::NamedValue & value, const model::Catalog & catalog)
{
    data::Object object;
    object.push_back(textMember("name", value.name));
    if (value.type.kind.has_value())
    {
        object.push_back(textMember("kind", catalog.registry.kind(*value.type.kind).name));
    }
    object.push_back({ .key = "value", .value = encodeElements(value, catalog) });
    if (value.type.category == expr::Category::QUANTITY)
    {
        object.push_back(textMember("unit", units::coherentUnit(value.type.dimension, value.type.kind, catalog.registry)));
    }
    return data::Value{ std::move(object) };
}

/// @brief Encodes the outcome of a check.
/// @param[in] check  the outcome.
/// @return its severity, whether it passed, and the message of a failed check.
[[nodiscard]] data::Value encodeCheck(const engine::CheckOutcome & check)
{
    data::Object object;
    object.push_back(textMember("severity", core::toString(check.severity)));
    object.push_back({ .key = "passed", .value = data::Value{ check.passed } });
    addText(object, "message", check.message);
    return data::Value{ std::move(object) };
}

/// @brief Creates a member that holds a list of values.
/// @param[in] key      the member name.
/// @param[in] values   the values.
/// @param[in] catalog  the known kinds, units and index sets.
/// @return the member.
[[nodiscard]] data::Member valuesMember(std::string key, std::span<const engine::NamedValue> values, const model::Catalog & catalog)
{
    const auto encode = [&catalog](const engine::NamedValue & value)
    {
        return encodeValue(value, catalog);
    };
    return { .key = std::move(key), .value = data::Value{ values | std::views::transform(encode) | std::ranges::to<data::Array>() } };
}

/// @brief Creates the member "checks".
/// @param[in] checks  the outcomes of the checks.
/// @return the member.
[[nodiscard]] data::Member checksMember(std::span<const engine::CheckOutcome> checks)
{
    return { .key = "checks", .value = data::Value{ checks | std::views::transform(encodeCheck) | std::ranges::to<data::Array>() } };
}

/// @brief Creates the member "diagnostics".
/// @param[in] diagnostics  the diagnostics.
/// @return the member.
[[nodiscard]] data::Member diagnosticsMember(std::span<const core::Diagnostic> diagnostics)
{
    auto encoded = diagnostics | std::views::transform(encodeDiagnostic) | std::ranges::to<data::Array>();
    return { .key = "diagnostics", .value = data::Value{ std::move(encoded) } };
}

/// @brief Encodes the results of a node.
/// @param[in] node     the node.
/// @param[in] result   its results.
/// @param[in] catalog  the known kinds, units and index sets.
/// @return the node with its values, outputs, checks and evaluation errors.
[[nodiscard]] data::Value encodeNode(const model::Node & node, const engine::NodeResult & result, const model::Catalog & catalog)
{
    data::Object object;
    object.push_back(textMember("id", node.id));
    object.push_back(textMember("type", node.type));
    addText(object, "label", node.label);
    object.push_back(valuesMember("values", result.values, catalog));
    object.push_back(valuesMember("outputs", result.outputs, catalog));
    object.push_back(checksMember(result.checks));
    object.push_back(diagnosticsMember(result.diagnostics));
    return data::Value{ std::move(object) };
}

/// @brief Encodes the results of the links with a type.
/// @param[in] flow     the flow.
/// @param[in] results  one result per link with a type, in flow order.
/// @param[in] catalog  the known pins, kinds, units and index sets.
/// @return the links with their values, checks and evaluation errors.
[[nodiscard]] data::Array encodeLinks(const model::Flow & flow, std::span<const engine::LinkResult> results, const model::Catalog & catalog)
{
    const model::IndexedNodes nodes{ flow };
    data::Array links;
    for (const auto & [link, result] : std::views::zip(flow.links | std::views::filter(&model::Link::typed), results))
    {
        data::Object object;
        object.push_back(textMember("from", model::writtenPin(catalog, nodes, link.from)));
        object.push_back(textMember("to", model::writtenPin(catalog, nodes, link.to)));
        object.push_back(textMember("type", link.type));
        addText(object, "label", link.label);
        addText(object, "caption", result.caption);
        object.push_back(valuesMember("values", result.values, catalog));
        object.push_back(checksMember(result.checks));
        object.push_back(diagnosticsMember(result.diagnostics));
        links.emplace_back(std::move(object));
    }
    return links;
}

/// @brief Encodes the results of a flow.
/// @param[in] workspace  the loaded documents.
/// @param[in] evaluated  the evaluation of one of its flows.
/// @return the path of the flow, its nodes and its links with a type, in flow order, and its own checks.
[[nodiscard]] data::Value encodeFlowResults(const app::Workspace & workspace, const EvaluatedFlow & evaluated)
{
    const auto & [path, flow] = workspace.flows.at(evaluated.flow);
    data::Array nodes;
    for (const auto & [node, result] : std::views::zip(flow.nodes, evaluated.evaluation.nodes))
    {
        nodes.push_back(encodeNode(node, result, workspace.catalog));
    }
    data::Object object;
    object.push_back(textMember("path", path.string()));
    object.push_back({ .key = "nodes", .value = data::Value{ std::move(nodes) } });
    object.push_back({ .key = "links", .value = data::Value{ encodeLinks(flow, evaluated.evaluation.links, workspace.catalog) } });
    object.push_back(checksMember(evaluated.evaluation.flow.checks));
    object.push_back(diagnosticsMember(evaluated.evaluation.flow.diagnostics));
    return data::Value{ std::move(object) };
}

} // namespace gfc::cli::detail

export namespace gfc::cli {

/// @brief Encodes the findings as a report document (`gfc.report/1`).
/// @param[in] findings  what the run found.
/// @return the report: the counts and diagnostics of the files and, after `evaluate`, the results of every flow.
///         Numbers are exact and in SI units.
[[nodiscard]] data::Value encodeReport(const Findings & findings)
{
    const app::Workspace & workspace = findings.workspace;
    const auto encode_flow = [&workspace](const EvaluatedFlow & evaluated)
    {
        return detail::encodeFlowResults(workspace, evaluated);
    };
    auto flows = findings.evaluated | std::views::transform(encode_flow) | std::ranges::to<data::Array>();
    data::Object report;
    report.push_back(detail::textMember("format", REPORT_FORMAT));
    report.push_back(detail::textMember("command", findings.command));
    report.push_back({ .key = "valid", .value = data::Value{ findings.valid } });
    report.push_back(detail::countMember("library_files", workspace.library_count));
    report.push_back(detail::countMember("flow_files", workspace.flow_count));
    report.push_back(detail::diagnosticsMember(workspace.diagnostics));
    report.push_back({ .key = "flows", .value = data::Value{ std::move(flows) } });
    return data::Value{ std::move(report) };
}

} // namespace gfc::cli
