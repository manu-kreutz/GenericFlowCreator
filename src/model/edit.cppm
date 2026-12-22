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

/// @brief Writes a pin reference as in flow files: with an index for a pin of a group.
/// @param[in] catalog  the loaded libraries (to know which pins are groups).
/// @param[in] flow     the flow containing the node.
/// @param[in] ref      the pin reference.
/// @return e.g. "main.outlets[0]" or "stage.supply"; a pin that cannot be resolved is written as a single pin.
[[nodiscard]] std::string writtenPin(const Catalog & catalog, const Flow & flow, const PinRef & ref)
{
    const auto resolved = resolvePin(catalog, flow, ref);
    return toString(ref, resolved.has_value() ? pinKind(resolved->count) : PinKind::SINGLE);
}

/// @brief Names a link as it is written in flow files, e.g. "stage.supply -> main.outlets[0]".
/// @param[in] catalog  the loaded libraries (to know which pins are groups).
/// @param[in] flow     the flow.
/// @param[in] link     the link.
/// @return the name of @p link.
[[nodiscard]] std::string linkName(const Catalog & catalog, const Flow & flow, const Link & link)
{
    return std::format("{} -> {}", writtenPin(catalog, flow, link.from), writtenPin(catalog, flow, link.to));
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

/// @brief Adds a node. The library that defines its type is added to the libraries of the flow.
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
    if (auto parsed = parseParameters(catalog, *type, node.parameters); !parsed.has_value())
    {
        return std::unexpected{ std::move(parsed.error()) };
    }
    requireLibrary(flow, type->library);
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

/// The two pins of a link, resolved against the flow's node types.
struct LinkedPins
{
    PinDeclaration from; ///< The declaration of the link's source pin (an output).
    PinDeclaration to;   ///< The declaration of the link's target pin (an input).
};

/// @brief Resolves both pins of a link.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow containing the nodes.
/// @param[in] link     the link.
/// @return the pin declarations, or why a reference is invalid.
[[nodiscard]] std::expected<LinkedPins, std::string> resolvePins(const Catalog & catalog, const Flow & flow, const Link & link)
{
    auto from = resolvePin(catalog, flow, link.from);
    if (!from.has_value())
    {
        return std::unexpected{ std::move(from.error()) };
    }
    auto to = resolvePin(catalog, flow, link.to);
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
/// Both pins exist, the directions fit, the pin types are equal, the connectors fit, neither pin is
/// already linked and the link does not create a cycle. A link with a type must name a link type that
/// carries the pins' pin type, and its parameters must fit that type; the library that defines it is added
/// to the libraries of the flow.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow to edit.
/// @param[in] link     the new link.
/// @return the new flow, or why the link is refused.
[[nodiscard]] EditResult connect(const Catalog & catalog, Flow flow, Link link)
{
    const auto pins = resolvePins(catalog, flow, link);
    if (!pins.has_value())
    {
        return std::unexpected{ pins.error() };
    }
    if (auto fits = checkPinsFit(link, pins->from, pins->to); !fits.has_value())
    {
        return std::unexpected{ std::move(fits.error()) };
    }
    auto checked = checkLinkType(catalog, std::move(link), *pins);
    if (!checked.has_value())
    {
        return std::unexpected{ std::move(checked.error()) };
    }
    if (auto free = checkPinsFree(flow, *checked, pins->from, pins->to); !free.has_value())
    {
        return std::unexpected{ std::move(free.error()) };
    }
    // A link from A to B closes a cycle exactly if A can already be reached from B.
    if (reaches(flow, { .start = checked->to.node, .target = checked->from.node }))
    {
        return std::unexpected{ std::format("linking '{}' to '{}' would create a cycle", checked->from.node, checked->to.node) };
    }
    requireLibraryOf(catalog, flow, *checked);
    flow.links.push_back(std::move(*checked));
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
