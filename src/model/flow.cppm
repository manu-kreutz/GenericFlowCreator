export module gfc.model:flow;

import std;
import gfc.core;
import gfc.data;
import gfc.units;
import :definitions;

export namespace gfc::model {

/// A parameter value set on a node, with the text it was written as (kept for saving).
struct ParameterValue
{
    units::Quantity value; ///< The parsed value.
    std::string text;      ///< The text, e.g. "2 kW".

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const ParameterValue &) const = default;
};

/// The parameter values of a node or a link by name; only values that differ from the defaults.
using ParameterValues = std::map<std::string, ParameterValue, std::less<>>;

/// An instance of a node type in a flow. Only parameters that differ from the defaults are stored.
struct Node
{
    std::string id;             ///< Unique id within the flow.
    std::string type;           ///< Node type id.
    std::string label;          ///< Display label (may be empty).
    ParameterValues parameters; ///< Parameter overrides.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Node &) const = default;
};

/// @brief The name under which a node is shown to users: its label, or its id if it has none.
/// @param[in] node  the node.
/// @return the name.
[[nodiscard]] std::string displayName(const Node & node)
{
    return node.label.empty() ? node.id : node.label;
}

/// Refers to one pin of a node: "node.pin" or "node.pin[index]" for pin groups.
struct PinRef
{
    std::string node;    ///< Node id.
    std::string pin;     ///< Pin name.
    std::size_t index{}; ///< Index within the pin group (0 for single pins).

    /// @brief Orders pins by node, name and index.
    /// @return the ordering of both pins.
    [[nodiscard]] auto operator<=>(const PinRef &) const = default;
};

/// @brief Formats a pin reference as it is written in flow files.
/// @param[in] ref   the pin reference.
/// @param[in] kind  whether the pin belongs to a group (then the index is always written).
/// @return the textual form of @p ref: "node.pin" for a single pin, "node.pin[i]" for a pin of a group.
[[nodiscard]] std::string toString(const PinRef & ref, PinKind kind)
{
    if (kind == PinKind::GROUP)
    {
        return std::format("{}.{}[{}]", ref.node, ref.pin, ref.index);
    }
    return std::format("{}.{}", ref.node, ref.pin);
}

/// @brief Parses "node.pin" or "node.pin[index]".
/// @param[in] text  the reference text.
/// @return the pin reference, or std::nullopt if the text is malformed.
[[nodiscard]] std::optional<PinRef> parsePinRef(std::string_view text)
{
    const std::size_t dot = text.find('.');
    if (dot == std::string_view::npos || dot == 0)
    {
        return std::nullopt;
    }
    PinRef ref{ .node = std::string{ text.substr(0, dot) }, .pin = {}, .index = 0 };
    std::string_view pin = text.substr(dot + 1);
    if (pin.ends_with(']'))
    {
        const std::size_t open = pin.find('[');
        if (open == std::string_view::npos)
        {
            return std::nullopt;
        }
        // The index is the text between '[' and the final ']': it starts after '[' and is two characters
        // shorter than the rest from '[' on.
        const std::string_view index_text = pin.substr(open + 1, pin.size() - open - 2);
        const std::optional<std::size_t> index = core::parseWholeNumber<std::size_t>(index_text);
        if (!index.has_value())
        {
            return std::nullopt;
        }
        ref.index = *index;
        pin = pin.substr(0, open);
    }
    if (pin.empty() || pin.contains('.') || pin.contains('['))
    {
        return std::nullopt;
    }
    ref.pin = std::string{ pin };
    return ref;
}

/// A connection from an output pin to an input pin (the data flows from `from` to `to`). An input pin takes
/// one link only, so `to` identifies the link within its flow.
///
/// A link may have a type (a `LinkType`, e.g. a cable); then it has parameters and its own values and
/// checks. A link without a type (empty `type`) only connects its pins.
struct Link
{
    PinRef from;                ///< Output pin.
    PinRef to;                  ///< Input pin.
    std::string type;           ///< Link type id; empty for a link without a type.
    std::string label;          ///< Display label (may be empty).
    ParameterValues parameters; ///< Parameter overrides (only for a link with a type).

    /// @brief Tells whether the link has a type.
    /// @return true if `type` names a link type.
    [[nodiscard]] bool typed() const noexcept
    {
        return !type.empty();
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Link &) const = default;
};

/// A rule for the whole flow, e.g. "the plan needs at most 40 kW". It is kept as written, because whether its
/// formulas fit depends on the nodes: `compileCheck` finds that out for the flow as it is now.
struct FlowCheck
{
    std::string condition;                             ///< The condition, e.g. "sum(main.P) <= 40 kW".
    core::Severity severity{ DEFAULT_CHECK_SEVERITY }; ///< Severity reported when the condition is false.
    std::string message;                               ///< Message for that case, with formulas in braces.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const FlowCheck &) const = default;
};

/// The document a user edits and saves. A regular value type: every edit produces a new flow, so
/// undo and redo can store what changed between two flows.
struct Flow
{
    std::string schema;                 ///< Address of the JSON schema the document names (`$schema`); empty for none.
    std::vector<std::string> libraries; ///< Ids of the libraries the flow needs.
    std::vector<Node> nodes;            ///< Nodes.
    std::vector<Link> links;            ///< Links.
    std::vector<FlowCheck> checks;      ///< Rules for the whole flow.
    data::Value layout;                 ///< Front-end data (positions, …), stored but never interpreted by the model.

    /// @brief Looks up a node.
    /// @param[in] id  the node id.
    /// @return the node with id @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Node> findNode(std::string_view id) const
    {
        return core::findFirst(nodes, id, &Node::id);
    }

    /// @brief Looks up a link by its input pin.
    /// @param[in] to  the input pin.
    /// @return the link that ends at @p to, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Link> findLink(const PinRef & to) const
    {
        return core::findFirst(links, to, &Link::to);
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Flow &) const = default;
};

/// @brief Something that finds the nodes of a flow by id: the flow itself, or an index for many lookups.
template<typename T>
concept NodeFinder = requires(const T & nodes, std::string_view id) {
    { nodes.findNode(id) } -> std::same_as<core::OptionalRef<Node>>;
};

/// The nodes of a flow with an index by id, for code that looks up many of them. A view of the flow (D-18): it
/// must not outlive the flow, and the nodes must not change.
class IndexedNodes
{
public:
    /// @brief Indexes the nodes of a flow.
    /// @param[in] flow  the flow.
    explicit IndexedNodes(const Flow & flow) :
        _nodes(flow.nodes),
        _positions(flow.nodes, &Node::id)
    {}

    /// @brief Looks up a node.
    /// @param[in] id  the node id.
    /// @return the node with id @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Node> findNode(std::string_view id) const
    {
        const auto position = findPosition(id);
        if (!position.has_value())
        {
            return std::nullopt;
        }
        return _nodes.at(*position);
    }

    /// @brief Looks up the position of a node, e.g. to find what belongs to it in a list of the same order.
    /// @param[in] id  the node id.
    /// @return the index into `Flow::nodes`, or std::nullopt.
    [[nodiscard]] std::optional<std::size_t> findPosition(std::string_view id) const
    {
        return _positions.find(id);
    }

    /// @brief All nodes.
    /// @return the nodes in flow order.
    [[nodiscard]] std::span<const Node> all() const noexcept
    {
        return _nodes;
    }

private:
    std::span<const Node> _nodes;                     ///< The nodes.
    core::PositionIndex<std::string_view> _positions; ///< Position of every node by its id.
};

static_assert(NodeFinder<Flow> && NodeFinder<IndexedNodes>);

} // namespace gfc::model
