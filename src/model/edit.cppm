export module gfc.model:edit;

import std;
import gfc.core;
import gfc.expr;
import gfc.units;
import :definitions;
import :flow;

export namespace gfc::model {

/// @brief An edited flow, or the reason why the edit was refused.
using EditResult = std::expected<Flow, std::string>;

/// A parameter value as the user typed it. A struct, so call sites name both strings
/// (`{ .name = "P", .text = "2 kW" }`) and cannot swap them.
struct ParameterInput
{
    std::string name; ///< The parameter name, e.g. "P".
    std::string text; ///< The value text, e.g. "2 kW".
};

/// Two nodes of a flow for a reachability question. A struct, so call sites name both ids
/// (`{ .start = "a", .target = "b" }`) and cannot swap them.
struct NodePath
{
    std::string start;  ///< The id of the node to start from.
    std::string target; ///< The id of the node to search for.
};

/// @brief Resolves a pin reference against a flow and a catalog.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow containing the node.
/// @param[in] ref      the pin reference.
/// @return a copy of the pin declaration, or why the reference is invalid.
[[nodiscard]] std::expected<PinDeclaration, std::string> resolvePin(const Catalog & catalog, const Flow & flow, const PinRef & ref)
{
    const auto node = flow.findNode(ref.node);
    if (!node.has_value())
    {
        return std::unexpected{ std::format("unknown node '{}'", ref.node) };
    }
    const auto type = catalog.findNodeType(node->type);
    if (!type.has_value())
    {
        return std::unexpected{ std::format("node '{}' has unknown type '{}'", node->id, node->type) };
    }
    const auto pin = type->findPin(ref.pin);
    if (!pin.has_value())
    {
        return std::unexpected{ std::format("node '{}' ({}) has no pin '{}'", node->id, type->id, ref.pin) };
    }
    if (ref.index >= pin->count)
    {
        return std::unexpected{
            std::format("pin index {} is out of range, '{}.{}' has {} pin(s)", ref.index, node->id, pin->name, pin->count)
        };
    }
    return *pin;
}

/// @brief Parses a parameter value for a node type.
/// @param[in] catalog  the catalog (units).
/// @param[in] type     the node type.
/// @param[in] input    the parameter name and the value text.
/// @return the value, or why it does not fit the parameter.
[[nodiscard]] std::expected<ParameterValue, std::string>
    parseParameter(const Catalog & catalog, const NodeType & type, const ParameterInput & input)
{
    const std::string_view name = input.name;
    const std::string_view text = input.text;
    const auto parameter = type.findParameter(name);
    if (!parameter.has_value())
    {
        return std::unexpected{ std::format("node type '{}' has no parameter '{}'", type.id, name) };
    }
    const auto quantity = units::parseQuantity(text, catalog.registry);
    if (!quantity.has_value())
    {
        return std::unexpected{ std::format("'{}': {} (column {})", text, quantity.error().message, quantity.error().column) };
    }
    const expr::Type given{
        .category = expr::Category::QUANTITY,
        .dimension = quantity->dimension,
        .kind = quantity->kind,
        .index_set = std::nullopt,
        .size = 1,
    };
    const expr::Type wanted = expr::quantityType(catalog.registry, parameter->kind);
    if (!expr::isAssignable(given, wanted))
    {
        return std::unexpected{ std::format("parameter '{}' needs {}, got {}",
                                            name,
                                            expr::describe(wanted, catalog.registry),
                                            expr::describe(given, catalog.registry)) };
    }
    return ParameterValue{
        .value = { .value = quantity->value, .dimension = quantity->dimension, .kind = parameter->kind },
        .text = std::string{ text },
    };
}

/// @brief Adds a node.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] node     the new node; its parameter texts are parsed and checked.
/// @return the new flow, or why the node cannot be added (duplicate or invalid id, id not UTF-8, unknown type,
///         invalid parameters).
[[nodiscard]] EditResult addNode(const Catalog & catalog, Flow flow, Node node)
{
    // Not quoted in the message: invalid bytes would make the message itself invalid text. Without this
    // check, saving would replace the invalid bytes and the reloaded flow would have another id.
    if (!core::isUtf8(node.id))
    {
        return std::unexpected{ std::string{ "a node id must be valid UTF-8 text" } };
    }
    if (node.id.empty() || node.id.contains('.') || node.id.contains('[') || node.id.contains(']'))
    {
        return std::unexpected{ std::format("'{}' is not a valid node id (non-empty, without '.', '[' and ']')", node.id) };
    }
    if (flow.findNode(node.id).has_value())
    {
        return std::unexpected{ std::format("node '{}' already exists", node.id) };
    }
    const auto type = catalog.findNodeType(node.type);
    if (!type.has_value())
    {
        return std::unexpected{ std::format("unknown node type '{}'", node.type) };
    }
    for (auto & [name, parameter] : node.parameters)
    {
        auto parsed = parseParameter(catalog, *type, { .name = name, .text = parameter.text });
        if (!parsed.has_value())
        {
            return std::unexpected{ std::move(parsed.error()) };
        }
        parameter = std::move(*parsed);
    }
    flow.nodes.push_back(std::move(node));
    return flow;
}

/// @brief Removes a node and all its links.
/// @param[in] flow  the flow to edit.
/// @param[in] id    the node id.
/// @return the new flow, or an error if the node does not exist.
[[nodiscard]] EditResult removeNode(Flow flow, std::string_view id)
{
    const auto erased = std::erase_if(flow.nodes,
                                      [&](const Node & node)
                                      {
                                          return node.id == id;
                                      });
    if (erased == 0)
    {
        return std::unexpected{ std::format("unknown node '{}'", id) };
    }
    std::erase_if(flow.links,
                  [&](const Link & link)
                  {
                      return link.from.node == id || link.to.node == id;
                  });
    return flow;
}

/// @brief Sets a parameter of a node.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] node_id  the node id.
/// @param[in] input    the parameter name and the value text.
/// @return the new flow, or why the value is refused.
[[nodiscard]] EditResult setParameter(const Catalog & catalog, Flow flow, std::string_view node_id, const ParameterInput & input)
{
    const auto node = std::ranges::find(flow.nodes, node_id, &Node::id);
    if (node == flow.nodes.end())
    {
        return std::unexpected{ std::format("unknown node '{}'", node_id) };
    }
    const auto type = catalog.findNodeType(node->type);
    if (!type.has_value())
    {
        return std::unexpected{ std::format("node '{}' has unknown type '{}'", node->id, node->type) };
    }
    auto value = parseParameter(catalog, *type, input);
    if (!value.has_value())
    {
        return std::unexpected{ std::move(value.error()) };
    }
    node->parameters.insert_or_assign(input.name, std::move(*value));
    return flow;
}

/// @brief Tells whether a node can be reached from another node by following links.
/// @param[in] flow    the flow.
/// @param[in] path    the node to start from and the node to search for.
/// @return true if node `path.target` can be reached from node `path.start`.
[[nodiscard]] bool reaches(const Flow & flow, const NodePath & path)
{
    const std::string_view target = path.target;
    std::vector<std::string_view> pending{ path.start };
    std::set<std::string_view> visited;
    while (!pending.empty())
    {
        const std::string_view current = pending.back();
        pending.pop_back();
        if (current == target)
        {
            return true;
        }
        if (!visited.insert(current).second)
        {
            continue;
        }
        pending.append_range(flow.links
                             | std::views::filter(
                                 [&](const Link & link)
                                 {
                                     return link.from.node == current;
                                 })
                             | std::views::transform(
                                 [](const Link & link)
                                 {
                                     return std::string_view{ link.to.node };
                                 }));
    }
    return false;
}

/// @brief Formats a pin reference for messages, as it is written in flow files.
/// @param[in] ref          the pin reference.
/// @param[in] declaration  the declaration of the pin.
/// @return e.g. "gen.out" or "hub.in[2]".
[[nodiscard]] std::string describePin(const PinRef & ref, const PinDeclaration & declaration)
{
    return toString(ref, pinKind(declaration.count));
}

/// @brief Checks that two pins may be linked: an output into an input of the same pin type, with
/// connector tags that fit.
/// @param[in] link  the new link.
/// @param[in] from  the declaration of the link's source pin.
/// @param[in] to    the declaration of the link's target pin.
/// @return nothing, or why the pins do not fit.
[[nodiscard]] std::expected<void, std::string> checkPinsFit(const Link & link, const PinDeclaration & from, const PinDeclaration & to)
{
    if (from.direction != Direction::OUTPUT)
    {
        return std::unexpected{ std::format("'{}' is not an output pin", describePin(link.from, from)) };
    }
    if (to.direction != Direction::INPUT)
    {
        return std::unexpected{ std::format("'{}' is not an input pin", describePin(link.to, to)) };
    }
    if (from.type != to.type)
    {
        return std::unexpected{ std::format("pin types differ: '{}' carries {}, '{}' expects {}",
                                            describePin(link.from, from),
                                            from.type,
                                            describePin(link.to, to),
                                            to.type) };
    }
    if (from.connector.has_value() && to.connector.has_value() && from.connector != to.connector)
    {
        return std::unexpected{ std::format("connectors do not fit: {} into {}", *from.connector, *to.connector) };
    }
    return {};
}

/// @brief Checks that neither pin of a new link is linked already.
/// @param[in] flow  the flow.
/// @param[in] link  the new link.
/// @param[in] from  the declaration of the link's source pin.
/// @param[in] to    the declaration of the link's target pin.
/// @return nothing, or which pin is already connected.
[[nodiscard]] std::expected<void, std::string>
    checkPinsFree(const Flow & flow, const Link & link, const PinDeclaration & from, const PinDeclaration & to)
{
    for (const Link & existing : flow.links)
    {
        // Outputs only appear as `from`, inputs only as `to` (checkPinsFit).
        if (existing.from == link.from)
        {
            return std::unexpected{ std::format("'{}' is already connected", describePin(link.from, from)) };
        }
        if (existing.to == link.to)
        {
            return std::unexpected{ std::format("'{}' is already connected", describePin(link.to, to)) };
        }
    }
    return {};
}

/// @brief Connects an output pin to an input pin (UNT-004, GUI-004).
///
/// Both pins exist, the directions fit, the pin types are equal, tagged connectors match, neither
/// pin is already linked and the link does not create a cycle.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] link     the new link.
/// @return the new flow, or why the link is refused.
[[nodiscard]] EditResult connect(const Catalog & catalog, Flow flow, Link link)
{
    const auto from = resolvePin(catalog, flow, link.from);
    if (!from.has_value())
    {
        return std::unexpected{ from.error() };
    }
    const auto to = resolvePin(catalog, flow, link.to);
    if (!to.has_value())
    {
        return std::unexpected{ to.error() };
    }
    const auto acceptable = checkPinsFit(link, *from, *to)
                                .and_then(
                                    [&]
                                    {
                                        return checkPinsFree(flow, link, *from, *to);
                                    });
    if (!acceptable.has_value())
    {
        return std::unexpected{ acceptable.error() };
    }
    // A link from A to B closes a cycle exactly if A can already be reached from B.
    if (reaches(flow, { .start = link.to.node, .target = link.from.node }))
    {
        return std::unexpected{ std::format("linking '{}' to '{}' would create a cycle", link.from.node, link.to.node) };
    }
    flow.links.push_back(std::move(link));
    return flow;
}

/// @brief Removes the link into an input pin.
/// @param[in] flow  the flow to edit.
/// @param[in] to    the input pin.
/// @return the new flow, or an error if no link ends there.
[[nodiscard]] EditResult disconnect(Flow flow, const PinRef & to)
{
    if (std::erase_if(flow.links,
                      [&](const Link & link)
                      {
                          return link.to == to;
                      })
        == 0)
    {
        return std::unexpected{ std::format("no link ends at '{}.{}[{}]'", to.node, to.pin, to.index) };
    }
    return flow;
}

/// The links of a flow as a directed graph over node indices.
struct LinkGraph
{
    std::vector<std::size_t> incoming;              ///< Per node: number of links into it.
    std::vector<std::vector<std::size_t>> outgoing; ///< Per node: the nodes its links lead to.
};

/// @brief Builds the graph of a flow's links.
/// @param[in] flow  the flow.
/// @return the graph, or an error if a link refers to an unknown node.
[[nodiscard]] std::expected<LinkGraph, std::string> linkGraph(const Flow & flow)
{
    std::map<std::string_view, std::size_t> index_of;
    for (const auto [index, node] : core::indexed(flow.nodes))
    {
        index_of.emplace(node.id, index);
    }
    const std::size_t node_count = flow.nodes.size();
    LinkGraph graph{
        .incoming = std::vector<std::size_t>(node_count, 0),
        .outgoing = std::vector<std::vector<std::size_t>>(node_count),
    };
    for (const Link & link : flow.links)
    {
        const auto from = index_of.find(link.from.node);
        const auto to = index_of.find(link.to.node);
        if (from == index_of.end() || to == index_of.end())
        {
            return std::unexpected{
                std::format("link {}.{} -> {}.{} refers to an unknown node", link.from.node, link.from.pin, link.to.node, link.to.pin)
            };
        }
        graph.outgoing.at(from->second).push_back(to->second);
        ++graph.incoming.at(to->second);
    }
    return graph;
}

/// @brief Sorts the nodes of a graph topologically with Kahn's algorithm: start with the nodes without
/// incoming links; whenever a node is placed, remove its links, and place every node that has no
/// incoming link left. Nodes on a cycle never lose all incoming links, so they are left out.
/// @param[in] graph  the graph; consumed.
/// @return the node indices in topological order; fewer than the nodes of the graph if it has a cycle.
[[nodiscard]] std::vector<std::size_t> topologicalOrder(LinkGraph graph)
{
    const std::size_t node_count = graph.incoming.size();
    const auto has_no_incoming = [&](std::size_t index)
    {
        return graph.incoming.at(index) == 0;
    };
    std::vector<std::size_t> order;
    order.reserve(node_count);
    order.append_range(std::views::iota(std::size_t{ 0 }, node_count) | std::views::filter(has_no_incoming));
    // `order` doubles as the queue: the nodes from `position` on are placed but not yet processed.
    for (std::size_t position = 0; position < order.size(); ++position)
    {
        for (const std::size_t next : graph.outgoing.at(order.at(position)))
        {
            if (--graph.incoming.at(next) == 0)
            {
                order.push_back(next);
            }
        }
    }
    return order;
}

/// @brief Computes the order in which nodes are evaluated: every node after all nodes linked into it.
/// @param[in] flow  the flow.
/// @return node indices into `flow.nodes`, or an error if the links contain a cycle or unknown nodes.
[[nodiscard]] std::expected<std::vector<std::size_t>, std::string> evaluationOrder(const Flow & flow)
{
    auto graph = linkGraph(flow);
    if (!graph.has_value())
    {
        return std::unexpected{ std::move(graph.error()) };
    }
    std::vector<std::size_t> order = topologicalOrder(std::move(*graph));
    if (order.size() != flow.nodes.size())
    {
        return std::unexpected{ std::string{ "the links contain a cycle" } };
    }
    return order;
}

} // namespace gfc::model
