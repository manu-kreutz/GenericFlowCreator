module;

#include "gfc/contracts.hpp"

export module gfc.model:library_io;

import std;
import gfc.core;
import gfc.data;
import gfc.expr;
import gfc.units;
import :definitions;
import :reader;

export namespace gfc::model {

/// Format tag of library documents.
inline constexpr std::string_view LIBRARY_FORMAT = "gfc.library/1";

} // namespace gfc::model

namespace gfc::model::detail {

/// The names visible while a node type is decoded.
struct NodeScopes
{
    expr::Scope formulas; ///< What formulas may read: parameters, input pin fields and earlier values.
    expr::Scope outputs;  ///< The fields of the output pins, which the "outputs" formulas assign.
};

/// What node types and link types share while they are decoded: parameters, named values and checks, the
/// names claimed so far and the names formulas see.
struct RulesDraft
{
    std::vector<Parameter> parameters; ///< The parameters decoded so far.
    std::vector<Definition> values;    ///< The named values decoded so far.
    std::vector<Check> checks;         ///< The checks decoded so far.
    std::set<std::string> names;       ///< Names of parameters, pins, fields and values, which share one namespace.
    NodeScopes scopes;                 ///< What formulas may read and what the output formulas of a node type assign.
};

/// A node type while it is decoded.
struct NodeTypeDraft
{
    NodeType type;    ///< The header, pins and outputs decoded so far.
    RulesDraft rules; ///< The parameters, values and checks decoded so far, and the names they see.
};

/// A link type while it is decoded.
struct LinkTypeDraft
{
    LinkType type;    ///< The header and connectors decoded so far.
    RulesDraft rules; ///< The parameters, values and checks decoded so far, and the names they see.
};

/// How a pin direction is written in library files.
struct DirectionName
{
    std::string_view name; ///< The written name.
    Direction direction;   ///< The direction it stands for.
};

/// The written names of all pin directions.
inline constexpr std::array DIRECTION_NAMES{
    DirectionName{ .name = "input", .direction = Direction::INPUT },
    DirectionName{ .name = "output", .direction = Direction::OUTPUT },
};

/// The severities a check may have; written as core::toString names them.
inline constexpr std::array CHECK_SEVERITIES{ core::Severity::INFO, core::Severity::WARNING, core::Severity::ERROR };

/// The severity of a check that does not name one.
inline constexpr core::Severity DEFAULT_CHECK_SEVERITY = core::Severity::ERROR;

/// Decodes one element of an array member, given the element and where it is.
using ElementDecoder = std::function_ref<void(const data::Value &, const core::Location &)>;

/// @brief Decodes every element of an array member.
/// @param[in,out] reader  the object holding the array; receives the error if a required array is missing.
/// @param[in] key         the member name.
/// @param[in] presence    whether the array must be there.
/// @param[in] decode      called with each element and its location.
void forEachElement(ObjectReader & reader, std::string_view key, Presence presence, ElementDecoder decode)
{
    const auto elements = reader.array(key, presence);
    if (!elements.has_value())
    {
        return;
    }
    const core::Location location = reader.at(key);
    for (const auto [index, element] : core::indexed(*elements))
    {
        decode(element, location.child(index));
    }
}

/// Collects the parts of a check message, merging adjacent text into one part.
class MessageBuilder
{
public:
    /// @brief Appends literal text.
    /// @param[in] text  the text.
    void addText(std::string_view text)
    {
        _literal += text;
    }

    /// @brief Appends a formula whose value is shown in the message.
    /// @param[in] formula  the checked formula.
    void addFormula(expr::CheckedExpression formula)
    {
        flushText();
        _parts.emplace_back(std::move(formula));
    }

    /// @brief Ends the message.
    /// @return the text and formula parts in order.
    [[nodiscard]] std::vector<MessagePart> parts() &&
    {
        flushText();
        return std::move(_parts);
    }

private:
    /// @brief Turns the text collected so far into a part.
    void flushText()
    {
        if (_literal.empty())
        {
            return;
        }
        _parts.emplace_back(std::move(_literal));
        _literal.clear();
    }

    std::vector<MessagePart> _parts; ///< The finished parts.
    std::string _literal;            ///< Text not yet turned into a part.
};

/// @brief Tells whether a brace in a message is doubled, which stands for a literal brace.
/// @param[in] text   the message text.
/// @param[in] brace  the position of a '{' or '}' in @p text.
/// @return true if the next character is the same brace.
[[nodiscard]] bool isEscapedBrace(std::string_view text, std::size_t brace)
{
    const std::size_t next = brace + 1;
    return next < text.size() && text.at(next) == text.at(brace);
}

/// Decodes one library document into a catalog; collects all errors instead of stopping at the first.
class LibraryDecoder
{
public:
    /// @brief Prepares decoding into a catalog.
    /// @param[in] catalog  the catalog to extend; the decoder owns it until `result` is called.
    /// @param[in] source   file path or name used in diagnostics.
    LibraryDecoder(Catalog catalog, std::string source) :
        _catalog{ std::move(catalog) },
        _source{ std::move(source) }
    {}

    /// @brief Decodes a library document into the catalog.
    /// @param[in] document  the library document.
    void decode(const data::Value & document)
    {
        const core::Location whole_document{ .source = _source, .pointer = {}, .column = std::nullopt };
        ObjectReader root{ document, whole_document, _diagnostics };
        if (!root.valid())
        {
            return;
        }
        checkFormat(root);
        std::ignore = schemaAddress(root); // for editors; libraries are never written, so it need not be kept
        Library library = decodeHeader(root);
        if (const auto sets = root.object("index_sets", Presence::OPTIONAL))
        {
            decodeIndexSets(*sets, root.at("index_sets"));
        }
        const auto decode_kind = [this](const data::Value & element, const core::Location & location)
        {
            decodeKind(element, location);
        };
        forEachElement(root, "kinds", Presence::OPTIONAL, decode_kind);
        const auto decode_unit = [this](const data::Value & element, const core::Location & location)
        {
            decodeUnit(element, location);
        };
        forEachElement(root, "units", Presence::OPTIONAL, decode_unit);
        const auto decode_pin_type = [this, &library](const data::Value & element, const core::Location & location)
        {
            decodePinType(element, location, library);
        };
        forEachElement(root, "pin_types", Presence::OPTIONAL, decode_pin_type);
        // Pin types must be visible while node types are checked.
        _catalog.libraries.push_back(std::move(library));
        const auto decode_node_type = [this](const data::Value & element, const core::Location & location)
        {
            decodeNodeType(element, location, _catalog.libraries.back());
        };
        forEachElement(root, "node_types", Presence::OPTIONAL, decode_node_type);
        const auto decode_link_type = [this](const data::Value & element, const core::Location & location)
        {
            decodeLinkType(element, location, _catalog.libraries.back());
        };
        forEachElement(root, "link_types", Presence::OPTIONAL, decode_link_type);
        root.finish();
    }

    /// @brief Ends decoding.
    /// @return the extended catalog, or all errors found.
    [[nodiscard]] std::expected<Catalog, core::Diagnostics> result() &&
    {
        if (core::hasErrors(*_diagnostics))
        {
            return std::unexpected{ std::move(*_diagnostics) };
        }
        return std::move(_catalog);
    }

private:
    /// @brief Reports an error.
    /// @param[in] location  where the error is.
    /// @param[in] message   what is wrong.
    void report(const core::Location & location, std::string message)
    {
        _diagnostics->push_back(core::error(location, std::move(message)));
    }

    /// @brief Checks the format tag of the document.
    /// @param[in,out] root  the document object; receives the error if the tag is missing or wrong.
    static void checkFormat(ObjectReader & root)
    {
        const auto format = root.string("format", Presence::REQUIRED);
        if (format.has_value() && *format != LIBRARY_FORMAT)
        {
            root.report(root.at("format"), std::format("expected format '{}', got '{}'", LIBRARY_FORMAT, *format));
        }
    }

    /// @brief Decodes the "library" header: id, version and description.
    /// @param[in,out] root  the document object; receives the errors.
    /// @return the library without pin types and node types.
    [[nodiscard]] Library decodeHeader(ObjectReader & root)
    {
        Library library;
        library.source = _source;
        const auto header = root.required("library");
        if (!header.has_value())
        {
            return library;
        }
        ObjectReader reader{ *header, root.at("library"), _diagnostics };
        library.id = reader.string("id", Presence::REQUIRED).value_or("");
        library.version = reader.string("version", Presence::REQUIRED).value_or("");
        library.description = reader.string("description", Presence::OPTIONAL).value_or("");
        reader.finish();
        if (_catalog.findLibrary(library.id).has_value())
        {
            root.report(root.at("library"), std::format("library '{}' is already loaded", library.id));
        }
        return library;
    }

    /// @brief Decodes index sets such as "phases": ["L1", "L2", "L3"].
    /// A name may be defined again by another library only with the same labels.
    /// @param[in] sets      the index sets by name.
    /// @param[in] location  where they are.
    void decodeIndexSets(const data::Object & sets, const core::Location & location)
    {
        for (const data::Member & member : sets)
        {
            const core::Location here = location.child(member.key);
            const auto labels = member.value.asArray();
            if (!labels.has_value() || labels->empty())
            {
                report(here, "an index set needs a non-empty array of labels");
                continue;
            }
            std::vector<std::string> names = decodeLabels(*labels, here);
            if (const auto existing = _catalog.index_sets.find(member.key);
                existing != _catalog.index_sets.end() && existing->second != names)
            {
                report(here, std::format("index set '{}' is already defined with other labels", member.key));
                continue;
            }
            _catalog.index_sets.insert_or_assign(member.key, std::move(names));
        }
    }

    /// @brief Decodes the labels of an index set; each must be a unique identifier.
    /// @param[in] labels    the label strings.
    /// @param[in] location  where they are.
    /// @return the valid labels in order; the others are reported.
    [[nodiscard]] std::vector<std::string> decodeLabels(const data::Array & labels, const core::Location & location)
    {
        std::vector<std::string> names;
        for (const auto [index, element] : core::indexed(labels))
        {
            const core::Location here = location.child(index);
            const auto label = stringValue(element, here, *_diagnostics);
            if (!label.has_value())
            {
                continue;
            }
            if (!isIdentifier(*label) || std::ranges::contains(names, *label))
            {
                report(here, std::format("'{}' is not a valid, unique label", *label));
                continue;
            }
            names.push_back(*label);
        }
        return names;
    }

    /// @brief Decodes an additional kind, defined by a unit expression of known units.
    /// @param[in] value     the kind definition.
    /// @param[in] location  where it is.
    void decodeKind(const data::Value & value, const core::Location & location)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto name = reader.string("name", Presence::REQUIRED);
        const auto unit = reader.string("unit", Presence::REQUIRED);
        reader.finish();
        if (!name.has_value() || !unit.has_value())
        {
            return;
        }
        const auto parsed = units::parseUnit(*unit, _catalog.registry);
        if (!parsed.has_value())
        {
            report(reader.at("unit").at(parsed.error().column), parsed.error().message);
            return;
        }
        if (const auto added = _catalog.registry.addKind(*name, parsed->dimension); !added.has_value())
        {
            report(reader.at("name"), added.error());
        }
    }

    /// @brief Decodes an additional unit, defined as a quantity of known units ("equals").
    /// @param[in] value     the unit definition.
    /// @param[in] location  where it is.
    void decodeUnit(const data::Value & value, const core::Location & location)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto symbol = reader.string("symbol", Presence::REQUIRED);
        const auto equals = reader.string("equals", Presence::REQUIRED);
        const auto kind_name = reader.string("kind", Presence::OPTIONAL);
        reader.finish();
        if (!symbol.has_value() || !equals.has_value())
        {
            return;
        }
        const auto quantity = units::parseQuantity(*equals, _catalog.registry);
        if (!quantity.has_value())
        {
            report(reader.at("equals").at(quantity.error().column), quantity.error().message);
            return;
        }
        const auto kind = unitKind(reader, kind_name, *quantity, *symbol);
        if (!kind.has_value())
        {
            return;
        }
        const units::Unit unit{ .symbol = *symbol, .kind = *kind, .factor = quantity->value, .display = true };
        if (const auto added = _catalog.registry.addUnit(unit); !added.has_value())
        {
            report(reader.at("symbol"), added.error());
        }
    }

    /// @brief Determines the kind of a new unit: the declared one, else the kind of its defining quantity.
    /// @param[in,out] reader  the unit object; receives the error.
    /// @param[in] kind_name   the declared kind, if any.
    /// @param[in] quantity    the quantity that defines the unit.
    /// @param[in] symbol      the unit symbol, for the error message.
    /// @return the kind, or std::nullopt if it is unknown or does not match the dimension of @p quantity.
    [[nodiscard]] std::optional<units::KindId> unitKind(ObjectReader & reader,
                                                        const std::optional<std::string> & kind_name,
                                                        const units::Quantity & quantity,
                                                        std::string_view symbol) const
    {
        std::optional<units::KindId> kind = quantity.kind;
        if (kind_name.has_value())
        {
            kind = _catalog.registry.findKind(*kind_name);
            if (!kind.has_value())
            {
                reader.report(reader.at("kind"), std::format("unknown kind '{}'", *kind_name));
                return std::nullopt;
            }
        }
        if (!kind.has_value() || _catalog.registry.kind(*kind).dimension != quantity.dimension)
        {
            reader.report(
                reader.location(),
                std::format("unit '{}' needs a 'kind' that matches the dimension {}", symbol, units::toString(quantity.dimension)));
            return std::nullopt;
        }
        return kind;
    }

    /// @brief Reads a required member naming a kind.
    /// @param[in,out] reader  the object; receives the error if the kind is unknown.
    /// @param[in] key         the member name.
    /// @return the kind, or std::nullopt if the member is missing or the kind is unknown.
    [[nodiscard]] std::optional<units::KindId> kind(ObjectReader & reader, std::string_view key) const
    {
        const auto name = reader.string(key, Presence::REQUIRED);
        if (!name.has_value())
        {
            return std::nullopt;
        }
        const auto found = _catalog.registry.findKind(*name);
        if (!found.has_value())
        {
            reader.report(reader.at(key), std::format("unknown kind '{}'", *name));
        }
        return found;
    }

    /// @brief Decodes a pin type with its fields.
    /// @param[in] value       the pin type definition.
    /// @param[in] location    where it is.
    /// @param[in,out] library receives the pin type.
    void decodePinType(const data::Value & value, const core::Location & location, Library & library)
    {
        ObjectReader reader{ value, location, _diagnostics };
        PinType pin_type;
        pin_type.id = reader.string("id", Presence::REQUIRED).value_or("");
        pin_type.description = reader.string("description", Presence::OPTIONAL).value_or("");
        if (_catalog.findPinType(pin_type.id).has_value() || std::ranges::contains(library.pin_types, pin_type.id, &PinType::id))
        {
            reader.report(reader.at("id"), std::format("pin type '{}' is already defined", pin_type.id));
        }
        const auto decode_field = [this, &pin_type](const data::Value & element, const core::Location & field_location)
        {
            decodeField(element, field_location, pin_type);
        };
        forEachElement(reader, "fields", Presence::REQUIRED, decode_field);
        reader.finish();
        library.pin_types.push_back(std::move(pin_type));
    }

    /// @brief Decodes a field of a pin type.
    /// @param[in] value          the field definition.
    /// @param[in] location       where it is.
    /// @param[in,out] pin_type   receives the field.
    void decodeField(const data::Value & value, const core::Location & location, PinType & pin_type)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto name = reader.string("name", Presence::REQUIRED);
        const auto field_kind = kind(reader, "kind");
        const auto over = reader.string("over", Presence::OPTIONAL);
        reader.finish();
        if (name.has_value() && (!isIdentifier(*name) || std::ranges::contains(pin_type.fields, *name, &Field::name)))
        {
            reader.report(reader.at("name"), std::format("'{}' is not a valid, unique field name", *name));
            return;
        }
        if (over.has_value() && !_catalog.index_sets.contains(*over))
        {
            reader.report(reader.at("over"), std::format("unknown index set '{}'", *over));
            return;
        }
        if (name.has_value() && field_kind.has_value())
        {
            pin_type.fields.push_back({ .name = *name, .kind = *field_kind, .index_set = over });
        }
    }

    /// @brief Reserves a name of a node type (parameters, pins and values share one namespace).
    /// @param[in,out] names   the names used so far; receives @p name.
    /// @param[in] name        the new name.
    /// @param[in,out] reader  the object; receives the error if the name is invalid or taken.
    /// @param[in] key         the member holding the name, for the error location.
    /// @return true if the name is valid and was free.
    [[nodiscard]] static bool
        claimName(std::set<std::string> & names, const std::string & name, ObjectReader & reader, std::string_view key)
    {
        if (!isIdentifier(name))
        {
            reader.report(reader.at(key), std::format("'{}' is not a valid name", name));
            return false;
        }
        if (!names.insert(name).second)
        {
            reader.report(reader.at(key), std::format("name '{}' is used twice", name));
            return false;
        }
        return true;
    }

    /// @brief Starts the rules of a node type or a link type: nothing decoded yet, the index sets visible.
    /// @return empty rules whose formulas see the index sets of the catalog.
    [[nodiscard]] RulesDraft emptyRules() const
    {
        const expr::Scope empty_scope{ .symbols = {}, .index_sets = _catalog.index_sets };
        return {
            .parameters = {},
            .values = {},
            .checks = {},
            .names = {},
            .scopes = { .formulas = empty_scope, .outputs = empty_scope },
        };
    }

    /// @brief Decodes the id, title and description of a node type.
    /// @param[in,out] reader  the node type object; receives the error if the id is taken.
    /// @param[in] library     the library the node type belongs to.
    /// @return the node type without parameters, pins, formulas and checks.
    [[nodiscard]] NodeType decodeNodeTypeHeader(ObjectReader & reader, const Library & library) const
    {
        NodeType type;
        type.library = library.id;
        type.id = reader.string("id", Presence::REQUIRED).value_or("");
        type.title = reader.string("title", Presence::OPTIONAL).value_or(type.id);
        type.description = reader.string("description", Presence::OPTIONAL).value_or("");
        if (std::ranges::contains(library.node_types, type.id, &NodeType::id) || _catalog.findNodeType(type.id).has_value())
        {
            reader.report(reader.at("id"), std::format("node type '{}' is already defined", type.id));
        }
        return type;
    }

    /// @brief Decodes a node type: parameters, pins, values, outputs and checks, in this order.
    /// @param[in] value       the node type definition.
    /// @param[in] location    where it is.
    /// @param[in,out] library receives the node type.
    void decodeNodeType(const data::Value & value, const core::Location & location, Library & library)
    {
        ObjectReader reader{ value, location, _diagnostics };
        NodeType header = decodeNodeTypeHeader(reader, library);
        NodeTypeDraft draft{ .type = std::move(header), .rules = emptyRules() };
        decodeParameters(reader, draft.rules);
        const auto decode_pin = [this, &draft](const data::Value & element, const core::Location & at)
        {
            decodePin(element, at, draft);
        };
        forEachElement(reader, "pins", Presence::OPTIONAL, decode_pin);
        decodeValues(reader, draft.rules);
        if (const auto outputs = reader.object("outputs", Presence::OPTIONAL))
        {
            decodeOutputs(*outputs, reader.at("outputs"), draft);
        }
        reportUnassignedOutputs(draft.type, reader);
        // Checks see everything, including the output fields.
        draft.rules.scopes.formulas.symbols.insert_range(draft.rules.scopes.outputs.symbols);
        decodeChecks(reader, draft.rules);
        reader.finish();
        draft.type.parameters = std::move(draft.rules.parameters);
        draft.type.values = std::move(draft.rules.values);
        draft.type.checks = std::move(draft.rules.checks);
        library.node_types.push_back(std::move(draft.type));
    }

    /// @brief Decodes the optional "parameters" of a node type or a link type.
    /// @param[in,out] reader  the type object; receives the errors.
    /// @param[in,out] rules   receives the parameters, their names and their symbols.
    void decodeParameters(ObjectReader & reader, RulesDraft & rules)
    {
        const auto decode_parameter = [this, &rules](const data::Value & element, const core::Location & at)
        {
            decodeParameter(element, at, rules);
        };
        forEachElement(reader, "parameters", Presence::OPTIONAL, decode_parameter);
    }

    /// @brief Decodes the optional named "values" of a node type or a link type.
    /// @param[in,out] reader  the type object; receives the errors.
    /// @param[in,out] rules   receives the values, their names and their symbols.
    void decodeValues(ObjectReader & reader, RulesDraft & rules)
    {
        const auto decode_value = [this, &rules](const data::Value & element, const core::Location & at)
        {
            decodeValue(element, at, rules);
        };
        forEachElement(reader, "values", Presence::OPTIONAL, decode_value);
    }

    /// @brief Decodes the optional "checks" of a node type or a link type.
    /// @param[in,out] reader  the type object; receives the errors.
    /// @param[in,out] rules   receives the checks; provides the names they may use.
    void decodeChecks(ObjectReader & reader, RulesDraft & rules)
    {
        const auto decode_check = [this, &rules](const data::Value & element, const core::Location & at)
        {
            decodeCheck(element, at, rules);
        };
        forEachElement(reader, "checks", Presence::OPTIONAL, decode_check);
    }

    /// @brief Tells whether a link type id is taken, by a loaded library or by the library being decoded.
    /// @param[in] library  the library being decoded.
    /// @param[in] id       the link type id.
    /// @return true if a link type with id @p id exists.
    [[nodiscard]] bool linkTypeExists(const Library & library, std::string_view id) const
    {
        return std::ranges::contains(library.link_types, id, &LinkType::id) || _catalog.findLinkType(id).has_value();
    }

    /// @brief Decodes the optional connector tags of a link type or a variant ("from" and "to", both required).
    /// @param[in,out] reader  the object holding "connectors"; receives the errors.
    /// @return the tags, or std::nullopt if there are none or they are incomplete.
    [[nodiscard]] static std::optional<LinkConnectors> decodeConnectors(ObjectReader & reader)
    {
        const auto connectors = reader.optional("connectors");
        if (!connectors.has_value())
        {
            return std::nullopt;
        }
        ObjectReader ends = reader.child(*connectors, reader.at("connectors"));
        const auto from = ends.string("from", Presence::REQUIRED);
        const auto to = ends.string("to", Presence::REQUIRED);
        ends.finish();
        if (!from.has_value() || !to.has_value())
        {
            return std::nullopt;
        }
        return LinkConnectors{ .from = *from, .to = *to };
    }

    /// @brief Decodes the id, title, description and connectors of a link type.
    /// @param[in,out] reader  the link type object; receives the error if the id is taken.
    /// @param[in] library     the library the link type belongs to.
    /// @return the link type without pin type, parameters, values and checks.
    [[nodiscard]] LinkType decodeLinkTypeHeader(ObjectReader & reader, const Library & library)
    {
        LinkType type;
        type.library = library.id;
        type.id = reader.string("id", Presence::REQUIRED).value_or("");
        type.title = reader.string("title", Presence::OPTIONAL).value_or(type.id);
        type.description = reader.string("description", Presence::OPTIONAL).value_or("");
        if (linkTypeExists(library, type.id))
        {
            reader.report(reader.at("id"), std::format("link type '{}' is already defined", type.id));
        }
        type.connectors = decodeConnectors(reader);
        return type;
    }

    /// @brief Reads the pin type a link type carries and makes its fields visible to the formulas, by their
    /// plain names (e.g. "P", "S").
    /// @param[in,out] reader  the link type object; receives the errors.
    /// @param[in,out] draft   receives the pin type id, the field names and their symbols.
    /// @return true if the pin type is known.
    [[nodiscard]] bool decodeCarriedFields(ObjectReader & reader, LinkTypeDraft & draft)
    {
        draft.type.carries = reader.string("carries", Presence::REQUIRED).value_or("");
        const auto pin_type = _catalog.findPinType(draft.type.carries);
        if (!pin_type.has_value())
        {
            if (reader.optional("carries").has_value())
            {
                reader.report(reader.at("carries"), std::format("unknown pin type '{}'", draft.type.carries));
            }
            return false;
        }
        for (const Field & field : pin_type->fields)
        {
            draft.rules.names.insert(field.name);
            const expr::Symbol symbol{ .type = fieldType(_catalog, field), .group_size = std::nullopt };
            draft.rules.scopes.formulas.symbols.insert_or_assign(field.name, symbol);
        }
        return true;
    }

    /// @brief Decodes the optional caption of a link type: text with formulas in braces, like a check message.
    /// @param[in,out] reader  the link type object; receives the errors.
    /// @param[in,out] draft   receives the caption; provides the names its formulas may use.
    void decodeCaption(ObjectReader & reader, LinkTypeDraft & draft)
    {
        const auto caption = reader.string("caption", Presence::OPTIONAL);
        if (!caption.has_value())
        {
            return;
        }
        auto parts = decodeMessage(*caption, reader.at("caption"), draft.rules.scopes.formulas);
        if (parts.has_value())
        {
            draft.type.caption = std::move(*parts);
        }
    }

    /// @brief Decodes a link type: the pin type it carries, parameters, values, checks and caption, then its
    /// variants.
    /// @param[in] value       the link type definition.
    /// @param[in] location    where it is.
    /// @param[in,out] library receives the link type and one link type per variant.
    void decodeLinkType(const data::Value & value, const core::Location & location, Library & library)
    {
        ObjectReader reader{ value, location, _diagnostics };
        LinkType header = decodeLinkTypeHeader(reader, library);
        LinkTypeDraft draft{ .type = std::move(header), .rules = emptyRules() };
        // Without the carried fields every formula would report unknown names; the pin type error is enough.
        if (!decodeCarriedFields(reader, draft))
        {
            return;
        }
        decodeParameters(reader, draft.rules);
        decodeValues(reader, draft.rules);
        decodeChecks(reader, draft.rules);
        decodeCaption(reader, draft);
        draft.type.parameters = std::move(draft.rules.parameters);
        draft.type.values = std::move(draft.rules.values);
        draft.type.checks = std::move(draft.rules.checks);
        const std::size_t base = library.link_types.size();
        library.link_types.push_back(std::move(draft.type));
        const auto decode_variant = [this, &library, base](const data::Value & element, const core::Location & at)
        {
            // Copied: decoding a variant appends to the vector that holds the base.
            decodeVariant(element, at, LinkType{ library.link_types.at(base) }, library);
        };
        forEachElement(reader, "variants", Presence::OPTIONAL, decode_variant);
        reader.finish();
    }

    /// @brief Decodes a variant of a link type: a link type of its own that shares the formulas and checks of
    /// its base and changes its id, title, description, connectors and parameter defaults (e.g. one variant
    /// per cable cross-section).
    /// @param[in] value       the variant definition.
    /// @param[in] location    where it is.
    /// @param[in] base        the link type the variant is derived from.
    /// @param[in,out] library receives the variant.
    void decodeVariant(const data::Value & value, const core::Location & location, LinkType base, Library & library)
    {
        ObjectReader reader{ value, location, _diagnostics };
        LinkType variant = std::move(base);
        const auto id = reader.string("id", Presence::REQUIRED);
        variant.title = reader.string("title", Presence::OPTIONAL).value_or(id.value_or(variant.title));
        variant.description = reader.string("description", Presence::OPTIONAL).value_or(variant.description);
        if (auto connectors = decodeConnectors(reader); connectors.has_value())
        {
            variant.connectors = std::move(connectors);
        }
        const auto defaults = reader.object("defaults", Presence::OPTIONAL);
        reader.finish();
        if (!id.has_value())
        {
            return;
        }
        if (linkTypeExists(library, *id))
        {
            reader.report(reader.at("id"), std::format("link type '{}' is already defined", *id));
            return;
        }
        variant.id = *id;
        if (defaults.has_value() && !decodeVariantDefaults(*defaults, reader.at("defaults"), variant))
        {
            return;
        }
        library.link_types.push_back(std::move(variant));
    }

    /// @brief Decodes the parameter defaults a variant changes ("name": "value").
    /// @param[in] defaults     the defaults by parameter name.
    /// @param[in] location     where they are.
    /// @param[in,out] variant  the variant; receives the defaults.
    /// @return true if every default names a parameter and fits its kind.
    [[nodiscard]] bool decodeVariantDefaults(const data::Object & defaults, const core::Location & location, LinkType & variant)
    {
        bool valid = true;
        for (const data::Member & member : defaults)
        {
            const core::Location here = location.child(member.key);
            const auto parameter = std::ranges::find(variant.parameters, member.key, &Parameter::name);
            if (parameter == variant.parameters.end())
            {
                report(here, std::format("link type '{}' has no parameter '{}'", variant.id, member.key));
                valid = false;
                continue;
            }
            const auto text = stringValue(member.value, here, *_diagnostics);
            const auto parsed = text.and_then(
                [&](const std::string & written)
                {
                    return parseDefault(here, written, parameter->kind);
                });
            if (!parsed.has_value())
            {
                valid = false;
                continue;
            }
            parameter->default_value = *parsed;
            parameter->default_text = *text;
        }
        return valid;
    }

    /// @brief Decodes a parameter and checks its default value against its kind.
    /// @param[in] value       the parameter definition.
    /// @param[in] location    where it is.
    /// @param[in,out] rules   receives the parameter, its name and its symbol.
    void decodeParameter(const data::Value & value, const core::Location & location, RulesDraft & rules)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto name = reader.string("name", Presence::REQUIRED);
        const auto parameter_kind = kind(reader, "kind");
        const auto default_text = reader.string("default", Presence::REQUIRED);
        const auto description = reader.string("description", Presence::OPTIONAL);
        reader.finish();
        if (!name.has_value() || !parameter_kind.has_value() || !default_text.has_value() || !claimName(rules.names, *name, reader, "name"))
        {
            return;
        }
        const auto default_value = decodeDefault(reader, *default_text, *parameter_kind);
        if (!default_value.has_value())
        {
            return;
        }
        rules.parameters.push_back({
            .name = *name,
            .kind = *parameter_kind,
            .default_value = *default_value,
            .default_text = *default_text,
            .description = description.value_or(""),
        });
        const expr::Type parameter_type = expr::quantityType(_catalog.registry, *parameter_kind);
        rules.scopes.formulas.symbols.insert_or_assign(*name, expr::Symbol{ .type = parameter_type, .group_size = std::nullopt });
    }

    /// @brief Parses the default value of a parameter and checks it against the parameter's kind.
    /// @param[in,out] reader  the parameter object; receives the error.
    /// @param[in] text        the default value as written.
    /// @param[in] kind        the kind of the parameter.
    /// @return the default value in base units, or std::nullopt if it is invalid or of another kind.
    [[nodiscard]] std::optional<units::Quantity> decodeDefault(ObjectReader & reader, std::string_view text, units::KindId kind)
    {
        return parseDefault(reader.at("default"), text, kind);
    }

    /// @brief Parses a default value and checks it against a parameter's kind.
    /// @param[in] location  where the default value is written; receives the error.
    /// @param[in] text      the default value as written.
    /// @param[in] kind      the kind of the parameter.
    /// @return the default value in base units, or std::nullopt if it is invalid or of another kind.
    [[nodiscard]] std::optional<units::Quantity> parseDefault(const core::Location & location, std::string_view text, units::KindId kind)
    {
        const auto quantity = units::parseQuantity(text, _catalog.registry);
        if (!quantity.has_value())
        {
            report(location.at(quantity.error().column), quantity.error().message);
            return std::nullopt;
        }
        const expr::Type wanted = expr::quantityType(_catalog.registry, kind);
        const expr::Type given{
            .category = expr::Category::QUANTITY,
            .dimension = quantity->dimension,
            .kind = quantity->kind,
            .index_set = std::nullopt,
            .size = 1,
        };
        if (!expr::isAssignable(given, wanted))
        {
            report(location,
                   std::format("default needs {}, got {}",
                               expr::describe(wanted, _catalog.registry),
                               expr::describe(given, _catalog.registry)));
            return std::nullopt;
        }
        return units::Quantity{ .value = quantity->value, .dimension = quantity->dimension, .kind = kind };
    }

    /// @brief Reads the optional "count" of a pin.
    /// @param[in,out] reader  the pin object; receives the error.
    /// @return the count (1 if it is not given), or std::nullopt if it is not an integer from 1 to MAX_PIN_COUNT.
    [[nodiscard]] static std::optional<std::size_t> pinCount(ObjectReader & reader)
    {
        const auto count = reader.optional("count");
        if (!count.has_value())
        {
            return 1;
        }
        const std::optional<double> number = count->asNumber();
        constexpr auto MAX_COUNT = static_cast<double>(MAX_PIN_COUNT);
        // Written as "is valid" so that NaN, which fails every comparison, is rejected too.
        const bool is_valid_count =
            number.has_value() && *number >= 1.0 && *number <= MAX_COUNT && !std::islessgreater(std::trunc(*number), *number);
        if (!is_valid_count)
        {
            reader.report(reader.at("count"), std::format("count must be an integer between 1 and {}", MAX_PIN_COUNT));
            return std::nullopt;
        }
        return static_cast<std::size_t>(*number);
    }

    /// @brief Decodes a pin (or a pin group) and makes its fields visible to formulas.
    /// @param[in] value       the pin definition.
    /// @param[in] location    where it is.
    /// @param[in,out] draft   receives the pin, its name and the symbols of its fields.
    void decodePin(const data::Value & value, const core::Location & location, NodeTypeDraft & draft)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto name = reader.string("name", Presence::REQUIRED);
        const auto direction_text = reader.string("direction", Presence::REQUIRED);
        const auto pin_type_id = reader.string("type", Presence::REQUIRED);
        const auto connector = reader.string("connector", Presence::OPTIONAL);
        const auto count = pinCount(reader);
        if (!count.has_value())
        {
            return;
        }
        reader.finish();
        if (!name.has_value() || !direction_text.has_value() || !pin_type_id.has_value()
            || !claimName(draft.rules.names, *name, reader, "name"))
        {
            return;
        }
        const auto direction = core::findFirst(DIRECTION_NAMES, *direction_text, &DirectionName::name);
        if (!direction.has_value())
        {
            reader.report(reader.at("direction"), std::format("direction must be 'input' or 'output', got '{}'", *direction_text));
            return;
        }
        PinDeclaration pin{
            .name = *name,
            .direction = direction->direction,
            .type = *pin_type_id,
            .connector = connector,
            .count = *count,
        };
        if (pin.direction == Direction::OUTPUT && pinKind(pin.count) == PinKind::GROUP)
        {
            reader.report(reader.at("count"), "output pins cannot be groups");
            return;
        }
        const auto pin_type = _catalog.findPinType(pin.type);
        if (!pin_type.has_value())
        {
            reader.report(reader.at("type"), std::format("unknown pin type '{}'", pin.type));
            return;
        }
        declarePinFields(pin, *pin_type, draft.rules.scopes);
        draft.type.pins.push_back(std::move(pin));
    }

    /// @brief Makes the fields of a pin visible: input fields to formulas, as "pin.field" or, for a group,
    /// "pin[*].field"; output fields to the output formulas as "pin.field".
    /// @param[in] pin          the pin.
    /// @param[in] pin_type     the type of the pin.
    /// @param[in,out] scopes   receives the fields.
    void declarePinFields(const PinDeclaration & pin, const PinType & pin_type, NodeScopes & scopes) const
    {
        for (const Field & field : pin_type.fields)
        {
            const expr::Type field_type = fieldType(_catalog, field);
            if (pinKind(pin.count) == PinKind::GROUP)
            {
                const expr::Symbol symbol{ .type = field_type, .group_size = pin.count };
                scopes.formulas.symbols.insert_or_assign(std::format("{}[*].{}", pin.name, field.name), symbol);
                continue;
            }
            const expr::Symbol symbol{ .type = field_type, .group_size = std::nullopt };
            expr::Scope & scope = pin.direction == Direction::INPUT ? scopes.formulas : scopes.outputs;
            scope.symbols.insert_or_assign(std::format("{}.{}", pin.name, field.name), symbol);
        }
    }

    /// @brief Compiles a formula and reports its error.
    /// @param[in] formula   the formula text.
    /// @param[in] location  where the formula is.
    /// @param[in] scope     the names the formula may use.
    /// @return the checked formula, or std::nullopt after reporting the error.
    [[nodiscard]] std::optional<expr::CheckedExpression>
        compile(const std::string & formula, const core::Location & location, const expr::Scope & scope)
    {
        auto checked = expr::compile(formula, scope, _catalog.registry);
        if (!checked.has_value())
        {
            report(location.at(checked.error().column), checked.error().message);
            return std::nullopt;
        }
        return std::move(*checked);
    }

    /// @brief Decodes a named value: a formula with an optional declared kind.
    /// @param[in] value       the value definition.
    /// @param[in] location    where it is.
    /// @param[in,out] rules   receives the value, its name and its symbol for later formulas.
    void decodeValue(const data::Value & value, const core::Location & location, RulesDraft & rules)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto name = reader.string("name", Presence::REQUIRED);
        const auto formula = reader.string("formula", Presence::REQUIRED);
        const auto kind_name = reader.string("kind", Presence::OPTIONAL);
        reader.finish();
        if (!name.has_value() || !formula.has_value() || !claimName(rules.names, *name, reader, "name"))
        {
            return;
        }
        auto checked = compile(*formula, reader.at("formula"), rules.scopes.formulas);
        if (!checked.has_value())
        {
            return;
        }
        const auto value_type = declaredType(reader, kind_name, checked->type());
        if (!value_type.has_value())
        {
            return;
        }
        rules.scopes.formulas.symbols.insert_or_assign(*name, expr::Symbol{ .type = *value_type, .group_size = std::nullopt });
        rules.values.push_back({ .target = *name, .formula = std::move(*checked), .type = *value_type });
    }

    /// @brief Determines the type of a named value: the type of its formula, narrowed to the declared kind.
    /// @param[in,out] reader     the value object; receives the error.
    /// @param[in] kind_name      the declared kind, if any.
    /// @param[in] formula_type   the type of the value's formula.
    /// @return the type, or std::nullopt if the kind is unknown or does not fit the formula.
    [[nodiscard]] std::optional<expr::Type>
        declaredType(ObjectReader & reader, const std::optional<std::string> & kind_name, const expr::Type & formula_type) const
    {
        if (!kind_name.has_value())
        {
            return formula_type;
        }
        const auto declared = _catalog.registry.findKind(*kind_name);
        if (!declared.has_value())
        {
            reader.report(reader.at("kind"), std::format("unknown kind '{}'", *kind_name));
            return std::nullopt;
        }
        expr::Type wanted = expr::quantityType(_catalog.registry, *declared);
        wanted.index_set = formula_type.index_set;
        wanted.size = formula_type.size;
        if (!expr::isAssignable(formula_type, wanted))
        {
            reader.report(reader.at("formula"),
                          std::format("formula gives {}, but the value is declared as {}",
                                      expr::describe(formula_type, _catalog.registry),
                                      expr::describe(wanted, _catalog.registry)));
            return std::nullopt;
        }
        return wanted;
    }

    /// @brief Decodes the formulas of the output fields ("pin.field": "formula").
    /// @param[in] outputs       the output formulas by target.
    /// @param[in] location      where they are.
    /// @param[in,out] draft     receives the output definitions; provides the names the formulas may use.
    void decodeOutputs(const data::Object & outputs, const core::Location & location, NodeTypeDraft & draft)
    {
        for (const data::Member & member : outputs)
        {
            const core::Location here = location.child(member.key);
            decodeOutput(member, here, draft);
        }
    }

    /// @brief Decodes the formula of one output field.
    /// @param[in] member        the output field name and its formula.
    /// @param[in] location      where it is.
    /// @param[in,out] draft     receives the output definition; provides the names the formula may use.
    void decodeOutput(const data::Member & member, const core::Location & location, NodeTypeDraft & draft)
    {
        const auto target = draft.rules.scopes.outputs.symbols.find(member.key);
        if (target == draft.rules.scopes.outputs.symbols.end())
        {
            report(location, std::format("'{}' is not a field of an output pin", member.key));
            return;
        }
        if (std::ranges::contains(draft.type.outputs, member.key, &Definition::target))
        {
            report(location, std::format("'{}' is defined twice", member.key));
            return;
        }
        const auto formula = stringValue(member.value, location, *_diagnostics);
        if (!formula.has_value())
        {
            return;
        }
        auto checked = compile(*formula, location, draft.rules.scopes.formulas);
        if (!checked.has_value())
        {
            return;
        }
        const expr::Type & wanted = target->second.type;
        if (!expr::isAssignable(checked->type(), wanted))
        {
            report(location,
                   std::format("'{}' needs {}, the formula gives {}",
                               member.key,
                               expr::describe(wanted, _catalog.registry),
                               expr::describe(checked->type(), _catalog.registry)));
            return;
        }
        draft.type.outputs.push_back({ .target = member.key, .formula = std::move(*checked), .type = wanted });
    }

    /// @brief Reports every output field without a formula.
    /// @param[in] type        the decoded node type.
    /// @param[in,out] reader  the node type object; receives the errors.
    void reportUnassignedOutputs(const NodeType & type, ObjectReader & reader)
    {
        for (const PinDeclaration & pin : type.pins)
        {
            if (pin.direction != Direction::OUTPUT)
            {
                continue;
            }
            const auto pin_type = _catalog.findPinType(pin.type);
            GFC_ASSERT(pin_type.has_value()); // decodePin only adds pins of known types
            for (const Field & field : pin_type->fields)
            {
                const std::string key = std::format("{}.{}", pin.name, field.name);
                if (!std::ranges::contains(type.outputs, key, &Definition::target))
                {
                    reader.report(reader.at("outputs"), std::format("output '{}' has no formula", key));
                }
            }
        }
    }

    /// @brief Decodes a check: a boolean condition, a severity and a message template.
    /// @param[in] value       the check definition.
    /// @param[in] location    where it is.
    /// @param[in,out] rules   receives the check; provides the names the condition and the message may use.
    void decodeCheck(const data::Value & value, const core::Location & location, RulesDraft & rules)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto condition_text = reader.string("condition", Presence::REQUIRED);
        const auto severity_text = reader.string("severity", Presence::OPTIONAL);
        const auto message_text = reader.string("message", Presence::REQUIRED);
        reader.finish();
        if (!condition_text.has_value() || !message_text.has_value())
        {
            return;
        }
        const auto severity = checkSeverity(reader, severity_text);
        if (!severity.has_value())
        {
            return;
        }
        const expr::Scope & scope = rules.scopes.formulas;
        auto condition = compileCondition(reader, *condition_text, scope);
        if (!condition.has_value())
        {
            return;
        }
        auto message = decodeMessage(*message_text, reader.at("message"), scope);
        if (!message.has_value())
        {
            return;
        }
        rules.checks.push_back({ .condition = std::move(*condition), .severity = *severity, .message = std::move(*message) });
    }

    /// @brief Reads the severity of a check.
    /// @param[in,out] reader  the check object; receives the error.
    /// @param[in] text        the written severity, if any.
    /// @return the severity (DEFAULT_CHECK_SEVERITY if none is written), or std::nullopt if it is unknown.
    [[nodiscard]] static std::optional<core::Severity> checkSeverity(ObjectReader & reader, const std::optional<std::string> & text)
    {
        if (!text.has_value())
        {
            return DEFAULT_CHECK_SEVERITY;
        }
        const auto name_of = [](core::Severity severity)
        {
            return core::toString(severity);
        };
        const auto severity = core::findFirst(CHECK_SEVERITIES, *text, name_of);
        if (!severity.has_value())
        {
            reader.report(reader.at("severity"), std::format("severity must be 'error', 'warning' or 'info', got '{}'", *text));
            return std::nullopt;
        }
        return *severity;
    }

    /// @brief Compiles the condition of a check, which must be a scalar boolean.
    /// @param[in,out] reader  the check object; receives the error.
    /// @param[in] text        the condition formula.
    /// @param[in] scope       the names the condition may use.
    /// @return the checked condition, or std::nullopt after reporting the error.
    [[nodiscard]] std::optional<expr::CheckedExpression>
        compileCondition(ObjectReader & reader, const std::string & text, const expr::Scope & scope)
    {
        auto condition = compile(text, reader.at("condition"), scope);
        if (!condition.has_value())
        {
            return std::nullopt;
        }
        if (condition->type() != expr::booleanType())
        {
            reader.report(
                reader.at("condition"),
                std::format("a condition must be a scalar boolean, got {}", expr::describe(condition->type(), _catalog.registry)));
            return std::nullopt;
        }
        return condition;
    }

    /// @brief Splits "text {formula} text" into parts; "{{" and "}}" stand for literal braces.
    /// @param[in] text      the message text of a check.
    /// @param[in] location  where the message is, for errors.
    /// @param[in] scope     the names the embedded formulas may use.
    /// @return the text and formula parts, or std::nullopt if the braces do not match or a formula is
    ///         invalid (the error is reported).
    [[nodiscard]] std::optional<std::vector<MessagePart>>
        decodeMessage(std::string_view text, const core::Location & location, const expr::Scope & scope)
    {
        constexpr std::string_view BRACES = "{}";
        constexpr std::size_t ESCAPED_BRACE_LENGTH = 2;
        MessageBuilder message;
        std::size_t position = 0;
        while (position < text.size())
        {
            const std::size_t brace = text.find_first_of(BRACES, position);
            // Without a further brace, substr takes the rest of the text.
            message.addText(text.substr(position, brace - position));
            if (brace == std::string_view::npos)
            {
                break;
            }
            if (isEscapedBrace(text, brace))
            {
                message.addText(text.substr(brace, 1));
                position = brace + ESCAPED_BRACE_LENGTH;
                continue;
            }
            const auto close = closingBrace(text, brace, location);
            if (!close.has_value())
            {
                return std::nullopt;
            }
            // The formula is the text between the braces.
            const std::string formula_text{ text.substr(brace + 1, *close - brace - 1) };
            auto formula = compile(formula_text, location, scope);
            if (!formula.has_value())
            {
                return std::nullopt;
            }
            message.addFormula(std::move(*formula));
            position = *close + 1;
        }
        return std::move(message).parts();
    }

    /// @brief Finds the brace that closes a formula embedded in a message.
    /// @param[in] text      the message text.
    /// @param[in] brace     the position of a single (not doubled) brace in @p text.
    /// @param[in] location  where the message is; receives the error.
    /// @return the position of the closing '}', or std::nullopt if @p brace is a '}' or no '}' follows.
    [[nodiscard]] std::optional<std::size_t> closingBrace(std::string_view text, std::size_t brace, const core::Location & location)
    {
        // Columns are counted from 1.
        const std::size_t column = brace + 1;
        if (text.at(brace) == '}')
        {
            report(location.at(column), "unmatched '}' (write '}}' for a literal brace)");
            return std::nullopt;
        }
        const std::size_t close = text.find('}', brace);
        if (close == std::string_view::npos)
        {
            report(location.at(column), "unmatched '{' (write '{{' for a literal brace)");
            return std::nullopt;
        }
        return close;
    }

    Catalog _catalog;                                                        ///< The catalog being extended.
    std::string _source;                                                     ///< File path or name used in diagnostics.
    SharedDiagnostics _diagnostics{ std::make_shared<core::Diagnostics>() }; ///< All errors found.
};

} // namespace gfc::model::detail

export namespace gfc::model {

/// @brief Decodes a library document and adds it to a catalog (UNT-003). The catalog is taken by value and
/// only returned if the library is free of errors, so a failed load never leaves a half-loaded catalog.
/// @param[in] catalog   the catalog to extend.
/// @param[in] document  the library document (any format, see ARC-008).
/// @param[in] source    file path or name used in diagnostics.
/// @return the extended catalog, or all errors found.
[[nodiscard]] std::expected<Catalog, core::Diagnostics> addLibrary(Catalog catalog, const data::Value & document, std::string_view source)
{
    detail::LibraryDecoder decoder{ std::move(catalog), std::string{ source } };
    decoder.decode(document);
    return std::move(decoder).result();
}

} // namespace gfc::model
