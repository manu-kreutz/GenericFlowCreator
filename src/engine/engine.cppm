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

/// The outcome of one check of a node, a link or the flow.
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

/// Everything computed for one link with a type (a link without a type computes nothing).
struct LinkResult
{
    model::PinRef to;                 ///< The link's input pin, which identifies the link.
    std::string link;                 ///< The link as written in messages, e.g. "stage.supply -> main.outlets[0]".
    std::string type;                 ///< The link type id.
    std::string caption;              ///< The link type's caption with its formulas evaluated, e.g. "50 m".
    std::vector<NamedValue> values;   ///< Named values, in definition order.
    std::vector<CheckOutcome> checks; ///< Check outcomes (empty if the link could not be evaluated).
    core::Diagnostics diagnostics;    ///< Evaluation errors (e.g. division by zero, nothing arrives over the link).

    /// @brief Checks whether the link was evaluated completely.
    /// @return true if all values could be computed.
    [[nodiscard]] bool complete() const noexcept
    {
        return !core::hasErrors(diagnostics);
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const LinkResult &) const = default;
};

/// What the checks of the flow itself found.
struct FlowResult
{
    std::vector<CheckOutcome> checks; ///< Outcomes of the checks that could be evaluated, in flow order.
    core::Diagnostics diagnostics;    ///< Why the others could not be evaluated (e.g. a node does not exist).

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const FlowResult &) const = default;
};

/// The result of evaluating a flow.
struct Evaluation
{
    std::vector<NodeResult> nodes; ///< One result per node, in the order of `Flow::nodes`.
    std::vector<LinkResult> links; ///< One result per link with a type, in the order of `Flow::links`.
    FlowResult flow;               ///< The checks of the flow itself.

    /// @brief Looks up the result of a node.
    /// @param[in] id  the node id.
    /// @return the result of node @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<NodeResult> find(std::string_view id) const
    {
        return core::findFirst(nodes, id, &NodeResult::node);
    }

    /// @brief Looks up the result of a link with a type.
    /// @param[in] to  the link's input pin.
    /// @return the result of the link into @p to, or std::nullopt if there is none or it has no type.
    [[nodiscard]] core::OptionalRef<LinkResult> findLink(const model::PinRef & to) const
    {
        return core::findFirst(links, to, &LinkResult::to);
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
    constexpr std::string_view NO_VALUE = "?";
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
        return value.elements.empty() ? std::string{ NO_VALUE } : element(value.elements.front());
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

/// @brief The values of the fields of one pin, by field name.
using FieldValues = std::map<std::string, expr::Value, std::less<>>;

/// @brief Output field values per output pin, filled while nodes are evaluated.
using OutputStore = std::map<PinKey, FieldValues>;

/// @brief Identifies one input pin of a node: a pin name and the index within its group.
struct InputKey
{
    std::string pin;     ///< Pin name.
    std::size_t index{}; ///< Index within the pin group (0 for single pins).

    /// @brief Orders keys by pin, then index.
    /// @return the ordering of both keys.
    [[nodiscard]] auto operator<=>(const InputKey &) const = default;
};

/// What arrives at a linked input pin.
struct Arrival
{
    std::optional<FieldValues> fields;       ///< The fields of the linked output pin, if they were computed.
    std::optional<std::string> missing_from; ///< Id of the linked node whose outputs were not computed.
};

/// @brief What arrives at the linked input pins of one node; unlinked pins are not in the map.
using InputArrivals = std::map<InputKey, Arrival>;

/// The sections of a node type whose formulas define named results; used in error locations (LNG-016).
enum class Section : std::uint8_t
{
    VALUES,  ///< The named values.
    OUTPUTS, ///< The output fields.
};

/// @brief Names a section as it is written in library files.
/// @param[in] section  the section.
/// @return "values" or "outputs".
[[nodiscard]] constexpr std::string_view toString(Section section) noexcept
{
    if (section == Section::VALUES)
    {
        return "values";
    }
    return "outputs";
}

/// @brief Builds an error of a node or a link.
/// @param[in] owner    the node id, or the link as written in messages.
/// @param[in] pointer  where in the node or link the error is; empty for the whole node or link.
/// @param[in] column   the column in a formula, if the error refers to one.
/// @param[in] message  what is wrong.
/// @return the diagnostic.
[[nodiscard]] core::Diagnostic
    ruleError(std::string_view owner, std::string pointer, std::optional<std::size_t> column, std::string message)
{
    const core::Location location{ .source = std::string{ owner }, .pointer = std::move(pointer), .column = column };
    return core::error(location, std::move(message));
}

/// @brief Writes why a check could not be evaluated.
/// @param[in] condition  the condition of the check, which tells the user which check it is.
/// @param[in] reason     what is wrong.
/// @return the message.
[[nodiscard]] std::string checkProblem(std::string_view condition, std::string_view reason)
{
    return std::format("check '{}': {}", condition, reason);
}

/// @brief The links into every node by node id, as indices into `Flow::links`. A view of the flow (D-18).
using IncomingLinks = std::map<std::string_view, std::vector<std::size_t>>;

/// @brief Groups the links of a flow by the node they lead to, so evaluating a node does not search all links.
/// @param[in] flow  the flow; it must outlive the result.
/// @return the links into every node that has any.
[[nodiscard]] IncomingLinks incomingLinks(const model::Flow & flow)
{
    IncomingLinks incoming;
    for (const auto [index, link] : core::indexed(flow.links))
    {
        incoming[link.to.node].push_back(index);
    }
    return incoming;
}

/// The flow being evaluated: what stays the same for all of its nodes and links. A view (D-18) of the flow,
/// which outlives it.
class EvaluatedFlow
{
public:
    /// @brief Prepares the evaluation of a flow.
    /// @param[in] flow  the flow.
    explicit EvaluatedFlow(const model::Flow & flow) :
        _links(flow.links),
        _nodes(flow),
        _incoming(incomingLinks(flow))
    {}

    /// @brief The nodes by id.
    /// @return the indexed nodes.
    [[nodiscard]] const model::IndexedNodes & nodes() const noexcept
    {
        return _nodes;
    }

    /// @brief The links into a node.
    /// @param[in] node  the node id.
    /// @return a view of the links, in flow order; empty if no link leads to the node.
    [[nodiscard]] auto linksInto(std::string_view node) const
    {
        const auto found = _incoming.find(node);
        const std::span<const std::size_t> indices = found == _incoming.end() ? std::span<const std::size_t>{} : found->second;
        const auto link_at = [links = _links](std::size_t index) -> const model::Link &
        {
            return links.at(index);
        };
        return indices | std::views::transform(link_at);
    }

private:
    std::span<const model::Link> _links; ///< The links of the flow.
    model::IndexedNodes _nodes;          ///< The nodes of the flow by id.
    IncomingLinks _incoming;             ///< The links into every node.
};

/// @brief Collects what arrives at the input pins of a node over its links.
/// @param[in] flow     the evaluated flow.
/// @param[in] outputs  the outputs of all nodes evaluated so far.
/// @param[in] node     the node id.
/// @return one arrival per linked input pin of @p node.
[[nodiscard]] InputArrivals arrivalsAt(const EvaluatedFlow & flow, const OutputStore & outputs, std::string_view node)
{
    InputArrivals arrivals;
    for (const model::Link & link : flow.linksInto(node))
    {
        const PinKey source{ .node = link.from.node, .pin = link.from.pin };
        const auto pin = outputs.find(source);
        Arrival arrival = pin == outputs.end() ? Arrival{ .fields = std::nullopt, .missing_from = link.from.node }
                                               : Arrival{ .fields = pin->second, .missing_from = std::nullopt };
        InputKey input{ .pin = link.to.pin, .index = link.to.index };
        arrivals.insert_or_assign(std::move(input), std::move(arrival));
    }
    return arrivals;
}

/// @brief Builds the error of a linked input whose source could not be evaluated.
/// @param[in] node    the node id.
/// @param[in] input   the input pin.
/// @param[in] source  the id of the linked node that could not be evaluated.
/// @return the diagnostic.
[[nodiscard]] core::Diagnostic missingInput(std::string_view node, const InputKey & input, std::string_view source)
{
    const std::string pin = std::format("{}[{}]", input.pin, input.index);
    std::string pointer = std::format("/inputs/{}", pin);
    std::string message = std::format("input '{}' is not available: node '{}' could not be evaluated", pin, source);
    return ruleError(node, std::move(pointer), std::nullopt, std::move(message));
}

/// @brief Reports every linked input of a node whose source could not be evaluated.
/// @param[in] node      the node.
/// @param[in] type      the node's type.
/// @param[in] arrivals  what arrives at the node's inputs.
/// @return one error per such input pin, in declaration order.
[[nodiscard]] core::Diagnostics missingInputs(const model::Node & node, const model::NodeType & type, const InputArrivals & arrivals)
{
    core::Diagnostics missing;
    for (const model::PinDeclaration & pin : type.pins)
    {
        for (const std::size_t index : std::views::iota(std::size_t{ 0 }, pin.count))
        {
            const InputKey input{ .pin = pin.name, .index = index };
            const auto arrival = arrivals.find(input);
            if (arrival != arrivals.end() && arrival->second.missing_from.has_value())
            {
                missing.push_back(missingInput(node.id, input, *arrival->second.missing_from));
            }
        }
    }
    return missing;
}

/// @brief The value of a parameter of a node or a link: its own value, else the default.
/// @param[in] values     the node's or link's parameter values.
/// @param[in] parameter  the parameter.
/// @return the value as a scalar.
[[nodiscard]] expr::Value parameterValue(const model::ParameterValues & values, const model::Parameter & parameter)
{
    const auto override_value = values.find(parameter.name);
    const double value = override_value == values.end() ? parameter.default_value.value : override_value->second.value.value;
    return expr::Value{ { value } };
}

/// @brief Builds the values of the parameters of a node or a link: its own value, else the default.
/// @param[in] values      the node's or link's parameter values.
/// @param[in] parameters  the parameters of its type.
/// @return an environment with one scalar per parameter.
[[nodiscard]] expr::Environment parameterEnvironment(const model::ParameterValues & values, std::span<const model::Parameter> parameters)
{
    expr::Environment environment;
    for (const model::Parameter & parameter : parameters)
    {
        environment.values.insert_or_assign(parameter.name, parameterValue(values, parameter));
    }
    return environment;
}

/// @brief Finds the value of a field that arrives at an input pin.
/// @param[in] arrivals  what arrives at the node's inputs.
/// @param[in] input     the input pin.
/// @param[in] field     the field name.
/// @return the value, or std::nullopt if the pin is not linked or its source was not computed.
[[nodiscard]] std::optional<expr::Value> arrivedValue(const InputArrivals & arrivals, const InputKey & input, std::string_view field)
{
    const auto arrival = arrivals.find(input);
    if (arrival == arrivals.end() || !arrival->second.fields.has_value())
    {
        return std::nullopt;
    }
    const FieldValues & fields = *arrival->second.fields;
    const auto value = fields.find(field);
    GFC_ASSERT(value != fields.end()); // linked pins have equal pin types and outputs are published all or nothing
    return value->second;
}

/// @brief Makes the fields arriving at an input pin visible to formulas: as "pin.field" for a single pin
/// (only if linked), as the group "pin[*].field" for a pin group.
/// @param[in] catalog          the loaded libraries.
/// @param[in] pin              the input pin.
/// @param[in] arrivals         what arrives at the node's inputs.
/// @param[in,out] environment  receives the fields.
void addInputFields(const model::Catalog & catalog,
                    const model::PinDeclaration & pin,
                    const InputArrivals & arrivals,
                    expr::Environment & environment)
{
    const auto pin_type = catalog.findPinType(pin.type);
    GFC_ASSERT(pin_type.has_value()); // node types only contain pins of known types
    GFC_ASSERT(pin.count >= 1);       // the library decoder rejects empty pin groups
    for (const model::Field & field : pin_type->fields)
    {
        const auto value_at = [&](std::size_t index)
        {
            const InputKey input{ .pin = pin.name, .index = index };
            return arrivedValue(arrivals, input, field.name);
        };
        auto group = std::views::iota(std::size_t{ 0 }, pin.count) | std::views::transform(value_at) | std::ranges::to<expr::GroupValue>();
        if (model::pinKind(pin.count) == model::PinKind::GROUP)
        {
            environment.groups.insert_or_assign(std::format("{}[*].{}", pin.name, field.name), std::move(group));
        }
        else if (group.front().has_value())
        {
            environment.values.insert_or_assign(std::format("{}.{}", pin.name, field.name), std::move(*group.front()));
        }
    }
}

/// @brief Builds the environment of a node: parameters and the values arriving at its input pins.
/// @param[in] catalog   the loaded libraries.
/// @param[in] node      the node.
/// @param[in] type      the node's type.
/// @param[in] arrivals  what arrives at the node's inputs.
/// @return the names and values visible to the node's formulas, or an error for every linked input whose
///         source could not be evaluated.
[[nodiscard]] std::expected<expr::Environment, core::Diagnostics>
    nodeEnvironment(const model::Catalog & catalog, const model::Node & node, const model::NodeType & type, const InputArrivals & arrivals)
{
    // A linked input whose source could not be evaluated makes every total of this node wrong (e.g. a
    // distributor would silently leave out a consumer), so the node reports it and computes nothing.
    core::Diagnostics missing = missingInputs(node, type, arrivals);
    if (!missing.empty())
    {
        return std::unexpected{ std::move(missing) };
    }
    expr::Environment environment = parameterEnvironment(node.parameters, type.parameters);
    const auto is_input = [](const model::PinDeclaration & pin)
    {
        return pin.direction == model::Direction::INPUT;
    };
    for (const model::PinDeclaration & pin : type.pins | std::views::filter(is_input))
    {
        addInputFields(catalog, pin, arrivals, environment);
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

/// @brief Builds the text of a check message or a caption.
/// @param[in] parts        the text and formula parts.
/// @param[in] environment  the node's or link's values.
/// @param[in] catalog      the loaded libraries (for units).
/// @return the text with every formula replaced by its formatted value ("?" if it fails).
[[nodiscard]] std::string
    formatMessage(std::span<const model::MessagePart> parts, const expr::Environment & environment, const model::Catalog & catalog)
{
    constexpr std::string_view NO_VALUE = "?";
    std::string message;
    for (const model::MessagePart & part : parts)
    {
        if (const auto text = core::alternative<std::string>(part))
        {
            message += *text;
            continue;
        }
        const auto & formula = std::get<expr::CheckedExpression>(part);
        const auto value = expr::evaluate(formula, environment);
        message += value.has_value() ? formatValue(formula.type(), *value, catalog) : std::string{ NO_VALUE };
    }
    return message;
}

/// @brief Evaluates the formula of a named value or an output field.
/// @param[in] definition   the definition.
/// @param[in] section      the section the definition belongs to, for the error location.
/// @param[in] environment  the node's values so far.
/// @param[in] node         the node id, for the error location.
/// @return the value in the shape of the definition's type, or the error.
[[nodiscard]] std::expected<expr::Value, core::Diagnostic>
    evaluateDefinition(const model::Definition & definition, Section section, const expr::Environment & environment, std::string_view node)
{
    auto value = expr::evaluate(definition.formula, environment);
    if (!value.has_value())
    {
        std::string pointer = std::format("/{}/{}", toString(section), definition.target);
        std::string message = std::format("{}: {}", definition.target, value.error().message);
        return std::unexpected{ ruleError(node, std::move(pointer), value.error().column, std::move(message)) };
    }
    return shaped(std::move(*value), definition.type);
}

/// @brief Names the owner of a node result in error locations.
/// @param[in] result  the result.
/// @return the node id.
[[nodiscard]] std::string_view ownerOf(const NodeResult & result) noexcept
{
    return result.node;
}

/// @brief Names the owner of a link result in error locations.
/// @param[in] result  the result.
/// @return the link as written in messages.
[[nodiscard]] std::string_view ownerOf(const LinkResult & result) noexcept
{
    return result.link;
}

/// The result of a node or a link: named values, check outcomes and errors, and an owner for error locations.
template<typename T>
concept RulesResult = requires(T & result) {
    { result.values } -> std::same_as<std::vector<NamedValue> &>;
    { result.checks } -> std::same_as<std::vector<CheckOutcome> &>;
    { result.diagnostics } -> std::same_as<core::Diagnostics &>;
    { ownerOf(result) } -> std::convertible_to<std::string_view>;
};

/// @brief Evaluates the named values of a node or a link in definition order.
/// @param[in] values           the definitions of the values.
/// @param[in,out] environment  the node's or link's values; receives each value for the later formulas.
/// @param[in,out] result       receives the values, or the error of the first value that fails.
/// @return true if every value was computed.
[[nodiscard]] bool evaluateValues(std::span<const model::Definition> values, expr::Environment & environment, RulesResult auto & result)
{
    for (const model::Definition & definition : values)
    {
        auto value = evaluateDefinition(definition, Section::VALUES, environment, ownerOf(result));
        if (!value.has_value())
        {
            result.diagnostics.push_back(std::move(value.error()));
            return false;
        }
        environment.values.insert_or_assign(definition.target, *value);
        result.values.push_back({ .name = definition.target, .type = definition.type, .value = std::move(*value) });
    }
    return true;
}

/// @brief Stores the value of an output field under its pin.
/// @param[in,out] store    the output store.
/// @param[in] node         the node id.
/// @param[in] definition   the definition of the output field; its target is "pin.field".
/// @param[in] value        the value.
void storeOutput(OutputStore & store, std::string_view node, const model::Definition & definition, const expr::Value & value)
{
    const std::string_view target = definition.target;
    const std::size_t dot = target.find('.');
    const std::string_view pin = target.substr(0, dot);
    const std::string_view field = target.substr(dot + 1);
    const PinKey key{ .node = std::string{ node }, .pin = std::string{ pin } };
    store[key].insert_or_assign(std::string{ field }, value);
}

/// @brief Evaluates the output fields of a node.
///
/// A node publishes its outputs all or nothing: if one output field fails, linked nodes see the pin
/// as not computed instead of a pin with missing fields (found by the edit_session fuzz target).
/// @param[in] type             the node's type.
/// @param[in,out] environment  the node's values; receives each output field for the checks.
/// @param[in,out] result       receives the output fields, or the error of the first one that fails.
/// @return the node's outputs by pin, or std::nullopt if a field failed.
[[nodiscard]] std::optional<OutputStore> evaluateOutputs(const model::NodeType & type, expr::Environment & environment, NodeResult & result)
{
    OutputStore computed;
    for (const model::Definition & definition : type.outputs)
    {
        auto value = evaluateDefinition(definition, Section::OUTPUTS, environment, result.node);
        if (!value.has_value())
        {
            result.diagnostics.push_back(std::move(value.error()));
            return std::nullopt;
        }
        result.outputs.push_back({ .name = definition.target, .type = definition.type, .value = *value });
        storeOutput(computed, result.node, definition, *value);
        environment.values.insert_or_assign(definition.target, std::move(*value));
    }
    return computed;
}

/// @brief Evaluates one check.
/// @param[in] catalog      the loaded libraries (for units in messages).
/// @param[in] check        the check.
/// @param[in] environment  the values its formulas see.
/// @return whether it passed, with the message if not, or why its condition could not be evaluated.
[[nodiscard]] std::expected<CheckOutcome, expr::FormulaError>
    evaluateCheck(const model::Catalog & catalog, const model::Check & check, const expr::Environment & environment)
{
    const auto to_outcome = [&](const expr::Value & condition)
    {
        const bool passed = expr::isTrue(condition.elements.front());
        std::string message = passed ? std::string{} : formatMessage(check.message, environment, catalog);
        return CheckOutcome{ .severity = check.severity, .passed = passed, .message = std::move(message) };
    };
    return expr::evaluate(check.condition, environment).transform(to_outcome);
}

/// @brief Evaluates the checks of a node or a link.
/// @param[in] catalog      the loaded libraries (for units in messages).
/// @param[in] checks       the checks.
/// @param[in] environment  the node's or link's values (and a node's outputs).
/// @param[in,out] result   receives one outcome per check, or an error if a condition fails.
void evaluateChecks(const model::Catalog & catalog,
                    std::span<const model::Check> checks,
                    const expr::Environment & environment,
                    RulesResult auto & result)
{
    for (const model::Check & check : checks)
    {
        auto outcome = evaluateCheck(catalog, check, environment);
        if (!outcome.has_value())
        {
            std::string message = checkProblem(check.condition.source, outcome.error().message);
            result.diagnostics.push_back(ruleError(ownerOf(result), "/checks", outcome.error().column, std::move(message)));
            continue;
        }
        result.checks.push_back(std::move(*outcome));
    }
}

/// @brief Evaluates one node: values, then outputs, then checks.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the evaluated flow.
/// @param[in] node     the node.
/// @param[in,out] outputs  the outputs of all nodes evaluated so far; receives the node's outputs.
/// @return the node's values, outputs, check outcomes and errors.
[[nodiscard]] NodeResult
    evaluateNode(const model::Catalog & catalog, const EvaluatedFlow & flow, const model::Node & node, OutputStore & outputs)
{
    NodeResult result{ .node = node.id, .values = {}, .outputs = {}, .checks = {}, .diagnostics = {} };
    const auto type = catalog.findNodeType(node.type);
    if (!type.has_value())
    {
        std::string message = std::format("unknown node type '{}'", node.type);
        result.diagnostics.push_back(ruleError(node.id, {}, std::nullopt, std::move(message)));
        return result;
    }
    const InputArrivals arrivals = arrivalsAt(flow, outputs, node.id);
    auto environment = nodeEnvironment(catalog, node, *type, arrivals);
    if (!environment.has_value())
    {
        result.diagnostics = std::move(environment.error());
        return result;
    }
    if (!evaluateValues(type->values, *environment, result))
    {
        return result;
    }
    auto computed = evaluateOutputs(*type, *environment, result);
    if (!computed.has_value())
    {
        return result;
    }
    outputs.merge(*computed);
    evaluateChecks(catalog, type->checks, *environment, result);
    return result;
}

/// @brief Builds the environment of a link: its parameters and the fields that travel over it, by their
/// plain names.
/// @param[in] link     the link.
/// @param[in] type     the link's type.
/// @param[in] fields   the fields of the linked output pin.
/// @return the names and values visible to the link's formulas.
[[nodiscard]] expr::Environment linkEnvironment(const model::Link & link, const model::LinkType & type, const FieldValues & fields)
{
    expr::Environment environment = parameterEnvironment(link.parameters, type.parameters);
    for (const auto & [name, value] : fields)
    {
        environment.values.insert_or_assign(name, value);
    }
    return environment;
}

/// @brief Evaluates one link with a type: its values, then its checks, from the fields its source node
/// computed for the linked output pin.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the evaluated flow.
/// @param[in] link     the link; it has a type.
/// @param[in] outputs  the outputs of all nodes.
/// @return the link's values, check outcomes and errors.
[[nodiscard]] LinkResult
    evaluateLink(const model::Catalog & catalog, const EvaluatedFlow & flow, const model::Link & link, const OutputStore & outputs)
{
    GFC_ASSERT(link.typed());
    LinkResult result;
    result.to = link.to;
    result.link = model::linkName(catalog, flow.nodes(), link);
    result.type = link.type;
    const auto type = catalog.findLinkType(link.type);
    if (!type.has_value())
    {
        std::string message = std::format("unknown link type '{}'", link.type);
        result.diagnostics.push_back(ruleError(result.link, {}, std::nullopt, std::move(message)));
        return result;
    }
    const auto fields = outputs.find(PinKey{ .node = link.from.node, .pin = link.from.pin });
    if (fields == outputs.end())
    {
        std::string message = std::format("nothing arrives over the link: node '{}' could not be evaluated", link.from.node);
        result.diagnostics.push_back(ruleError(result.link, {}, std::nullopt, std::move(message)));
        return result;
    }
    expr::Environment environment = linkEnvironment(link, *type, fields->second);
    const bool valued = evaluateValues(type->values, environment, result);
    // The caption is shown even if a value failed: its formulas show "?" for what is missing.
    result.caption = formatMessage(type->caption, environment, catalog);
    if (!valued)
    {
        return result;
    }
    evaluateChecks(catalog, type->checks, environment, result);
    return result;
}

/// @brief Looks up what a check of the flow names: a parameter, a value or an output field of a node.
/// @param[in] catalog    the loaded libraries.
/// @param[in] nodes      the nodes of the flow.
/// @param[in] results    the results of the nodes, in flow order.
/// @param[in] reference  the name, e.g. `main.P`; it was checked when the formula was compiled.
/// @return the value, or std::nullopt if the node could not be evaluated that far.
[[nodiscard]] std::optional<expr::Value> valueOf(const model::Catalog & catalog,
                                                 const model::IndexedNodes & nodes,
                                                 std::span<const NodeResult> results,
                                                 const expr::Reference & reference)
{
    const auto position = nodes.findPosition(reference.name);
    GFC_ASSERT(position.has_value() && reference.field.has_value()); // compileCheck rejects other names
    const model::Node & node = nodes.all().at(*position);
    const auto type = catalog.findNodeType(node.type);
    GFC_ASSERT(type.has_value()); // compileCheck finds the name in the node's type
    if (const auto parameter = type->findParameter(*reference.field))
    {
        return parameterValue(node.parameters, *parameter);
    }
    const NodeResult & result = results.at(*position);
    for (const std::span<const NamedValue> values : { std::span{ result.values }, std::span{ result.outputs } })
    {
        if (const auto found = core::findFirst(values, *reference.field, &NamedValue::name))
        {
            return found->value;
        }
    }
    return std::nullopt;
}

/// Looks up the value of a name in a check of the flow; std::nullopt if it was not computed.
using ValueLookup = std::function_ref<std::optional<expr::Value>(const expr::Reference &)>;

/// @brief Makes the values a formula names visible to it.
/// @param[in] formula          the formula.
/// @param[in] value_of         looks up the values.
/// @param[in,out] environment  receives the values.
/// @return nothing, or the first node whose value was not computed.
[[nodiscard]] std::expected<void, expr::FormulaError>
    addNamedValues(const expr::CheckedExpression & formula, ValueLookup value_of, expr::Environment & environment)
{
    for (const expr::Node & node : formula.syntax.nodes)
    {
        const auto reference = core::alternative<expr::Reference>(node.content);
        if (!reference.has_value() || !reference->field.has_value()) // a name without a field is an index set
        {
            continue;
        }
        auto value = value_of(*reference);
        if (!value.has_value())
        {
            std::string message = std::format("node '{}' could not be evaluated", reference->name);
            return std::unexpected{ expr::FormulaError{ .message = std::move(message), .column = node.column } };
        }
        environment.values.insert_or_assign(expr::keyOf(*reference), std::move(*value));
    }
    return {};
}

/// @brief Builds the values the formulas of a check of the flow see. A value that only the message names may be
/// missing; the message then shows "?" for it.
/// @param[in] check     the compiled check.
/// @param[in] value_of  looks up the values.
/// @return the values, or the first node the condition needs whose value was not computed.
[[nodiscard]] std::expected<expr::Environment, expr::FormulaError> checkEnvironment(const model::Check & check, ValueLookup value_of)
{
    expr::Environment environment;
    for (const model::MessagePart & part : check.message)
    {
        if (const auto formula = core::alternative<expr::CheckedExpression>(part))
        {
            std::ignore = addNamedValues(*formula, value_of, environment);
        }
    }
    const auto complete = [&environment]
    {
        return std::move(environment);
    };
    return addNamedValues(check.condition, value_of, environment).transform(complete);
}

/// @brief Evaluates the checks of the flow itself. Their formulas are compiled for the nodes the flow has now, so a
/// check whose node was deleted reports that, and works again when the node is back.
/// @param[in] catalog  the loaded libraries.
/// @param[in] checks   the checks as they are written in the flow.
/// @param[in] nodes    the nodes of the flow.
/// @param[in] results  the results of the nodes, in flow order.
/// @return one outcome or at least one error per check.
[[nodiscard]] FlowResult evaluateFlowChecks(const model::Catalog & catalog,
                                            std::span<const model::FlowCheck> checks,
                                            const model::IndexedNodes & nodes,
                                            std::span<const NodeResult> results)
{
    const auto value_of = [&](const expr::Reference & reference)
    {
        return valueOf(catalog, nodes, results, reference);
    };
    FlowResult result;
    for (const auto [index, written] : core::indexed(checks))
    {
        const core::Location location = model::checkLocation({}, index);
        const auto check = model::compileCheck(catalog, nodes, written, location);
        if (!check.has_value())
        {
            for (const core::Diagnostic & error : check.error())
            {
                result.diagnostics.push_back(core::error(error.location, checkProblem(written.condition, error.message)));
            }
            continue;
        }
        const auto evaluate = [&](const expr::Environment & environment)
        {
            return evaluateCheck(catalog, *check, environment);
        };
        auto outcome = checkEnvironment(*check, value_of).and_then(evaluate);
        if (!outcome.has_value())
        {
            core::Location condition = location.child("condition").at(outcome.error().column);
            result.diagnostics.push_back(core::error(std::move(condition), checkProblem(written.condition, outcome.error().message)));
            continue;
        }
        result.checks.push_back(std::move(*outcome));
    }
    return result;
}

} // namespace gfc::engine::detail

export namespace gfc::engine {

/// @brief Evaluates every node of a flow in data-flow order, then every link with a type, then the checks of the
/// flow. A node whose inputs could not be computed reports an error; the other nodes are still evaluated.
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
    const detail::EvaluatedFlow evaluated{ flow };
    detail::OutputStore outputs;
    std::vector<NodeResult> results(flow.nodes.size());
    for (const std::size_t index : *order)
    {
        results.at(index) = detail::evaluateNode(catalog, evaluated, flow.nodes.at(index), outputs);
    }
    std::vector<LinkResult> links;
    for (const model::Link & link : flow.links | std::views::filter(&model::Link::typed))
    {
        links.push_back(detail::evaluateLink(catalog, evaluated, link, outputs));
    }
    FlowResult checks = detail::evaluateFlowChecks(catalog, flow.checks, evaluated.nodes(), results);
    return Evaluation{ .nodes = std::move(results), .links = std::move(links), .flow = std::move(checks) };
}

} // namespace gfc::engine
