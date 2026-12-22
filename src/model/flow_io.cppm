export module gfc.model:flow_io;

import std;
import gfc.core;
import gfc.data;
import :definitions;
import :edit;
import :flow;
import :reader;

export namespace gfc::model {

/// @brief Format tag of flow documents.
inline constexpr std::string_view FLOW_FORMAT = "gfc.flow/1";

} // namespace gfc::model

namespace gfc::model::detail {

/// @brief Checks the format tag of a flow document.
/// @param[in,out] root  the flow document; receives the error if the tag is missing or wrong.
void checkFormat(ObjectReader & root)
{
    const auto format = root.string("format", Presence::REQUIRED);
    if (format.has_value() && *format != FLOW_FORMAT)
    {
        root.report(root.at("format"), std::format("expected format '{}', got '{}'", FLOW_FORMAT, *format));
    }
}

/// @brief Reads the "libraries" member of a flow document; every library must be loaded.
/// @param[in,out] root     the flow document; receives errors.
/// @param[in] catalog      the loaded libraries.
/// @param[in,out] flow     receives the library ids.
void decodeLibraries(ObjectReader & root, const Catalog & catalog, Flow & flow)
{
    const auto libraries = root.array("libraries", Presence::REQUIRED);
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

/// @brief Reads the optional "parameters" member of a node or a link ("name": "value text").
/// @param[in,out] reader  the node or link object; receives errors.
/// @return the parameters with their texts, still unparsed.
[[nodiscard]] ParameterValues decodeParameterTexts(ObjectReader & reader)
{
    ParameterValues values;
    if (const auto parameters = reader.object("parameters", Presence::OPTIONAL))
    {
        const core::Location location = reader.at("parameters");
        for (const data::Member & member : *parameters)
        {
            const core::Location here = location.child(member.key);
            if (const auto text = stringValue(member.value, here, reader.diagnostics()))
            {
                values.insert_or_assign(member.key, ParameterValue{ .value = {}, .text = *text });
            }
        }
    }
    return values;
}

/// @brief Reads one node object of a flow document (without checking it against the catalog).
/// @param[in,out] reader  the node object; receives errors.
/// @return the node, with the parameter texts still unparsed.
[[nodiscard]] Node decodeNode(ObjectReader & reader)
{
    Node node;
    node.id = reader.string("id", Presence::REQUIRED).value_or("");
    node.type = reader.string("type", Presence::REQUIRED).value_or("");
    node.label = reader.string("label", Presence::OPTIONAL).value_or("");
    node.parameters = decodeParameterTexts(reader);
    reader.finish();
    return node;
}

/// @brief Reads the "nodes" member of a flow document and adds each node with `addNode`.
/// @param[in,out] root   the flow document; receives errors.
/// @param[in] catalog    the loaded libraries.
/// @param[in,out] flow   receives the valid nodes.
void decodeNodes(ObjectReader & root, const Catalog & catalog, Flow & flow)
{
    const auto nodes = root.array("nodes", Presence::REQUIRED);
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

/// @brief Reads one link object of a flow document (without checking it against the catalog).
/// @param[in,out] reader  the link object; receives errors.
/// @return the link with its parameter texts still unparsed, or std::nullopt if a member is missing or a pin
///         reference is malformed.
[[nodiscard]] std::optional<Link> decodeLink(ObjectReader & reader)
{
    const auto from_text = reader.string("from", Presence::REQUIRED);
    const auto to_text = reader.string("to", Presence::REQUIRED);
    std::string type = reader.string("type", Presence::OPTIONAL).value_or("");
    std::string label = reader.string("label", Presence::OPTIONAL).value_or("");
    ParameterValues parameters = decodeParameterTexts(reader);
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
    Link link;
    link.from = *from;
    link.to = *to;
    link.type = std::move(type);
    link.label = std::move(label);
    link.parameters = std::move(parameters);
    return link;
}

/// @brief Reads the optional "links" member of a flow document and adds each link with `connect`.
/// @param[in,out] root   the flow document; receives errors.
/// @param[in] catalog    the loaded libraries.
/// @param[in,out] flow   receives the valid links.
void decodeLinks(ObjectReader & root, const Catalog & catalog, Flow & flow)
{
    const auto links = root.array("links", Presence::OPTIONAL);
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

/// @brief Appends the label and the parameters of a node or a link to its object, if there are any.
/// @param[in,out] object  the node or link object.
/// @param[in] label       the label.
/// @param[in] values      the parameter values.
void encodeLabelAndParameters(data::Object & object, const std::string & label, const ParameterValues & values)
{
    if (!label.empty())
    {
        object.push_back({ .key = "label", .value = data::Value{ label } });
    }
    if (!values.empty())
    {
        data::Object parameters;
        for (const auto & [name, parameter] : values)
        {
            parameters.push_back({ .key = name, .value = data::Value{ parameter.text } });
        }
        object.push_back({ .key = "parameters", .value = data::Value{ std::move(parameters) } });
    }
}

/// @brief Encodes one node of a flow.
/// @param[in] node  the node.
/// @return the node object; label and parameters only if there are any.
[[nodiscard]] data::Value encodeNode(const Node & node)
{
    data::Object object{
        { .key = "id", .value = data::Value{ node.id } },
        { .key = "type", .value = data::Value{ node.type } },
    };
    encodeLabelAndParameters(object, node.label, node.parameters);
    return data::Value{ std::move(object) };
}

/// @brief Encodes the links of a flow.
/// @param[in] catalog  the loaded libraries (to know which pins are groups).
/// @param[in] flow     the flow.
/// @return one object with "from" and "to" per link, and type, label and parameters if it has them.
[[nodiscard]] data::Array encodeLinks(const Catalog & catalog, const Flow & flow)
{
    // A pin that cannot be resolved is written as a single pin; the flow is saved as it is.
    const auto written = [&](const PinRef & ref)
    {
        return data::Value{ writtenPin(catalog, flow, ref) };
    };
    const auto encode_link = [&](const Link & link)
    {
        data::Object object{
            { .key = "from", .value = written(link.from) },
            { .key = "to", .value = written(link.to) },
        };
        if (link.typed())
        {
            object.push_back({ .key = "type", .value = data::Value{ link.type } });
        }
        encodeLabelAndParameters(object, link.label, link.parameters);
        return data::Value{ std::move(object) };
    };
    return flow.links | std::views::transform(encode_link) | std::ranges::to<data::Array>();
}

} // namespace gfc::model::detail

export namespace gfc::model {

/// @brief Decodes a flow document.
///
/// Nodes and links go through the same edit operations as interactive edits (`addNode`, `connect`),
/// so a loaded flow obeys exactly the same rules. The same operations complete `Flow::libraries`: it names
/// every library whose types the flow uses, also if the document leaves one out.
/// @param[in] catalog   the loaded libraries.
/// @param[in] document  the flow document (any format, see ARC-008).
/// @param[in] source    file path or name used in diagnostics.
/// @return the flow, or all errors found.
[[nodiscard]] std::expected<Flow, core::Diagnostics>
    decodeFlow(const Catalog & catalog, const data::Value & document, std::string_view source)
{
    const auto diagnostics = std::make_shared<core::Diagnostics>();
    core::Location whole_document{ .source = std::string{ source }, .pointer = {}, .column = std::nullopt };
    detail::ObjectReader root{ document, std::move(whole_document), diagnostics };
    if (!root.valid())
    {
        return std::unexpected{ std::move(*diagnostics) };
    }
    detail::checkFormat(root);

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
    const auto to_value = [](const std::string & id)
    {
        return data::Value{ id };
    };
    auto libraries = flow.libraries | std::views::transform(to_value) | std::ranges::to<data::Array>();
    auto nodes = flow.nodes | std::views::transform(detail::encodeNode) | std::ranges::to<data::Array>();
    auto links = detail::encodeLinks(catalog, flow);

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
