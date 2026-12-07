export module gfc.model:flow_io;

import std;
import gfc.core;
import gfc.data;
import :definitions;
import :edit;
import :flow;
import :reader;

namespace gfc::model::detail {

/// @brief Reads the "libraries" member of a flow document; every library must be loaded.
/// @param[in,out] root     the flow document; receives errors.
/// @param[in] catalog      the loaded libraries.
/// @param[in,out] flow     receives the library ids.
void decodeLibraries(ObjectReader & root, const Catalog & catalog, Flow & flow)
{
    const auto libraries = root.array("libraries", true);
    if (!libraries.has_value())
    {
        return;
    }
    for (const auto [index, element] : core::indexed(*libraries))
    {
        const core::Location location = root.at("libraries").child(index);
        const auto id = stringValue(element, location, root.diagnostics());
        if (!id.has_value())
        {
            continue;
        }
        if (!catalog.findLibrary(*id).has_value())
        {
            root.report(location, std::format("library '{}' is not loaded", *id));
        }
        flow.libraries.push_back(*id);
    }
}

/// @brief Reads one node object of a flow document (without checking it against the catalog).
/// @param[in,out] reader  the node object; receives errors.
/// @return the node, with the parameter texts still unparsed.
[[nodiscard]] Node decodeNode(ObjectReader & reader)
{
    Node node;
    node.id = reader.string("id", true).value_or("");
    node.type = reader.string("type", true).value_or("");
    node.label = reader.string("label", false).value_or("");
    if (const auto parameters = reader.object("parameters", false))
    {
        for (const data::Member & member : *parameters)
        {
            if (const auto text = stringValue(member.value, reader.at("parameters").child(member.key), reader.diagnostics()))
            {
                node.parameters.insert_or_assign(member.key, ParameterValue{ .value = {}, .text = *text });
            }
        }
    }
    reader.finish();
    return node;
}

/// @brief Reads the "nodes" member of a flow document and adds each node with `addNode`.
/// @param[in,out] root   the flow document; receives errors.
/// @param[in] catalog    the loaded libraries.
/// @param[in,out] flow   receives the valid nodes.
void decodeNodes(ObjectReader & root, const Catalog & catalog, Flow & flow)
{
    const auto nodes = root.array("nodes", true);
    if (!nodes.has_value())
    {
        return;
    }
    for (const auto [index, element] : core::indexed(*nodes))
    {
        ObjectReader reader = root.child(element, root.at("nodes").child(index));
        auto added = addNode(catalog, flow, decodeNode(reader));
        if (added.has_value())
        {
            flow = std::move(*added);
        }
        else
        {
            reader.report(reader.location(), added.error());
        }
    }
}

/// @brief Reads one link object of a flow document.
/// @param[in,out] reader  the link object; receives errors.
/// @return the link, or std::nullopt if a member is missing or a pin reference is malformed.
[[nodiscard]] std::optional<Link> decodeLink(ObjectReader & reader)
{
    const auto from_text = reader.string("from", true);
    const auto to_text = reader.string("to", true);
    reader.finish();
    if (!from_text.has_value() || !to_text.has_value())
    {
        return std::nullopt;
    }
    const auto from = parsePinRef(*from_text);
    const auto to = parsePinRef(*to_text);
    if (!from.has_value() || !to.has_value())
    {
        reader.report(reader.location(), "pins are written as 'node.pin' or 'node.pin[index]'");
        return std::nullopt;
    }
    return Link{ .from = *from, .to = *to };
}

/// @brief Reads the optional "links" member of a flow document and adds each link with `connect`.
/// @param[in,out] root   the flow document; receives errors.
/// @param[in] catalog    the loaded libraries.
/// @param[in,out] flow   receives the valid links.
void decodeLinks(ObjectReader & root, const Catalog & catalog, Flow & flow)
{
    const auto links = root.array("links", false);
    if (!links.has_value())
    {
        return;
    }
    for (const auto [index, element] : core::indexed(*links))
    {
        ObjectReader reader = root.child(element, root.at("links").child(index));
        const auto link = decodeLink(reader);
        if (!link.has_value())
        {
            continue;
        }
        auto connected = connect(catalog, flow, *link);
        if (connected.has_value())
        {
            flow = std::move(*connected);
        }
        else
        {
            reader.report(reader.location(), connected.error());
        }
    }
}

} // namespace gfc::model::detail

export namespace gfc::model {

/// @brief Format tag of flow documents.
inline constexpr std::string_view FLOW_FORMAT = "gfc.flow/1";

/// @brief Decodes a flow document.
///
/// Nodes and links go through the same edit operations as interactive edits (`addNode`, `connect`),
/// so a loaded flow obeys exactly the same rules.
/// @param[in] catalog   the loaded libraries.
/// @param[in] document  the flow document (any format, see ARC-008).
/// @param[in] source    file path or name used in diagnostics.
/// @return the flow, or all errors found.
[[nodiscard]] std::expected<Flow, core::Diagnostics>
    decodeFlow(const Catalog & catalog, const data::Value & document, std::string_view source)
{
    const auto diagnostics = std::make_shared<core::Diagnostics>();
    detail::ObjectReader root{ document,
                               core::Location{ .source = std::string{ source }, .pointer = {}, .column = std::nullopt },
                               diagnostics };
    if (!root.valid())
    {
        return std::unexpected{ std::move(*diagnostics) };
    }
    if (const auto format = root.string("format", true); format.has_value() && *format != FLOW_FORMAT)
    {
        root.report(root.at("format"), std::format("expected format '{}', got '{}'", FLOW_FORMAT, *format));
    }

    Flow flow;
    detail::decodeLibraries(root, catalog, flow);
    detail::decodeNodes(root, catalog, flow);
    detail::decodeLinks(root, catalog, flow);
    if (const auto layout = root.optional("layout"))
    {
        flow.layout = *layout;
    }
    root.finish();

    if (core::hasErrors(*diagnostics))
    {
        return std::unexpected{ std::move(*diagnostics) };
    }
    return flow;
}

/// @brief Encodes a flow as a document tree (GUI-005); `decodeFlow` reads it back to an equal flow.
/// @param[in] catalog  the loaded libraries (to know which pins are groups).
/// @param[in] flow     the flow.
/// @return the document tree.
[[nodiscard]] data::Value encodeFlow(const Catalog & catalog, const Flow & flow)
{
    auto libraries = flow.libraries
                     | std::views::transform(
                         [](const std::string & id)
                         {
                             return data::Value{ id };
                         })
                     | std::ranges::to<data::Array>();

    data::Array nodes;
    for (const Node & node : flow.nodes)
    {
        data::Object object{
            { .key = "id", .value = data::Value{ node.id } },
            { .key = "type", .value = data::Value{ node.type } },
        };
        if (!node.label.empty())
        {
            object.push_back({ .key = "label", .value = data::Value{ node.label } });
        }
        if (!node.parameters.empty())
        {
            data::Object parameters;
            for (const auto & [name, parameter] : node.parameters)
            {
                parameters.push_back({ .key = name, .value = data::Value{ parameter.text } });
            }
            object.push_back({ .key = "parameters", .value = data::Value{ std::move(parameters) } });
        }
        nodes.push_back(data::Value{ std::move(object) });
    }

    const auto is_group = [&](const PinRef & ref)
    {
        const auto resolved = resolvePin(catalog, flow, ref);
        return resolved.has_value() && resolved->count > 1;
    };
    auto links = flow.links
                 | std::views::transform(
                     [&](const Link & link)
                     {
                         return data::object({
                             { .key = "from", .value = data::Value{ toString(link.from, is_group(link.from)) } },
                             { .key = "to", .value = data::Value{ toString(link.to, is_group(link.to)) } },
                         });
                     })
                 | std::ranges::to<data::Array>();

    data::Object document{
        { .key = "format", .value = data::Value{ std::string{ FLOW_FORMAT } } },
        { .key = "libraries", .value = data::Value{ std::move(libraries) } },
        { .key = "nodes", .value = data::Value{ std::move(nodes) } },
        { .key = "links", .value = data::Value{ std::move(links) } },
    };
    if (!flow.layout.isNull())
    {
        document.push_back({ .key = "layout", .value = flow.layout });
    }
    return data::Value{ std::move(document) };
}

} // namespace gfc::model
