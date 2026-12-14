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

/// Refers to one pin of a node: "node.pin" or "node.pin[index]" for pin groups.
struct PinRef
{
    std::string node;    ///< Node id.
    std::string pin;     ///< Pin name.
    std::size_t index{}; ///< Index within the pin group (0 for single pins).

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const PinRef &) const = default;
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

/// The document a user edits and saves. A regular value type: every edit produces a new flow, so
/// undo/redo is a list of flows.
struct Flow
{
    std::vector<std::string> libraries; ///< Ids of the libraries the flow needs.
    std::vector<Node> nodes;            ///< Nodes.
    std::vector<Link> links;            ///< Links.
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

} // namespace gfc::model
