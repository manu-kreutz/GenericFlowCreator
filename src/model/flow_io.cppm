export module gfc.model:flow_io;

import std;
import gfc.core;
import gfc.data;
import :definitions;
import :edit;
import :flow;
import :library_reference;
import :reader;
import :rules;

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
    for (LocatedReference & reference : readLibraryReferences(root, "libraries", Presence::REQUIRED))
    {
        if (!catalog.findLibrary(reference.library.id).has_value())
        {
            root.report(std::move(reference.location), std::format("library {} is not loaded", referenceText(reference.library)));
        }
        flow.libraries.push_back(std::move(reference.library.id));
    }
}

/// @brief Encodes the libraries of a flow with the versions that are loaded, because these gave its results.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow.
/// @return per library an object with id and version; only the id for one that is not loaded.
[[nodiscard]] data::Array encodeLibraries(const Catalog & catalog, const Flow & flow)
{
    const auto encode_library = [&catalog](const std::string & id)
    {
        const auto library = catalog.findLibrary(id);
        if (!library.has_value())
        {
            return data::Value{ id };
        }
        data::Object reference{
            { .key = "id", .value = data::Value{ id } },
            { .key = "version", .value = data::Value{ library->version } },
        };
        return data::Value{ std::move(reference) };
    };
    return flow.libraries | std::views::transform(encode_library) | std::ranges::to<data::Array>();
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

/// @brief Reads the "nodes" member of a flow document and adds each node to the flow.
/// @param[in,out] root     the flow document; receives errors.
/// @param[in] catalog      the loaded libraries.
/// @param[in,out] builder  receives the valid nodes.
void decodeNodes(ObjectReader & root, const Catalog & catalog, FlowBuilder & builder)
{
    const auto nodes = root.array("nodes", Presence::REQUIRED);
    if (!nodes.has_value())
    {
        return;
    }
    for (const auto [index, element] : core::indexed(*nodes))
    {
        ObjectReader reader = root.child(element, root.at("nodes").child(index));
        const auto added = builder.addNode(catalog, decodeNode(reader));
        if (!added.has_value())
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

/// @brief Reads the optional "links" member of a flow document and adds each link to the flow.
/// @param[in,out] root     the flow document; receives errors, also for links that close a cycle.
/// @param[in] catalog      the loaded libraries.
/// @param[in,out] builder  receives the valid links.
void decodeLinks(ObjectReader & root, const Catalog & catalog, FlowBuilder & builder)
{
    const auto links = root.array("links", Presence::OPTIONAL);
    if (!links.has_value())
    {
        return;
    }
    std::vector<std::size_t> elements; // per link of the flow: its position in the document
    for (const auto [index, element] : core::indexed(*links))
    {
        ObjectReader reader = root.child(element, root.at("links").child(index));
        auto link = decodeLink(reader);
        if (!link.has_value())
        {
            continue;
        }
        const auto added = builder.addLink(catalog, std::move(*link));
        if (added.has_value())
        {
            elements.push_back(index);
        }
        else
        {
            reader.report(reader.location(), added.error());
        }
    }
    for (const std::size_t closing : cycleClosingLinks(builder.flow()))
    {
        root.report(root.at("links").child(elements.at(closing)), cycleReason(builder.flow().links.at(closing)));
    }
}

/// @brief Reads the optional "checks" member of a flow document. The formulas are kept as text: one that does not
/// fit the flow is reported by `checkErrors` and does not keep the flow from being opened.
/// @param[in,out] root  the flow document; receives errors.
/// @param[in,out] flow  receives the checks.
void decodeChecks(ObjectReader & root, Flow & flow)
{
    const auto checks = root.array("checks", Presence::OPTIONAL);
    if (!checks.has_value())
    {
        return;
    }
    for (const auto [index, element] : core::indexed(*checks))
    {
        ObjectReader reader = root.child(element, root.at("checks").child(index));
        if (auto check = readCheck(reader))
        {
            flow.checks.push_back({
                .condition = std::move(check->condition),
                .severity = check->severity,
                .message = std::move(check->message),
            });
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
    const IndexedNodes nodes{ flow };
    const auto written = [&](const PinRef & ref)
    {
        return data::Value{ writtenPin(catalog, nodes, ref) };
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

/// @brief Encodes one check of a flow.
/// @param[in] check  the check.
/// @return the check object; the severity only if it is not the default.
[[nodiscard]] data::Value encodeCheck(const FlowCheck & check)
{
    data::Object object{
        { .key = "condition", .value = data::Value{ check.condition } },
    };
    if (check.severity != DEFAULT_CHECK_SEVERITY)
    {
        object.push_back({ .key = "severity", .value = data::Value{ std::string{ core::toString(check.severity) } } });
    }
    object.push_back({ .key = "message", .value = data::Value{ check.message } });
    return data::Value{ std::move(object) };
}

} // namespace gfc::model::detail

export namespace gfc::model {

/// @brief Decodes a flow document.
///
/// Nodes and links are added with the same `FlowBuilder` as by interactive edits, so a loaded flow obeys
/// exactly the same rules. The builder also completes `Flow::libraries`: it names every library whose types
/// the flow uses, also if the document leaves one out.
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

    Flow with_libraries;
    detail::decodeLibraries(root, catalog, with_libraries);
    FlowBuilder builder{ std::move(with_libraries) };
    detail::decodeNodes(root, catalog, builder);
    detail::decodeLinks(root, catalog, builder);
    Flow flow = std::move(builder).finish();
    flow.schema = detail::schemaAddress(root);
    detail::decodeChecks(root, flow);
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

/// @brief Lists the libraries that a flow document names, without checking the document.
/// @param[in] document  the flow document.
/// @return the libraries, as far as they can be read; decodeFlow() reports what is wrong with the others.
[[nodiscard]] std::vector<LibraryReference> namedLibraries(const data::Value & document)
{
    return detail::peekLibraryReferences(document, "libraries", "") | std::views::transform(&detail::LocatedReference::library)
           | std::ranges::to<std::vector>();
}

/// @brief Warns about loaded libraries that do not fit the versions a flow was made with (GEN-007). The flow can
/// still be opened, but it may give other results, or errors that these warnings explain.
/// @param[in] catalog   the loaded libraries.
/// @param[in] document  the flow document.
/// @param[in] source    file path or name used in the warnings.
/// @return one warning per library whose loaded version does not fit.
[[nodiscard]] core::Diagnostics versionWarnings(const Catalog & catalog, const data::Value & document, std::string_view source)
{
    core::Diagnostics warnings;
    for (const auto & [wanted, location] : detail::peekLibraryReferences(document, "libraries", source))
    {
        const auto library = catalog.findLibrary(wanted.id);
        if (library.has_value() && !detail::versionFits(*library, wanted))
        {
            constexpr std::string_view MESSAGE = "the flow was made with library {}, but {} is loaded: check the results";
            std::string message = std::format(MESSAGE, detail::referenceText(wanted), library->version);
            warnings.push_back(core::warning(location.child("version"), std::move(message)));
        }
    }
    return warnings;
}

/// @brief Encodes a flow as a document tree (GUI-005); `decodeFlow` reads it back to an equal flow.
/// @param[in] catalog  the loaded libraries (for their versions, and to know which pins are groups).
/// @param[in] flow     the flow.
/// @return the document tree.
[[nodiscard]] data::Value encodeFlow(const Catalog & catalog, const Flow & flow)
{
    auto libraries = detail::encodeLibraries(catalog, flow);
    auto nodes = flow.nodes | std::views::transform(detail::encodeNode) | std::ranges::to<data::Array>();
    auto links = detail::encodeLinks(catalog, flow);

    data::Object document{
        { .key = "format", .value = data::Value{ std::string{ FLOW_FORMAT } } },
        { .key = "libraries", .value = data::Value{ std::move(libraries) } },
        { .key = "nodes", .value = data::Value{ std::move(nodes) } },
        { .key = "links", .value = data::Value{ std::move(links) } },
    };
    if (!flow.schema.empty())
    {
        document.insert(document.begin(), { .key = "$schema", .value = data::Value{ flow.schema } });
    }
    if (!flow.checks.empty())
    {
        auto checks = flow.checks | std::views::transform(detail::encodeCheck) | std::ranges::to<data::Array>();
        document.push_back({ .key = "checks", .value = data::Value{ std::move(checks) } });
    }
    if (!flow.layout.isNull())
    {
        document.push_back({ .key = "layout", .value = flow.layout });
    }
    return data::Value{ std::move(document) };
}

} // namespace gfc::model
