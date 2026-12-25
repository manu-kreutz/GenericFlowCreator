module;

#include "gfc/contracts.hpp"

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

/// @brief Resolves a pin reference against the node it names. Not a template, unlike the functions that find the
/// node: GCC 16.2 does not link programs that import a template which calls `std::format` with plain strings.
/// @param[in] catalog  the loaded libraries.
/// @param[in] node     the node called `ref.node`, or std::nullopt if there is none.
/// @param[in] ref      the pin reference.
/// @return a copy of the pin declaration, or why the reference is invalid.
[[nodiscard]] std::expected<PinDeclaration, std::string>
    resolvePinOf(const Catalog & catalog, core::OptionalRef<Node> node, const PinRef & ref)
{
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

/// @brief Resolves a pin reference against the nodes of a flow and a catalog.
/// @param[in] catalog  the loaded libraries.
/// @param[in] nodes    the flow containing the node, or its indexed nodes.
/// @param[in] ref      the pin reference.
/// @return a copy of the pin declaration, or why the reference is invalid.
[[nodiscard]] std::expected<PinDeclaration, std::string>
    resolvePin(const Catalog & catalog, const NodeFinder auto & nodes, const PinRef & ref)
{
    return resolvePinOf(catalog, nodes.findNode(ref.node), ref);
}

/// @brief Writes a pin reference as in flow files: with an index for a pin of a group.
/// @param[in] catalog  the loaded libraries (to know which pins are groups).
/// @param[in] nodes    the flow containing the node, or its indexed nodes.
/// @param[in] ref      the pin reference.
/// @return e.g. "main.outlets[0]" or "stage.supply"; a pin that cannot be resolved is written as a single pin.
[[nodiscard]] std::string writtenPin(const Catalog & catalog, const NodeFinder auto & nodes, const PinRef & ref)
{
    const auto resolved = resolvePin(catalog, nodes, ref);
    return toString(ref, resolved.has_value() ? pinKind(resolved->count) : PinKind::SINGLE);
}

/// @brief Names a link as it is written in flow files, e.g. "stage.supply -> main.outlets[0]".
/// @param[in] catalog  the loaded libraries (to know which pins are groups).
/// @param[in] nodes    the flow, or its indexed nodes.
/// @param[in] link     the link.
/// @return the name of @p link.
[[nodiscard]] std::string linkName(const Catalog & catalog, const NodeFinder auto & nodes, const Link & link)
{
    return writtenPin(catalog, nodes, link.from) + " -> " + writtenPin(catalog, nodes, link.to);
}

/// @brief Parses the value of a parameter and checks it against the parameter's kind.
/// @param[in] catalog    the catalog (units).
/// @param[in] parameter  the parameter.
/// @param[in] text       the value text, e.g. "2 kW".
/// @return the value, or why it does not fit the parameter.
[[nodiscard]] std::expected<ParameterValue, std::string>
    parseParameterValue(const Catalog & catalog, const Parameter & parameter, std::string_view text)
{
    const std::string_view name = parameter.name;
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
    const expr::Type wanted = expr::quantityType(catalog.registry, parameter.kind);
    if (!expr::isAssignable(given, wanted))
    {
        return std::unexpected{ std::format("parameter '{}' needs {}, got {}",
                                            name,
                                            expr::describe(wanted, catalog.registry),
                                            expr::describe(given, catalog.registry)) };
    }
    return ParameterValue{
        .value = { .value = quantity->value, .dimension = quantity->dimension, .kind = parameter.kind },
        .text = std::string{ text },
    };
}

/// A type whose instances have parameters: a node type or a link type.
template<typename T>
concept ParameterOwner = requires(const T & type, std::string_view name) {
    { type.id } -> std::convertible_to<std::string_view>;
    { type.findParameter(name) } -> std::same_as<core::OptionalRef<Parameter>>;
};

/// @brief Names the kind of a parameter owner in messages.
/// @tparam T  NodeType or LinkType.
/// @return "node type" or "link type".
template<ParameterOwner T>
[[nodiscard]] constexpr std::string_view ownerKind() noexcept
{
    return std::same_as<T, LinkType> ? "link type" : "node type";
}

/// @brief Parses a parameter value for a node type or a link type.
/// @param[in] catalog  the catalog (units).
/// @param[in] type     the node type or link type.
/// @param[in] input    the parameter name and the value text.
/// @return the value, or why it does not fit a parameter of @p type.
[[nodiscard]] std::expected<ParameterValue, std::string>
    parseParameter(const Catalog & catalog, const ParameterOwner auto & type, const ParameterInput & input)
{
    const auto parameter = type.findParameter(input.name);
    if (!parameter.has_value())
    {
        const std::string_view owner = ownerKind<std::remove_cvref_t<decltype(type)>>();
        return std::unexpected{ std::format("{} '{}' has no parameter '{}'", owner, type.id, input.name) };
    }
    return parseParameterValue(catalog, *parameter, input.text);
}

/// @brief Parses every parameter text of a node or a link for its type.
/// @param[in] catalog         the catalog (units).
/// @param[in] type            the node type or link type.
/// @param[in,out] parameters  the parameters with their texts; receives the parsed values.
/// @return nothing, or why the first invalid parameter is refused.
[[nodiscard]] std::expected<void, std::string>
    parseParameters(const Catalog & catalog, const ParameterOwner auto & type, ParameterValues & parameters)
{
    for (auto & [name, parameter] : parameters)
    {
        auto parsed = parseParameter(catalog, type, { .name = name, .text = parameter.text });
        if (!parsed.has_value())
        {
            return std::unexpected{ std::move(parsed.error()) };
        }
        parameter = std::move(*parsed);
    }
    return {};
}

/// @brief Adds a library to the libraries a flow needs, unless it is one of them already, so that the saved
/// flow finds the types it uses again.
/// @param[in,out] flow  the flow.
/// @param[in] id        the library id.
void requireLibrary(Flow & flow, const std::string & id)
{
    if (!std::ranges::contains(flow.libraries, id))
    {
        flow.libraries.push_back(id);
    }
}

/// @brief Adds the library of a link's type to the libraries a flow needs.
/// @param[in] catalog   the loaded libraries.
/// @param[in,out] flow  the flow.
/// @param[in] link      the link; one without a type needs no library.
void requireLibraryOf(const Catalog & catalog, Flow & flow, const Link & link)
{
    if (const auto type = catalog.findLinkType(link.type); type.has_value())
    {
        requireLibrary(flow, type->library);
    }
}

/// @brief Removes nodes and all their links.
/// @param[in] flow  the flow to edit.
/// @param[in] ids   the node ids.
/// @return the new flow, or an error with the first node that does not exist or is listed twice.
[[nodiscard]] EditResult removeNodes(Flow flow, std::span<const std::string> ids)
{
    std::set<std::string_view> removed;
    const IndexedNodes nodes{ flow };
    for (const std::string & id : ids)
    {
        if (!nodes.findNode(id).has_value() || !removed.insert(id).second)
        {
            return std::unexpected{ std::format("unknown node '{}'", id) };
        }
    }
    std::erase_if(flow.links,
                  [&](const Link & link)
                  {
                      return removed.contains(link.from.node) || removed.contains(link.to.node);
                  });
    std::erase_if(flow.nodes,
                  [&](const Node & node)
                  {
                      return removed.contains(node.id);
                  });
    return flow;
}

/// @brief Removes a node and all its links.
/// @param[in] flow  the flow to edit.
/// @param[in] id    the node id.
/// @return the new flow, or an error if the node does not exist.
[[nodiscard]] EditResult removeNode(Flow flow, std::string id)
{
    return removeNodes(std::move(flow), std::array{ std::move(id) });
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

/// @brief Sets the label of a node: the name shown to users. Several nodes may have the same one.
/// @param[in] flow     the flow to edit.
/// @param[in] node_id  the node id, which does not change.
/// @param[in] label    the label; empty to show the id instead.
/// @return the new flow, or why the label is refused (unknown node, not UTF-8).
[[nodiscard]] EditResult setNodeLabel(Flow flow, std::string_view node_id, std::string label)
{
    const auto node = std::ranges::find(flow.nodes, node_id, &Node::id);
    if (node == flow.nodes.end())
    {
        return std::unexpected{ std::format("unknown node '{}'", node_id) };
    }
    if (!core::isUtf8(label)) // saving would replace the invalid bytes
    {
        return std::unexpected{ std::string{ "a name must be valid UTF-8 text" } };
    }
    node->label = std::move(label);
    return flow;
}

/// @brief Formats a pin reference for messages, as it is written in flow files.
/// @param[in] ref          the pin reference.
/// @param[in] declaration  the declaration of the pin.
/// @return e.g. "gen.out" or "hub.in[2]".
[[nodiscard]] std::string describePin(const PinRef & ref, const PinDeclaration & declaration)
{
    return toString(ref, pinKind(declaration.count));
}

/// The two pins of a link, resolved against the flow's node types.
struct LinkedPins
{
    PinDeclaration from; ///< The declaration of the link's source pin (an output).
    PinDeclaration to;   ///< The declaration of the link's target pin (an input).
};

/// @brief Resolves both pins of a link.
/// @param[in] catalog  the loaded libraries.
/// @param[in] nodes    the flow containing the nodes, or its indexed nodes.
/// @param[in] link     the link.
/// @return the pin declarations, or why a reference is invalid.
[[nodiscard]] std::expected<LinkedPins, std::string> resolvePins(const Catalog & catalog, const NodeFinder auto & nodes, const Link & link)
{
    auto from = resolvePin(catalog, nodes, link.from);
    if (!from.has_value())
    {
        return std::unexpected{ std::move(from.error()) };
    }
    auto to = resolvePin(catalog, nodes, link.to);
    if (!to.has_value())
    {
        return std::unexpected{ std::move(to.error()) };
    }
    return LinkedPins{ .from = std::move(*from), .to = std::move(*to) };
}

/// @brief Checks that a connector tag fits the tag of a pin; an untagged side fits everything.
/// @param[in] pin        the tag of the pin.
/// @param[in] connector  the tag plugged into it.
/// @return nothing, or why the connectors do not fit.
[[nodiscard]] std::expected<void, std::string> checkConnectorFits(const std::optional<std::string> & pin,
                                                                  const std::optional<std::string> & connector)
{
    if (pin.has_value() && connector.has_value() && pin != connector)
    {
        return std::unexpected{ std::format("connectors do not fit: {} into {}", *connector, *pin) };
    }
    return {};
}

/// @brief Checks the connector tags of a link. A link type with connectors plugs its own ends into both
/// pins (e.g. a CEE 16 cable into CEE 16 sockets, or an adapter cable); otherwise the pins' own tags must fit.
/// @param[in] pins  the linked pins.
/// @param[in] type  the link's type, or std::nullopt for a link without a type.
/// @return nothing, or why the connectors do not fit.
[[nodiscard]] std::expected<void, std::string> checkConnectors(const LinkedPins & pins, core::OptionalRef<LinkType> type)
{
    if (!type.has_value() || !type->connectors.has_value())
    {
        return checkConnectorFits(pins.to.connector, pins.from.connector);
    }
    const LinkConnectors & ends = *type->connectors;
    return checkConnectorFits(pins.from.connector, ends.from)
        .and_then(
            [&]
            {
                return checkConnectorFits(pins.to.connector, ends.to);
            });
}

/// @brief Checks that two pins may be linked: an output into an input of the same pin type.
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
    return {};
}

/// @brief Checks a link's type and parses its parameters: the type exists, carries the pins' pin type
/// and its connectors fit the pins. A link without a type only has its pins' connectors checked.
/// @param[in] catalog  the loaded libraries.
/// @param[in] link     the link; its parameter texts are parsed.
/// @param[in] pins     the linked pins.
/// @return the link with parsed parameters, or why its type or a parameter is refused.
[[nodiscard]] std::expected<Link, std::string> checkLinkType(const Catalog & catalog, Link link, const LinkedPins & pins)
{
    if (!link.typed())
    {
        if (!link.parameters.empty())
        {
            return std::unexpected{ std::string{ "a link without a type has no parameters" } };
        }
        return checkConnectors(pins, std::nullopt)
            .transform(
                [&]
                {
                    return std::move(link);
                });
    }
    const auto type = catalog.findLinkType(link.type);
    if (!type.has_value())
    {
        return std::unexpected{ std::format("unknown link type '{}'", link.type) };
    }
    if (type->carries != pins.from.type)
    {
        return std::unexpected{ std::format("link type '{}' carries {}, the pins carry {}", type->id, type->carries, pins.from.type) };
    }
    if (auto fits = checkConnectors(pins, type); !fits.has_value())
    {
        return std::unexpected{ std::move(fits.error()) };
    }
    if (auto parsed = parseParameters(catalog, *type, link.parameters); !parsed.has_value())
    {
        return std::unexpected{ std::move(parsed.error()) };
    }
    return link;
}

/// The links of a flow as a directed graph over node indices.
struct LinkGraph
{
    std::vector<std::vector<std::size_t>> outgoing; ///< Per node: the links that leave it, as indices into `Flow::links`.
    std::vector<std::size_t> targets;               ///< Per link: the node it leads to.
};

/// @brief Builds the graph of a flow's links.
/// @param[in] flow  the flow.
/// @return the graph, or an error if a link refers to an unknown node.
[[nodiscard]] std::expected<LinkGraph, std::string> linkGraph(const Flow & flow)
{
    const core::PositionIndex<std::string_view> index_of{ flow.nodes, &Node::id };
    LinkGraph graph{ .outgoing = std::vector<std::vector<std::size_t>>(flow.nodes.size()), .targets = {} };
    graph.targets.reserve(flow.links.size());
    for (const auto [index, link] : core::indexed(flow.links))
    {
        const auto from = index_of.find(link.from.node);
        const auto to = index_of.find(link.to.node);
        if (!from.has_value() || !to.has_value())
        {
            return std::unexpected{
                std::format("link {}.{} -> {}.{} refers to an unknown node", link.from.node, link.from.pin, link.to.node, link.to.pin)
            };
        }
        graph.outgoing.at(*from).push_back(index);
        graph.targets.push_back(*to);
    }
    return graph;
}

/// @brief Sorts the nodes of a graph topologically with Kahn's algorithm: start with the nodes without
/// incoming links; whenever a node is placed, remove its links, and place every node that has no
/// incoming link left. Nodes on a cycle never lose all incoming links, so they are left out.
/// @param[in] graph  the graph.
/// @return the node indices in topological order; fewer than the nodes of the graph if it has a cycle.
[[nodiscard]] std::vector<std::size_t> topologicalOrder(const LinkGraph & graph)
{
    const std::size_t node_count = graph.outgoing.size();
    std::vector<std::size_t> incoming(node_count, 0); // per node: number of links into it that are not removed
    for (const std::size_t target : graph.targets)
    {
        ++incoming.at(target);
    }
    const auto has_no_incoming = [&](std::size_t node)
    {
        return incoming.at(node) == 0;
    };
    std::vector<std::size_t> order;
    order.reserve(node_count);
    order.append_range(std::views::iota(std::size_t{ 0 }, node_count) | std::views::filter(has_no_incoming));
    // `order` doubles as the queue: the nodes from `position` on are placed but not yet processed.
    for (std::size_t position = 0; position < order.size(); ++position)
    {
        for (const std::size_t link : graph.outgoing.at(order.at(position)))
        {
            const std::size_t next = graph.targets.at(link);
            --incoming.at(next);
            if (incoming.at(next) == 0)
            {
                order.push_back(next);
            }
        }
    }
    return order;
}

/// Finds the links that close cycles with a depth-first search: a link that leads back to a node of the
/// current path closes a cycle, and a graph without such links has none. Every link is followed once, so the
/// time grows with the size of the graph, whatever its shape.
class CycleSearch
{
public:
    /// @brief Prepares the search.
    /// @param[in] node_count  the number of nodes.
    explicit CycleSearch(std::size_t node_count) :
        _visits(node_count, Visit::NEW)
    {}

    /// @brief Runs the search.
    /// @param[in] graph  the graph; it has the number of nodes given to the constructor.
    /// @return the indices of the links that close a cycle, in ascending order; without them the graph has none.
    [[nodiscard]] std::vector<std::size_t> run(const LinkGraph & graph) &&
    {
        for (std::size_t node = 0; node < _visits.size(); ++node)
        {
            if (_visits.at(node) == Visit::NEW)
            {
                enter(node);
            }
            while (!_path.empty())
            {
                advance(graph);
            }
        }
        std::ranges::sort(_closing);
        return std::move(_closing);
    }

private:
    /// How far the search is with a node.
    enum class Visit : std::uint8_t
    {
        NEW,     ///< Not reached yet.
        ON_PATH, ///< On the current path.
        DONE,    ///< Left again: all links from here on were followed.
    };

    /// A node of the current path. The path is a list, not a recursion, so a long chain cannot exhaust the stack.
    struct Step
    {
        std::size_t node{};     ///< The node.
        std::size_t followed{}; ///< How many of its links were followed.
    };

    /// @brief Appends a node to the path.
    /// @param[in] node  the node; not reached before.
    void enter(std::size_t node)
    {
        _visits.at(node) = Visit::ON_PATH;
        _path.push_back({ .node = node, .followed = 0 });
    }

    /// @brief Follows the next link of the last node of the path, or leaves the node if none is left.
    /// @param[in] graph  the graph.
    void advance(const LinkGraph & graph)
    {
        Step & last = _path.back();
        const std::vector<std::size_t> & links = graph.outgoing.at(last.node);
        if (last.followed == links.size())
        {
            _visits.at(last.node) = Visit::DONE;
            _path.pop_back();
            return;
        }
        const std::size_t link = links.at(last.followed);
        ++last.followed;
        const std::size_t target = graph.targets.at(link);
        if (_visits.at(target) == Visit::ON_PATH)
        {
            _closing.push_back(link);
        }
        else if (_visits.at(target) == Visit::NEW)
        {
            enter(target);
        }
    }

    std::vector<Visit> _visits;        ///< Per node: how far the search is.
    std::vector<Step> _path;           ///< The current path, from the start node on.
    std::vector<std::size_t> _closing; ///< The links that close a cycle.
};

/// @brief Computes the order in which nodes are evaluated: every node after all nodes linked into it.
/// @param[in] flow  the flow.
/// @return node indices into `flow.nodes`, or an error if the links contain a cycle or unknown nodes.
[[nodiscard]] std::expected<std::vector<std::size_t>, std::string> evaluationOrder(const Flow & flow)
{
    const auto graph = linkGraph(flow);
    if (!graph.has_value())
    {
        return std::unexpected{ graph.error() };
    }
    std::vector<std::size_t> order = topologicalOrder(*graph);
    if (order.size() != flow.nodes.size())
    {
        return std::unexpected{ std::string{ "the links contain a cycle" } };
    }
    return order;
}

/// @brief Finds the links that must be removed to make a flow free of cycles.
/// @param[in] flow  the flow; every link connects two of its nodes.
/// @return the indices of the links that close a cycle, in ascending order.
/// @pre every link connects two nodes of the flow.
[[nodiscard]] std::vector<std::size_t> cycleClosingLinks(const Flow & flow)
{
    const auto graph = linkGraph(flow);
    GFC_ASSERT(graph.has_value());
    return CycleSearch{ flow.nodes.size() }.run(*graph);
}

/// @brief Explains why a link that closes a cycle is refused.
/// @param[in] link  the link.
/// @return the reason.
[[nodiscard]] std::string cycleReason(const Link & link)
{
    return std::format("linking '{}' to '{}' would create a cycle", link.from.node, link.to.node);
}

/// Adds nodes and links to a flow, one after the other, and checks each against the catalog and the flow. It
/// keeps an index of what the flow has, so adding stays fast in large flows. Everything that adds to a flow
/// goes through it, both interactive edits and loading a file, so the same rules hold for both.
///
/// Cycles are the exception: `addLink` accepts a link that closes one, because one search over all links
/// (`cycleClosingLinks`) is much faster than one per link.
class FlowBuilder
{
public:
    /// @brief Starts with a flow.
    /// @param[in] flow  the flow to add to.
    explicit FlowBuilder(Flow flow) :
        _flow(std::move(flow)),
        _nodes(_flow.nodes, &Node::id),
        _libraries(std::from_range, _flow.libraries)
    {
        for (const Link & link : _flow.links)
        {
            occupy(link);
        }
    }

    /// @brief The flow as built so far.
    /// @return the flow.
    [[nodiscard]] const Flow & flow() const noexcept
    {
        return _flow;
    }

    /// @brief Finishes building.
    /// @return the flow, moved out of the builder.
    [[nodiscard]] Flow finish() &&
    {
        return std::move(_flow);
    }

    /// @brief Looks up a node.
    /// @param[in] id  the node id.
    /// @return the node with id @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Node> findNode(std::string_view id) const
    {
        const auto position = _nodes.find(id);
        if (!position.has_value())
        {
            return std::nullopt;
        }
        return _flow.nodes.at(*position);
    }

    /// @brief Adds a node. The library that defines its type is added to the libraries of the flow.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] node     the new node; its parameter texts are parsed and checked.
    /// @return nothing, or why the node cannot be added (duplicate or invalid id, id not UTF-8, unknown type,
    ///         invalid parameters); the flow is then unchanged.
    [[nodiscard]] std::expected<void, std::string> addNode(const Catalog & catalog, Node node)
    {
        if (auto valid = checkNodeId(node.id); !valid.has_value())
        {
            return valid;
        }
        if (_nodes.find(node.id).has_value())
        {
            return std::unexpected{ std::format("node '{}' already exists", node.id) };
        }
        const auto type = catalog.findNodeType(node.type);
        if (!type.has_value())
        {
            return std::unexpected{ std::format("unknown node type '{}'", node.type) };
        }
        if (auto parsed = parseParameters(catalog, *type, node.parameters); !parsed.has_value())
        {
            return parsed;
        }
        requireLibrary(type->library);
        _nodes.append(node.id);
        _flow.nodes.push_back(std::move(node));
        return {};
    }

    /// @brief Adds a link from an output pin to an input pin (UNT-004, GUI-004), unless a rule other than the
    /// one about cycles forbids it (see `connect` for the rules).
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] link     the new link; its parameter texts are parsed and checked.
    /// @return nothing, or why the link is refused; the flow is then unchanged.
    [[nodiscard]] std::expected<void, std::string> addLink(const Catalog & catalog, Link link)
    {
        const auto pins = resolvePins(catalog, *this, link);
        if (!pins.has_value())
        {
            return std::unexpected{ pins.error() };
        }
        if (auto fits = checkPinsFit(link, pins->from, pins->to); !fits.has_value())
        {
            return fits;
        }
        auto checked = checkLinkType(catalog, std::move(link), *pins);
        if (!checked.has_value())
        {
            return std::unexpected{ std::move(checked.error()) };
        }
        if (auto free = checkPinsFree(*checked, *pins); !free.has_value())
        {
            return free;
        }
        if (const auto type = catalog.findLinkType(checked->type); type.has_value())
        {
            requireLibrary(type->library);
        }
        occupy(*checked);
        _flow.links.push_back(std::move(*checked));
        return {};
    }

private:
    /// @brief Checks that a text can be the id of a node.
    /// @param[in] id  the text.
    /// @return nothing, or why it cannot.
    [[nodiscard]] static std::expected<void, std::string> checkNodeId(std::string_view id)
    {
        // Not quoted in the message: invalid bytes would make the message itself invalid text. Without this
        // check, saving would replace the invalid bytes and the reloaded flow would have another id.
        if (!core::isUtf8(id))
        {
            return std::unexpected{ std::string{ "a node id must be valid UTF-8 text" } };
        }
        if (id.empty() || id.contains('.') || id.contains('[') || id.contains(']'))
        {
            return std::unexpected{ std::format("'{}' is not a valid node id (non-empty, without '.', '[' and ']')", id) };
        }
        return {};
    }

    /// @brief Checks that neither pin of a new link is linked already.
    /// @param[in] link  the new link.
    /// @param[in] pins  the declarations of its pins.
    /// @return nothing, or which pin is already connected.
    [[nodiscard]] std::expected<void, std::string> checkPinsFree(const Link & link, const LinkedPins & pins) const
    {
        if (_linked_pins.contains(link.from))
        {
            return std::unexpected{ std::format("'{}' is already connected", describePin(link.from, pins.from)) };
        }
        if (_linked_pins.contains(link.to))
        {
            return std::unexpected{ std::format("'{}' is already connected", describePin(link.to, pins.to)) };
        }
        return {};
    }

    /// @brief Records that the pins of a link are taken.
    /// @param[in] link  the link.
    void occupy(const Link & link)
    {
        _linked_pins.insert(link.from);
        _linked_pins.insert(link.to);
    }

    /// @brief Adds a library to the libraries the flow needs, unless it is one of them already, so that the
    /// saved flow finds the types it uses again.
    /// @param[in] id  the library id.
    void requireLibrary(const std::string & id)
    {
        if (_libraries.insert(id).second)
        {
            _flow.libraries.push_back(id);
        }
    }

    Flow _flow;                              ///< The flow built so far.
    core::PositionIndex<std::string> _nodes; ///< Position of every node by its id.
    std::set<PinRef> _linked_pins;           ///< Every pin that has a link; an output or an input takes only one.
    std::set<std::string> _libraries;        ///< The libraries of the flow.
};

static_assert(NodeFinder<FlowBuilder>);

/// @brief Adds a node. The library that defines its type is added to the libraries of the flow.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] node     the new node; its parameter texts are parsed and checked.
/// @return the new flow, or why the node cannot be added (see FlowBuilder::addNode).
[[nodiscard]] EditResult addNode(const Catalog & catalog, Flow flow, Node node)
{
    FlowBuilder builder{ std::move(flow) };
    if (auto added = builder.addNode(catalog, std::move(node)); !added.has_value())
    {
        return std::unexpected{ std::move(added.error()) };
    }
    return std::move(builder).finish();
}

/// @brief Connects an output pin to an input pin (UNT-004, GUI-004).
///
/// Both pins exist, the directions fit, the pin types are equal, the connectors fit, neither pin is
/// already linked and the link does not create a cycle. A link with a type must name a link type that
/// carries the pins' pin type, and its parameters must fit that type; the library that defines it is added
/// to the libraries of the flow.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit; it has no cycle.
/// @param[in] link     the new link.
/// @return the new flow, or why the link is refused.
[[nodiscard]] EditResult connect(const Catalog & catalog, Flow flow, Link link)
{
    FlowBuilder builder{ std::move(flow) };
    if (auto added = builder.addLink(catalog, std::move(link)); !added.has_value())
    {
        return std::unexpected{ std::move(added.error()) };
    }
    if (!cycleClosingLinks(builder.flow()).empty())
    {
        return std::unexpected{ cycleReason(builder.flow().links.back()) };
    }
    return std::move(builder).finish();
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

/// @brief Moves the ends of a link, e.g. a cable to another outlet: the link into @p to is replaced by
/// @p link with the same rules as connect, and keeps its place among the links. The new link usually
/// keeps the type, label and parameters of the old one.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] to       the input pin of the link to move.
/// @param[in] link     the link with its new ends.
/// @return the new flow, or why the link cannot end there (the flow is then unchanged).
[[nodiscard]] EditResult reconnect(const Catalog & catalog, Flow flow, const PinRef & to, Link link)
{
    const auto old = std::ranges::find(flow.links, to, &Link::to);
    if (old == flow.links.end())
    {
        return std::unexpected{ std::format("no link ends at '{}.{}[{}]'", to.node, to.pin, to.index) };
    }
    const auto position = old - flow.links.begin();
    flow.links.erase(old);
    EditResult connected = connect(catalog, std::move(flow), std::move(link));
    if (connected.has_value())
    {
        // connect appends the link; rotating it back keeps the order of the links in the file.
        std::ranges::rotate(connected->links.begin() + position, connected->links.end() - 1, connected->links.end());
    }
    return connected;
}

/// @brief Finds the link into an input pin for editing.
/// @param[in] flow  the flow.
/// @param[in] to    the input pin.
/// @return an iterator to the link, or the error if no link ends there.
[[nodiscard]] std::expected<std::vector<Link>::iterator, std::string> linkInto(Flow & flow, const PinRef & to)
{
    const auto link = std::ranges::find(flow.links, to, &Link::to);
    if (link == flow.links.end())
    {
        return std::unexpected{ std::format("no link ends at '{}.{}[{}]'", to.node, to.pin, to.index) };
    }
    return link;
}

/// @brief Builds a link of another type: keeps the pins and the label, and every parameter value that the
/// new type has too and accepts (e.g. the length when a cable is changed for a thicker one).
/// @param[in] catalog  the loaded libraries.
/// @param[in] link     the link.
/// @param[in] type     the new link type id; empty for a link without a type.
/// @return the retyped link; its parameters are texts that `checkLinkType` parses.
[[nodiscard]] Link retyped(const Catalog & catalog, const Link & link, std::string_view type)
{
    Link changed = link;
    changed.type = type;
    changed.parameters.clear();
    const auto new_type = catalog.findLinkType(type);
    if (!new_type.has_value())
    {
        return changed;
    }
    for (const auto & [name, value] : link.parameters)
    {
        if (parseParameter(catalog, *new_type, { .name = name, .text = value.text }).has_value())
        {
            changed.parameters.insert_or_assign(name, value);
        }
    }
    return changed;
}

/// @brief Gives a link a type, changes it or removes it (an empty type).
///
/// The link keeps every parameter value its new type has too; the new type must carry the pins' pin type
/// and its connectors must fit the pins (as for `connect`). The library that defines the type is added to the
/// libraries of the flow.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] to       the input pin of the link.
/// @param[in] type     the link type id; empty for a link without a type.
/// @return the new flow, or why the type is refused.
[[nodiscard]] EditResult setLinkType(const Catalog & catalog, Flow flow, const PinRef & to, std::string_view type)
{
    const auto link = linkInto(flow, to);
    if (!link.has_value())
    {
        return std::unexpected{ link.error() };
    }
    const auto pins = resolvePins(catalog, flow, **link);
    if (!pins.has_value())
    {
        return std::unexpected{ pins.error() };
    }
    auto checked = checkLinkType(catalog, retyped(catalog, **link, type), *pins);
    if (!checked.has_value())
    {
        return std::unexpected{ std::move(checked.error()) };
    }
    requireLibraryOf(catalog, flow, *checked);
    **link = std::move(*checked);
    return flow;
}

/// @brief Sets a parameter of a link with a type.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] to       the input pin of the link.
/// @param[in] input    the parameter name and the value text.
/// @return the new flow, or why the value is refused.
[[nodiscard]] EditResult setLinkParameter(const Catalog & catalog, Flow flow, const PinRef & to, const ParameterInput & input)
{
    const auto link = linkInto(flow, to);
    if (!link.has_value())
    {
        return std::unexpected{ link.error() };
    }
    if (!(*link)->typed())
    {
        return std::unexpected{ std::string{ "a link without a type has no parameters" } };
    }
    const auto type = catalog.findLinkType((*link)->type);
    if (!type.has_value())
    {
        return std::unexpected{ std::format("unknown link type '{}'", (*link)->type) };
    }
    auto value = parseParameter(catalog, *type, input);
    if (!value.has_value())
    {
        return std::unexpected{ std::move(value.error()) };
    }
    (*link)->parameters.insert_or_assign(input.name, std::move(*value));
    return flow;
}

/// @brief Lists the link types a link can be given: those that carry its pins' pin type and whose
/// connectors fit its pins.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow.
/// @param[in] to       the input pin of the link.
/// @return the ids of the fitting link types, in library order; empty if no link ends at @p to.
[[nodiscard]] std::vector<std::string> fittingLinkTypes(const Catalog & catalog, const Flow & flow, const PinRef & to)
{
    std::vector<std::string> fitting;
    const auto link = flow.findLink(to);
    if (!link.has_value())
    {
        return fitting;
    }
    const auto pins = resolvePins(catalog, flow, *link);
    if (!pins.has_value())
    {
        return fitting;
    }
    const auto fits = [&](const LinkType & type)
    {
        return type.carries == pins->from.type && checkConnectors(*pins, type).has_value();
    };
    for (const Library & library : catalog.libraries)
    {
        fitting.append_range(library.link_types | std::views::filter(fits) | std::views::transform(&LinkType::id));
    }
    return fitting;
}

} // namespace gfc::model
