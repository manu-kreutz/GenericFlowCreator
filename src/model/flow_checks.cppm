/// @file
/// @brief The checks of a flow: compiling their formulas against the nodes the flow has.
export module gfc.model:flow_checks;

import std;
import gfc.core;
import gfc.expr;
import :definitions;
import :flow;
import :rules;

namespace gfc::model::detail {

/// @brief The type of something a node has: a parameter, a value or an output field.
/// @param[in] catalog  the loaded libraries (for the dimensions of the kinds).
/// @param[in] type     the type of the node.
/// @param[in] name     the name, for an output field "pin.field".
/// @return the formula type, or std::nullopt if nodes of this type have nothing with this name.
[[nodiscard]] std::optional<expr::Type> typeOfResult(const Catalog & catalog, const NodeType & type, std::string_view name)
{
    if (const auto parameter = type.findParameter(name))
    {
        return expr::quantityType(catalog.registry, parameter->kind);
    }
    for (const std::span<const Definition> definitions : { std::span{ type.values }, std::span{ type.outputs } })
    {
        if (const auto definition = core::findFirst(definitions, name, &Definition::target))
        {
            return definition->type;
        }
    }
    return std::nullopt;
}

/// @brief Finds the type of a name in a check of a flow.
/// @param[in] catalog    the loaded libraries.
/// @param[in] nodes      the nodes of the flow.
/// @param[in] reference  the name, e.g. `main.P`.
/// @return the formula type, or why there is nothing with this name.
[[nodiscard]] std::expected<expr::Type, std::string>
    typeOfReference(const Catalog & catalog, const IndexedNodes & nodes, const expr::Reference & reference)
{
    if (!reference.field.has_value())
    {
        return std::unexpected{ std::format("unknown name '{0}': a check of a flow names a node first, as in 'node.{0}'", reference.name) };
    }
    const auto node = nodes.findNode(reference.name);
    if (!node.has_value())
    {
        return std::unexpected{ std::format("node '{}' does not exist", reference.name) };
    }
    if (reference.pin.has_value())
    {
        return std::unexpected{ std::format("'{0}' is a node, not a pin group: write '{0}.{1}'", reference.name, *reference.field) };
    }
    const auto type = catalog.findNodeType(node->type);
    const auto result = type.has_value() ? typeOfResult(catalog, *type, *reference.field) : std::nullopt;
    if (!result.has_value())
    {
        return std::unexpected{
            std::format("node '{}' ({}) has no parameter, value or output field '{}'", reference.name, node->type, *reference.field)
        };
    }
    return *result;
}

/// @brief Collects the names a formula uses. Only these make up its scope, so that the cost of a check does not
/// grow with the flow.
/// @param[in] catalog  the loaded libraries.
/// @param[in] nodes    the nodes of the flow.
/// @param[in] syntax   the parsed formula.
/// @return the scope to check the formula with, or the first name that does not exist.
[[nodiscard]] std::expected<expr::Scope, expr::FormulaError>
    scopeOf(const Catalog & catalog, const IndexedNodes & nodes, const expr::Syntax & syntax)
{
    expr::Scope scope{ .symbols = {}, .index_sets = catalog.index_sets };
    for (const expr::Node & node : syntax.nodes)
    {
        const auto reference = core::alternative<expr::Reference>(node.content);
        const bool names_index_set = reference.has_value() && !reference->field.has_value() && scope.index_sets.contains(reference->name);
        if (!reference.has_value() || names_index_set) // positions(phases): the formula checker looks at these
        {
            continue;
        }
        auto type = typeOfReference(catalog, nodes, *reference);
        if (!type.has_value())
        {
            return std::unexpected{ expr::FormulaError{ .message = std::move(type.error()), .column = node.column } };
        }
        scope.symbols.insert_or_assign(expr::keyOf(*reference), expr::Symbol{ .type = std::move(*type), .group_size = std::nullopt });
    }
    return scope;
}

/// @brief Finds where a formula names a node by an id.
/// @param[in] text  the formula.
/// @param[in] id    the id.
/// @return the position of "id.name", or std::nullopt.
[[nodiscard]] std::optional<std::size_t> findNodeName(std::string_view text, std::string_view id)
{
    for (std::size_t position = text.find(id); position != std::string_view::npos; position = text.find(id, position + 1))
    {
        const bool starts_name = position == 0 || !expr::isNamePart(text.at(position - 1));
        const std::string_view after = text.substr(position + id.size());
        if (starts_name && after.starts_with('.') && expr::isName(after.substr(1, 1)))
        {
            return position;
        }
    }
    return std::nullopt;
}

/// @brief Explains an invalid formula that names a node whose id cannot be used in formulas, e.g. `food court.P`.
/// @param[in] nodes  the nodes of the flow.
/// @param[in] text   the formula.
/// @return the error that asks for another id, or std::nullopt if the formula names no such node.
[[nodiscard]] std::optional<expr::FormulaError> unusableNodeId(const IndexedNodes & nodes, std::string_view text)
{
    const auto unusable = [](const Node & node)
    {
        return !expr::isName(node.id);
    };
    for (const Node & node : nodes.all() | std::views::filter(unusable))
    {
        if (const auto position = findNodeName(text, node.id))
        {
            return expr::FormulaError{
                .message = std::format("formulas cannot name the node '{}': give it an id of letters, digits and '_' that does not start "
                                       "with a digit and is not 'and', 'or' or 'not'",
                                       node.id),
                .column = *position + 1, // columns are counted from 1
            };
        }
    }
    return std::nullopt;
}

/// @brief Compiles a formula of a check of a flow.
/// @param[in] catalog  the loaded libraries.
/// @param[in] nodes    the nodes of the flow.
/// @param[in] text     the formula.
/// @return the checked formula, or its first error.
[[nodiscard]] std::expected<expr::CheckedExpression, expr::FormulaError>
    compileForFlow(const Catalog & catalog, const IndexedNodes & nodes, std::string_view text)
{
    const auto check_names = [&](expr::Syntax syntax)
    {
        const auto check_types = [&](const expr::Scope & scope)
        {
            return expr::check(std::string{ text }, std::move(syntax), scope, catalog.registry);
        };
        return scopeOf(catalog, nodes, syntax).and_then(check_types);
    };
    const auto explain = [&](expr::FormulaError error)
    {
        return unusableNodeId(nodes, text).value_or(std::move(error));
    };
    return expr::parse(text, catalog.registry).and_then(check_names).transform_error(explain);
}

} // namespace gfc::model::detail

export namespace gfc::model {

/// @brief Where a check of a flow is written.
/// @param[in] source  the file, or an empty text if it is not known.
/// @param[in] index   the position of the check in `Flow::checks`.
/// @return the location, e.g. "/checks/0".
[[nodiscard]] core::Location checkLocation(std::string_view source, std::size_t index)
{
    const core::Location document{ .source = std::string{ source }, .pointer = {}, .column = std::nullopt };
    return document.child("checks").child(index);
}

/// @brief Compiles a check of a flow. Its formulas name a node by its id, then a parameter, a value or an output
/// field of the node: `main.P`, `main.I_rated`, `sound.supply.P`.
/// @param[in] catalog   the loaded libraries.
/// @param[in] nodes     the nodes of the flow.
/// @param[in] written   the check as it is written in the flow.
/// @param[in] location  where the check is, see checkLocation().
/// @return the check, or the errors in its condition and its message, e.g. that a node does not exist.
[[nodiscard]] std::expected<Check, core::Diagnostics>
    compileCheck(const Catalog & catalog, const IndexedNodes & nodes, const FlowCheck & written, const core::Location & location)
{
    const auto compile = [&](std::string_view text)
    {
        return detail::compileForFlow(catalog, nodes, text);
    };
    auto condition = detail::compileCondition(written.condition, compile, catalog.registry);
    auto message = detail::compileMessage(written.message, compile);
    core::Diagnostics errors;
    if (!condition.has_value())
    {
        errors.push_back(core::error(location.child("condition").at(condition.error().column), std::move(condition.error().message)));
    }
    if (!message.has_value())
    {
        errors.push_back(core::error(location.child("message").at(message.error().column), std::move(message.error().message)));
    }
    if (!errors.empty())
    {
        return std::unexpected{ std::move(errors) };
    }
    return Check{ .condition = std::move(*condition), .severity = written.severity, .message = std::move(*message) };
}

/// @brief Finds the checks of a flow whose formulas do not fit the flow, e.g. because a node was deleted.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow.
/// @param[in] source   the file of the flow, for the diagnostics.
/// @return all errors, in the order of the checks.
[[nodiscard]] core::Diagnostics checkErrors(const Catalog & catalog, const Flow & flow, std::string_view source)
{
    const IndexedNodes nodes{ flow };
    core::Diagnostics errors;
    for (const auto [index, check] : core::indexed(flow.checks))
    {
        auto compiled = compileCheck(catalog, nodes, check, checkLocation(source, index));
        if (!compiled.has_value())
        {
            errors.append_range(std::move(compiled.error()));
        }
    }
    return errors;
}

} // namespace gfc::model
