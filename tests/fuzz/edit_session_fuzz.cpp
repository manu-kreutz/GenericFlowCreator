// Fuzz target: user interactions (TST-004). The input is read as a script of edits on the festival flow
// of the examples - add and remove nodes, set parameters, connect and disconnect pins - exactly the
// operations a front-end (GUI, CLI) performs for a user. Names are mostly picked from what exists, so
// edits reach deep into the rules, and sometimes typed freely, so invalid input is covered as well.
// Invariants: a refused edit always says why; after every accepted edit the flow evaluates and survives
// saving and loading unchanged (GUI-005).
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.app;
import gfc.data;
import gfc.engine;
import gfc.io.json;
import gfc.model;

namespace {

/// Source name used for the save/load round trip.
constexpr std::string_view SOURCE = "fuzz";
/// Upper limit of edits per input, so a single input stays fast.
constexpr std::size_t MAX_EDITS = 64;
/// Upper limit of a freely typed text.
constexpr std::size_t MAX_TEXT = 16;
/// Largest pin index tried (pin groups of the examples are smaller, so out-of-range indices occur).
constexpr std::size_t MAX_PIN_INDEX = 4;

/// The edits of a session; the first byte of each edit selects one.
enum class Edit : std::uint8_t
{
    ADD_NODE,
    REMOVE_NODE,
    SET_PARAMETER,
    CONNECT,
    DISCONNECT,
    SET_LINK_TYPE,
    SET_LINK_PARAMETER,
    RECONNECT,
    SET_NODE_LABEL,
    COUNT, ///< Number of edits (not an edit).
};

/// Reads choices and texts from the fuzz input, front to back. Past the end, every read returns 0 or "".
class ByteReader
{
public:
    /// @brief Creates a reader.
    /// @param[in] input  the fuzz input; must outlive the reader.
    explicit ByteReader(std::string_view input) noexcept :
        _input{ input }
    {}

    /// @brief Checks whether input is left.
    /// @return true if all bytes are read.
    [[nodiscard]] bool done() const noexcept
    {
        return _position >= _input.size();
    }

    /// @brief Reads one byte.
    /// @return the next byte, or 0 past the end.
    [[nodiscard]] std::uint8_t byte()
    {
        return done() ? std::uint8_t{} : static_cast<std::uint8_t>(_input.at(_position++));
    }

    /// @brief Reads a choice between @p count alternatives.
    /// @param[in] count  the number of alternatives.
    /// @pre count > 0
    /// @return a number in [0, count).
    [[nodiscard]] std::size_t choice(std::size_t count)
    {
        return byte() % count;
    }

    /// @brief Reads a free text: one length byte, then that many characters.
    /// @return the text, at most MAX_TEXT characters.
    [[nodiscard]] std::string text()
    {
        // Two statements: the length byte must be consumed before the remaining size is computed
        // (the evaluation order of function arguments is unspecified).
        const std::size_t wanted = choice(MAX_TEXT + 1);
        const std::size_t length = std::min(wanted, _input.size() - _position);
        std::string result{ _input.substr(_position, length) };
        _position += length;
        return result;
    }

    /// @brief Picks one of @p names, or reads a free text (about one choice in eight).
    /// @param[in] names  the names that exist, e.g. the node ids of the flow.
    /// @return a name of @p names or a free text.
    [[nodiscard]] std::string name(const std::vector<std::string> & names)
    {
        constexpr std::uint8_t FREE_TEXT_EVERY = 8;
        if (names.empty() || byte() % FREE_TEXT_EVERY == 0)
        {
            return text();
        }
        return names.at(choice(names.size()));
    }

private:
    std::string_view _input; ///< The fuzz input.
    std::size_t _position{}; ///< Index of the next unread byte.
};

/// @brief Loads the festival example once (GFC_EXAMPLES_DIR, set by CMake).
/// @return the workspace with the power library and the festival flow; aborts if it does not load.
[[nodiscard]] const gfc::app::Workspace & festival()
{
    static const gfc::app::Workspace s_WORKSPACE = []
    {
        const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
        const std::vector<std::filesystem::path> paths{ GFC_EXAMPLES_DIR };
        auto loaded = gfc::app::load(paths, formats);
        if (!loaded.diagnostics.empty() || loaded.flows.size() != 1)
        {
            std::abort();
        }
        return loaded;
    }();
    return s_WORKSPACE;
}

/// @brief Lists the ids of all link types of a catalog, and the empty id that removes a link's type.
/// @param[in] catalog  the catalog.
/// @return the link type ids, then "".
[[nodiscard]] std::vector<std::string> linkTypeIds(const gfc::model::Catalog & catalog)
{
    std::vector<std::string> ids;
    for (const auto & library : catalog.libraries)
    {
        ids.append_range(library.link_types | std::views::transform(&gfc::model::LinkType::id));
    }
    ids.emplace_back();
    return ids;
}

/// @brief Lists the parameter names of the type of the link into a pin.
/// @param[in] catalog  the catalog.
/// @param[in] flow     the flow.
/// @param[in] to       the input pin of the link.
/// @return the names, or an empty list if there is no such link or it has no known type.
[[nodiscard]] std::vector<std::string>
    linkParameterNames(const gfc::model::Catalog & catalog, const gfc::model::Flow & flow, const gfc::model::PinRef & to)
{
    const auto type = flow.findLink(to).and_then(
        [&](const gfc::model::Link & link)
        {
            return catalog.findLinkType(link.type);
        });
    if (!type.has_value())
    {
        return {};
    }
    return type->parameters | std::views::transform(&gfc::model::Parameter::name) | std::ranges::to<std::vector>();
}

/// @brief Lists the ids of all node types of a catalog.
/// @param[in] catalog  the catalog.
/// @return the node type ids.
[[nodiscard]] std::vector<std::string> nodeTypeIds(const gfc::model::Catalog & catalog)
{
    std::vector<std::string> ids;
    for (const auto & library : catalog.libraries)
    {
        for (const auto & type : library.node_types)
        {
            ids.push_back(type.id);
        }
    }
    return ids;
}

/// @brief Lists the ids of all nodes of a flow.
/// @param[in] flow  the flow.
/// @return the node ids.
[[nodiscard]] std::vector<std::string> nodeIds(const gfc::model::Flow & flow)
{
    return flow.nodes | std::views::transform(&gfc::model::Node::id) | std::ranges::to<std::vector>();
}

/// @brief Lists the parameter or pin names of a node's type.
/// @param[in] catalog     the catalog.
/// @param[in] flow        the flow.
/// @param[in] node_id     the node id (may not exist).
/// @param[in] parameters  true for parameter names, false for pin names.
/// @return the names, or an empty list if the node or its type does not exist.
[[nodiscard]] std::vector<std::string>
    memberNames(const gfc::model::Catalog & catalog, const gfc::model::Flow & flow, std::string_view node_id, bool parameters)
{
    const auto node = flow.findNode(node_id);
    if (!node.has_value())
    {
        return {};
    }
    const auto type = catalog.findNodeType(node->type);
    if (!type.has_value())
    {
        return {};
    }
    if (parameters)
    {
        return type->parameters | std::views::transform(&gfc::model::Parameter::name) | std::ranges::to<std::vector>();
    }
    return type->pins | std::views::transform(&gfc::model::PinDeclaration::name) | std::ranges::to<std::vector>();
}

/// @brief Reads a pin reference: a node, one of its pins and an index.
/// @param[in,out] reader   the fuzz input.
/// @param[in]     catalog  the catalog.
/// @param[in]     flow     the flow.
/// @return the pin reference (it may not exist).
[[nodiscard]] gfc::model::PinRef readPin(ByteReader & reader, const gfc::model::Catalog & catalog, const gfc::model::Flow & flow)
{
    std::string node = reader.name(nodeIds(flow));
    std::string pin = reader.name(memberNames(catalog, flow, node, false));
    return { .node = std::move(node), .pin = std::move(pin), .index = reader.choice(MAX_PIN_INDEX + 1) };
}

/// @brief Reads the input pin of a link: mostly one of the flow's links, sometimes any pin.
/// @param[in,out] reader   the fuzz input.
/// @param[in]     catalog  the catalog.
/// @param[in]     flow     the flow.
/// @return the input pin (a link may not end there).
[[nodiscard]] gfc::model::PinRef readLinkEnd(ByteReader & reader, const gfc::model::Catalog & catalog, const gfc::model::Flow & flow)
{
    if (!flow.links.empty() && reader.byte() % 2 == 0)
    {
        return flow.links.at(reader.choice(flow.links.size())).to;
    }
    return readPin(reader, catalog, flow);
}

/// @brief Reads one edit from the input and applies it.
/// @param[in,out] reader   the fuzz input.
/// @param[in]     catalog  the catalog.
/// @param[in]     flow     the flow before the edit.
/// @return the edited flow, or why the edit was refused.
[[nodiscard]] gfc::model::EditResult applyEdit(ByteReader & reader, const gfc::model::Catalog & catalog, const gfc::model::Flow & flow)
{
    switch (static_cast<Edit>(reader.choice(static_cast<std::size_t>(Edit::COUNT))))
    {
    case Edit::ADD_NODE:
        {
            gfc::model::Node node{ .id = reader.text(), .type = reader.name(nodeTypeIds(catalog)), .label = {}, .parameters = {} };
            if (reader.byte() % 2 == 0)
            {
                const auto type = catalog.findNodeType(node.type);
                const std::vector<std::string> names =
                    type.has_value()
                        ? type->parameters | std::views::transform(&gfc::model::Parameter::name) | std::ranges::to<std::vector>()
                        : std::vector<std::string>{};
                std::string name = reader.name(names);
                node.parameters.emplace(std::move(name), gfc::model::ParameterValue{ .value = {}, .text = reader.text() });
            }
            return gfc::model::addNode(catalog, flow, std::move(node));
        }
    case Edit::REMOVE_NODE:
        return gfc::model::removeNode(flow, reader.name(nodeIds(flow)));
    case Edit::SET_PARAMETER:
        {
            std::string node = reader.name(nodeIds(flow));
            std::string name = reader.name(memberNames(catalog, flow, node, true));
            return gfc::model::setParameter(catalog, flow, node, { .name = std::move(name), .text = reader.text() });
        }
    case Edit::CONNECT:
        {
            gfc::model::PinRef from = readPin(reader, catalog, flow);
            gfc::model::PinRef to = readPin(reader, catalog, flow);
            return gfc::model::connect(catalog,
                                       flow,
                                       { .from = std::move(from), .to = std::move(to), .type = {}, .label = {}, .parameters = {} });
        }
    case Edit::DISCONNECT:
        return gfc::model::disconnect(flow, readLinkEnd(reader, catalog, flow));
    case Edit::SET_LINK_TYPE:
        {
            const gfc::model::PinRef to = readLinkEnd(reader, catalog, flow);
            return gfc::model::setLinkType(catalog, flow, to, reader.name(linkTypeIds(catalog)));
        }
    case Edit::SET_LINK_PARAMETER:
        {
            const gfc::model::PinRef to = readLinkEnd(reader, catalog, flow);
            std::string name = reader.name(linkParameterNames(catalog, flow, to));
            return gfc::model::setLinkParameter(catalog, flow, to, { .name = std::move(name), .text = reader.text() });
        }
    case Edit::RECONNECT:
        {
            const gfc::model::PinRef to = readLinkEnd(reader, catalog, flow);
            const auto existing = flow.findLink(to);
            gfc::model::Link moved =
                existing.has_value() ? *existing : gfc::model::Link{ .from = {}, .to = to, .type = {}, .label = {}, .parameters = {} };
            if (reader.byte() % 2 == 0)
            {
                moved.from = readPin(reader, catalog, flow);
            }
            else
            {
                moved.to = readPin(reader, catalog, flow);
            }
            return gfc::model::reconnect(catalog, flow, to, std::move(moved));
        }
    case Edit::SET_NODE_LABEL:
        {
            const std::string node = reader.name(nodeIds(flow));
            return gfc::model::setNodeLabel(flow, node, reader.text());
        }
    case Edit::COUNT:
        break;
    }
    std::unreachable();
}

/// @brief Checks the invariants of an accepted edit: the flow evaluates and survives saving and loading.
/// @param[in] catalog  the catalog.
/// @param[in] flow     the edited flow.
/// @return true if all invariants hold.
[[nodiscard]] bool consistent(const gfc::model::Catalog & catalog, const gfc::model::Flow & flow)
{
    using gfc::io::json::Json;
    if (!gfc::engine::evaluate(catalog, flow).has_value())
    {
        return false;
    }
    const auto saved = Json::parse(Json::write(gfc::model::encodeFlow(catalog, flow)), SOURCE);
    if (!saved.has_value())
    {
        return false;
    }
    const auto reloaded = gfc::model::decodeFlow(catalog, *saved, SOURCE);
    return reloaded.has_value() && *reloaded == flow;
}

} // namespace

/// @brief Fuzz entry point (libFuzzer interface): applies the input as a sequence of user edits to the festival flow.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    const gfc::app::Workspace & workspace = festival();
    const gfc::model::Catalog & catalog = workspace.catalog;
    gfc::model::Flow flow = workspace.flows.front().second;

    ByteReader reader{ gfc::fuzz::asText(data, size) };
    for (std::size_t edit = 0; edit < MAX_EDITS && !reader.done(); ++edit)
    {
        auto result = applyEdit(reader, catalog, flow);
        if (!result.has_value())
        {
            if (result.error().empty())
            {
                std::abort();
            }
            continue;
        }
        flow = std::move(*result);
        if (!consistent(catalog, flow))
        {
            std::abort();
        }
    }
    return 0;
}
