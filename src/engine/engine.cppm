module;

#include "gfc/contracts.hpp"

/// Evaluation of flows: values, outputs and checks of every node (§6 of the architecture).
export module gfc.engine;

import std;
import gfc.core;
import gfc.expr;
import gfc.model;
import gfc.units;

export namespace gfc::engine {

/// A computed value with its type.
struct NamedValue
{
    std::string name;  ///< Value name or "pin.field".
    expr::Type type;   ///< Its type.
    expr::Value value; ///< Its value.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const NamedValue &) const = default;
};

/// The outcome of one check of a node.
struct CheckOutcome
{
    core::Severity severity{}; ///< Severity of the check.
    bool passed{};             ///< Whether the condition was true.
    std::string message;       ///< The formatted message (only for failed checks).

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const CheckOutcome &) const = default;
};

/// Everything computed for one node.
struct NodeResult
{
    std::string node;                 ///< Node id.
    std::vector<NamedValue> values;   ///< Named values, in definition order.
    std::vector<NamedValue> outputs;  ///< Output fields.
    std::vector<CheckOutcome> checks; ///< Check outcomes (empty if the node could not be evaluated).
    core::Diagnostics diagnostics;    ///< Evaluation errors (e.g. division by zero, unconnected input).

    /// @brief Checks whether the node was evaluated completely.
    /// @return true if all values and outputs could be computed.
    [[nodiscard]] bool complete() const noexcept
    {
        return !core::hasErrors(diagnostics);
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const NodeResult &) const = default;
};

/// The result of evaluating a flow.
struct Evaluation
{
    std::vector<NodeResult> nodes; ///< One result per node, in the order of `Flow::nodes`.

    /// @brief Looks up the result of a node.
    /// @param[in] id  the node id.
    /// @return the result of node @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<NodeResult> find(std::string_view id) const
    {
        return core::findFirst(nodes, id, &NodeResult::node);
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Evaluation &) const = default;
};

/// @brief Formats a value for display: "2 kW", "[L1 2 kW, L2 0 W, L3 2 kW]" or "true".
/// @param[in] type     the value's type.
/// @param[in] value    the value.
/// @param[in] catalog  units and index set labels.
/// @return the formatted value.
[[nodiscard]] std::string formatValue(const expr::Type & type, const expr::Value & value, const model::Catalog & catalog)
{
    const auto element = [&](double number)
    {
        if (type.category == expr::Category::BOOLEAN)
        {
            return std::string{ expr::isTrue(number) ? "true" : "false" };
        }
        return units::formatValue(number, type.dimension, type.kind, catalog.registry);
    };
    if (!type.index_set.has_value() || value.elements.size() == 1)
    {
        return value.elements.empty() ? std::string{ "?" } : element(value.elements.front());
    }
    const auto set = catalog.index_sets.find(*type.index_set);
    std::string text = "[";
    for (std::size_t index = 0; index < value.elements.size(); ++index)
    {
        if (index > 0)
        {
            text += ", ";
        }
        if (set != catalog.index_sets.end() && index < set->second.size())
        {
            text += set->second.at(index) + " ";
        }
        text += element(value.elements.at(index));
    }
    return text + "]";
}

} // namespace gfc::engine

namespace gfc::engine::detail {

/// @brief Identifies an output pin of a node in the output store.
struct PinKey
{
    std::string node; ///< Node id.
    std::string pin;  ///< Pin name.

    /// @brief Orders keys by node, then pin.
    /// @return the ordering of both keys.
    [[nodiscard]] auto operator<=>(const PinKey &) const = default;
};

/// @brief Output field values per output pin, filled while nodes are evaluated.
using OutputStore = std::map<PinKey, std::map<std::string, expr::Value, std::less<>>>;

/// What arrives at an input pin.
struct Arrival
{
    std::optional<expr::Value> value;        ///< The value of the linked output field, if there is one.
    std::optional<std::string> missing_from; ///< Id of the linked node whose outputs were not computed.
};

/// @brief Finds the value that arrives at an input pin.
/// @param[in] flow     the flow.
/// @param[in] outputs  the outputs of all nodes evaluated so far.
/// @param[in] input    the input pin.
/// @param[in] field    the field of the pin type.
/// @return the value of the linked output field; no value if the pin is not linked; `missing_from` if the
///         pin is linked but the linked node could not be evaluated.
[[nodiscard]] Arrival
    linkedValue(const model::Flow & flow, const OutputStore & outputs, const model::PinRef & input, std::string_view field)
{
    const auto link = std::ranges::find(flow.links, input, &model::Link::to);
    if (link == flow.links.end())
    {
        return { .value = std::nullopt, .missing_from = std::nullopt };
    }
    const auto pin = outputs.find(PinKey{ .node = link->from.node, .pin = link->from.pin });
    if (pin == outputs.end())
    {
        return { .value = std::nullopt, .missing_from = link->from.node };
    }
    const auto value = pin->second.find(field);
    GFC_ASSERT(value != pin->second.end()); // linked pins have equal pin types and outputs are published all or nothing
    return { .value = value->second, .missing_from = std::nullopt };
}

/// @brief Reports a linked input whose source could not be evaluated, once per pin.
/// @param[in]     node         the node with the input.
/// @param[in]     input        the input pin.
/// @param[in]     source       the id of the linked node that could not be evaluated.
/// @param[in,out] diagnostics  the node's diagnostics; the error is added unless the pin is already reported.
void reportMissingInput(const model::Node & node, const model::PinRef & input, std::string_view source, core::Diagnostics & diagnostics)
{
    const std::string pin = std::format("{}[{}]", input.pin, input.index);
    const std::string pointer = std::format("/inputs/{}", pin);
    if (std::ranges::contains(diagnostics,
                              pointer,
                              [](const core::Diagnostic & diagnostic)
                              {
                                  return diagnostic.location.pointer;
                              }))
    {
        return;
    }
    diagnostics.push_back(core::error({ .source = node.id, .pointer = pointer, .column = std::nullopt },
                                      std::format("input '{}' is not available: node '{}' could not be evaluated", pin, source)));
}

/// @brief Builds the environment of a node: parameters and the values arriving at its input pins.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow.
/// @param[in] node     the node.
/// @param[in] type     the node's type.
/// @param[in] outputs  the outputs of all nodes evaluated so far.
/// @param[out] missing  receives an error for every linked input whose source could not be evaluated.
/// @return the names and values visible to the node's formulas.
[[nodiscard]] expr::Environment inputEnvironment(const model::Catalog & catalog,
                                                 const model::Flow & flow,
                                                 const model::Node & node,
                                                 const model::NodeType & type,
                                                 const OutputStore & outputs,
                                                 core::Diagnostics & missing)
{
    expr::Environment environment;
    for (const model::Parameter & parameter : type.parameters)
    {
        const auto override_value = node.parameters.find(parameter.name);
        const double value = override_value == node.parameters.end() ? parameter.default_value.value : override_value->second.value.value;
        environment.values.insert_or_assign(parameter.name, expr::Value{ { value } });
    }
    for (const model::PinDeclaration & pin : type.pins)
    {
        if (pin.direction != model::Direction::INPUT)
        {
            continue;
        }
        const auto pin_type = catalog.findPinType(pin.type);
        GFC_ASSERT(pin_type.has_value()); // node types only contain pins of known types
        GFC_ASSERT(pin.count >= 1);       // the library decoder rejects empty pin groups
        for (const model::Field & field : pin_type->fields)
        {
            expr::GroupValue group;
            for (std::size_t index = 0; index < pin.count; ++index)
            {
                const model::PinRef input{ .node = node.id, .pin = pin.name, .index = index };
                Arrival arrival = linkedValue(flow, outputs, input, field.name);
                if (arrival.missing_from.has_value())
                {
                    reportMissingInput(node, input, *arrival.missing_from, missing);
                }
                group.push_back(std::move(arrival.value));
            }
            if (pin.count > 1)
            {
                environment.groups.insert_or_assign(std::format("{}[*].{}", pin.name, field.name), std::move(group));
            }
            else if (group.front().has_value())
            {
                environment.values.insert_or_assign(std::format("{}.{}", pin.name, field.name), std::move(*group.front()));
            }
        }
    }
    return environment;
}

/// @brief Broadcasts a scalar result to the size of its target type.
/// @param[in] value  the result.
/// @param[in] type   the target type.
/// @return @p value, repeated to `type.size` elements if it is a scalar.
[[nodiscard]] expr::Value shaped(expr::Value value, const expr::Type & type)
{
    if (value.elements.size() == 1 && type.size > 1)
    {
        value.elements.assign(type.size, value.elements.front());
    }
    return value;
}

/// @brief Builds the message of a failed check.
/// @param[in] check        the check.
/// @param[in] environment  the node's values.
/// @param[in] catalog      the loaded libraries (for units).
/// @return the message with every formula replaced by its formatted value ("?" if it fails).
[[nodiscard]] std::string formatMessage(const model::Check & check, const expr::Environment & environment, const model::Catalog & catalog)
{
    std::string message;
    for (const model::MessagePart & part : check.message)
    {
        if (const auto text = core::alternative<std::string>(part))
        {
            message += *text;
            continue;
        }
        const auto & formula = std::get<expr::CheckedExpression>(part);
        const auto value = expr::evaluate(formula, environment);
        message += value.has_value() ? formatValue(formula.type(), *value, catalog) : std::string{ "?" };
    }
    return message;
}

/// @brief Evaluates one node: values, then outputs, then checks.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow.
/// @param[in] node     the node.
/// @param[in,out] outputs  the outputs of all nodes evaluated so far; receives the node's outputs.
/// @return the node's values, outputs, check outcomes and errors.
[[nodiscard]] NodeResult
    evaluateNode(const model::Catalog & catalog, const model::Flow & flow, const model::Node & node, OutputStore & outputs)
{
    NodeResult result{ .node = node.id, .values = {}, .outputs = {}, .checks = {}, .diagnostics = {} };
    const auto type = catalog.findNodeType(node.type);
    if (!type.has_value())
    {
        result.diagnostics.push_back(
            core::error({ .source = node.id, .pointer = {}, .column = std::nullopt }, std::format("unknown node type '{}'", node.type)));
        return result;
    }

    // A linked input whose source could not be evaluated makes every total of this node wrong (e.g. a
    // distributor would silently leave out a consumer), so the node reports it and computes nothing.
    core::Diagnostics missing;
    expr::Environment environment = inputEnvironment(catalog, flow, node, *type, outputs, missing);
    if (!missing.empty())
    {
        result.diagnostics = std::move(missing);
        return result;
    }
    const auto run = [&](const model::Definition & definition, std::string_view section) -> std::optional<expr::Value>
    {
        auto value = expr::evaluate(definition.formula, environment);
        if (!value.has_value())
        {
            result.diagnostics.push_back(core::error(
                { .source = node.id, .pointer = std::format("/{}/{}", section, definition.target), .column = value.error().column },
                std::format("{}: {}", definition.target, value.error().message)));
            return std::nullopt;
        }
        return shaped(std::move(*value), definition.type);
    };

    for (const model::Definition & definition : type->values)
    {
        auto value = run(definition, "values");
        if (!value.has_value())
        {
            return result;
        }
        environment.values.insert_or_assign(definition.target, *value);
        result.values.push_back({ .name = definition.target, .type = definition.type, .value = std::move(*value) });
    }
    // A node publishes its outputs all or nothing: if one output field fails, linked nodes see the pin
    // as not computed instead of a pin with missing fields (found by the edit_session fuzz target).
    OutputStore computed;
    for (const model::Definition & definition : type->outputs)
    {
        auto value = run(definition, "outputs");
        if (!value.has_value())
        {
            return result;
        }
        result.outputs.push_back({ .name = definition.target, .type = definition.type, .value = *value });
        const std::size_t dot = definition.target.find('.');
        computed[PinKey{ .node = node.id, .pin = definition.target.substr(0, dot) }].insert_or_assign(definition.target.substr(dot + 1),
                                                                                                      *value);
        environment.values.insert_or_assign(definition.target, std::move(*value));
    }
    outputs.merge(computed);

    for (const model::Check & check : type->checks)
    {
        const auto condition = expr::evaluate(check.condition, environment);
        if (!condition.has_value())
        {
            result.diagnostics.push_back(core::error({ .source = node.id, .pointer = "/checks", .column = condition.error().column },
                                                     std::format("check '{}': {}", check.condition.source, condition.error().message)));
            continue;
        }
        const bool passed = expr::isTrue(condition->elements.front());
        result.checks.push_back({
            .severity = check.severity,
            .passed = passed,
            .message = passed ? std::string{} : formatMessage(check, environment, catalog),
        });
    }
    return result;
}

} // namespace gfc::engine::detail

export namespace gfc::engine {

/// @brief Evaluates every node of a flow in data-flow order. A node whose inputs could not be computed
/// reports an error; the other nodes are still evaluated.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     a flow built with the model's edit operations or `decodeFlow`.
/// @return the results, or an error if the flow's links contain a cycle or unknown nodes.
[[nodiscard]] std::expected<Evaluation, std::string> evaluate(const model::Catalog & catalog, const model::Flow & flow)
{
    const auto order = model::evaluationOrder(flow);
    if (!order.has_value())
    {
        return std::unexpected{ order.error() };
    }
    detail::OutputStore outputs;
    std::vector<NodeResult> results(flow.nodes.size());
    for (const std::size_t index : *order)
    {
        results.at(index) = detail::evaluateNode(catalog, flow, flow.nodes.at(index), outputs);
    }
    return Evaluation{ std::move(results) };
}

} // namespace gfc::engine
