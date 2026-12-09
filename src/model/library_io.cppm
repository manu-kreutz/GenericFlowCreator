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
        ObjectReader root{ document, core::Location{ .source = _source, .pointer = {}, .column = std::nullopt }, _diagnostics };
        if (!root.valid())
        {
            return;
        }
        if (const auto format = root.string("format", true); format.has_value() && *format != LIBRARY_FORMAT)
        {
            root.report(root.at("format"), std::format("expected format '{}', got '{}'", LIBRARY_FORMAT, *format));
        }

        Library library;
        library.source = _source;
        if (const auto header = root.required("library"))
        {
            ObjectReader reader{ *header, root.at("library"), _diagnostics };
            library.id = reader.string("id", true).value_or("");
            library.version = reader.string("version", true).value_or("");
            library.description = reader.string("description", false).value_or("");
            reader.finish();
            if (_catalog.findLibrary(library.id).has_value())
            {
                root.report(root.at("library"), std::format("library '{}' is already loaded", library.id));
            }
        }

        if (const auto sets = root.object("index_sets", false))
        {
            decodeIndexSets(*sets, root.at("index_sets"));
        }
        if (const auto kinds = root.array("kinds", false))
        {
            decodeKinds(*kinds, root.at("kinds"));
        }
        if (const auto units = root.array("units", false))
        {
            decodeUnits(*units, root.at("units"));
        }
        if (const auto pin_types = root.array("pin_types", false))
        {
            for (const auto [index, pin_type] : core::indexed(*pin_types))
            {
                decodePinType(pin_type, root.at("pin_types").child(index), library);
            }
        }
        // Pin types must be visible while node types are checked.
        _catalog.libraries.push_back(std::move(library));
        if (const auto node_types = root.array("node_types", false))
        {
            for (const auto [index, node_type] : core::indexed(*node_types))
            {
                decodeNodeType(node_type, root.at("node_types").child(index), _catalog.libraries.back());
            }
        }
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

    /// @brief Decodes index sets such as "phases": ["L1", "L2", "L3"].
    /// @param[in] sets      the index sets by name.
    /// @param[in] location  where they are.
    /// A name may be defined again by another library only with the same labels.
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
            std::vector<std::string> names;
            for (const auto [index, element] : core::indexed(*labels))
            {
                const auto label = stringValue(element, here.child(index), *_diagnostics);
                if (label.has_value() && (!isIdentifier(*label) || std::ranges::contains(names, *label)))
                {
                    report(here.child(index), std::format("'{}' is not a valid, unique label", *label));
                }
                else if (label.has_value())
                {
                    names.push_back(*label);
                }
            }
            if (const auto existing = _catalog.index_sets.find(member.key);
                existing != _catalog.index_sets.end() && existing->second != names)
            {
                report(here, std::format("index set '{}' is already defined with other labels", member.key));
                continue;
            }
            _catalog.index_sets.insert_or_assign(member.key, std::move(names));
        }
    }

    /// @brief Decodes additional kinds, each defined by a unit expression of known units.
    /// @param[in] kinds     the kind definitions.
    /// @param[in] location  where they are.
    void decodeKinds(const data::Array & kinds, const core::Location & location)
    {
        for (const auto [index, element] : core::indexed(kinds))
        {
            ObjectReader reader{ element, location.child(index), _diagnostics };
            const auto name = reader.string("name", true);
            const auto unit = reader.string("unit", true);
            reader.finish();
            if (!name.has_value() || !unit.has_value())
            {
                continue;
            }
            const auto parsed = units::parseUnit(*unit, _catalog.registry);
            if (!parsed.has_value())
            {
                report(reader.at("unit").at(parsed.error().column), parsed.error().message);
                continue;
            }
            if (const auto added = _catalog.registry.addKind(*name, parsed->dimension); !added.has_value())
            {
                report(reader.at("name"), added.error());
            }
        }
    }

    /// @brief Decodes additional units, each defined as a quantity of known units ("equals").
    /// @param[in] unit_list  the unit definitions.
    /// @param[in] location   where they are.
    void decodeUnits(const data::Array & unit_list, const core::Location & location)
    {
        for (const auto [index, element] : core::indexed(unit_list))
        {
            ObjectReader reader{ element, location.child(index), _diagnostics };
            const auto symbol = reader.string("symbol", true);
            const auto equals = reader.string("equals", true);
            const auto kind_name = reader.string("kind", false);
            reader.finish();
            if (!symbol.has_value() || !equals.has_value())
            {
                continue;
            }
            const auto quantity = units::parseQuantity(*equals, _catalog.registry);
            if (!quantity.has_value())
            {
                report(reader.at("equals").at(quantity.error().column), quantity.error().message);
                continue;
            }
            std::optional<units::KindId> kind = quantity->kind;
            if (kind_name.has_value())
            {
                kind = _catalog.registry.findKind(*kind_name);
                if (!kind.has_value())
                {
                    report(reader.at("kind"), std::format("unknown kind '{}'", *kind_name));
                    continue;
                }
            }
            if (!kind.has_value() || _catalog.registry.kind(*kind).dimension != quantity->dimension)
            {
                report(
                    reader.location(),
                    std::format("unit '{}' needs a 'kind' that matches the dimension {}", *symbol, units::toString(quantity->dimension)));
                continue;
            }
            const units::Unit unit{ .symbol = *symbol, .kind = *kind, .factor = quantity->value, .display = true };
            if (const auto added = _catalog.registry.addUnit(unit); !added.has_value())
            {
                report(reader.at("symbol"), added.error());
            }
        }
    }

    /// @brief Reads a required member naming a kind.
    /// @param[in,out] reader  the object; receives the error if the kind is unknown.
    /// @param[in] key         the member name.
    /// @return the kind, or std::nullopt if the member is missing or the kind is unknown.
    [[nodiscard]] std::optional<units::KindId> kind(ObjectReader & reader, std::string_view key) const
    {
        const auto name = reader.string(key, true);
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
        pin_type.id = reader.string("id", true).value_or("");
        pin_type.description = reader.string("description", false).value_or("");
        if (_catalog.findPinType(pin_type.id).has_value() || std::ranges::contains(library.pin_types, pin_type.id, &PinType::id))
        {
            reader.report(reader.at("id"), std::format("pin type '{}' is already defined", pin_type.id));
        }
        if (const auto fields = reader.array("fields", true))
        {
            for (const auto [index, element] : core::indexed(*fields))
            {
                ObjectReader field_reader{ element, reader.at("fields").child(index), _diagnostics };
                const auto name = field_reader.string("name", true);
                const auto field_kind = kind(field_reader, "kind");
                const auto over = field_reader.string("over", false);
                field_reader.finish();
                if (name.has_value() && (!isIdentifier(*name) || std::ranges::contains(pin_type.fields, *name, &Field::name)))
                {
                    field_reader.report(field_reader.at("name"), std::format("'{}' is not a valid, unique field name", *name));
                    continue;
                }
                if (over.has_value() && !_catalog.index_sets.contains(*over))
                {
                    field_reader.report(field_reader.at("over"), std::format("unknown index set '{}'", *over));
                    continue;
                }
                if (name.has_value() && field_kind.has_value())
                {
                    pin_type.fields.push_back({ .name = *name, .kind = *field_kind, .index_set = over });
                }
            }
        }
        reader.finish();
        library.pin_types.push_back(std::move(pin_type));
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

    /// @brief Decodes a node type: parameters, pins, values, outputs and checks, in this order.
    /// @param[in] value       the node type definition.
    /// @param[in] location    where it is.
    /// @param[in,out] library receives the node type.
    void decodeNodeType(const data::Value & value, const core::Location & location, Library & library)
    {
        ObjectReader reader{ value, location, _diagnostics };
        NodeType type;
        type.library = library.id;
        type.id = reader.string("id", true).value_or("");
        type.title = reader.string("title", false).value_or(type.id);
        type.description = reader.string("description", false).value_or("");
        if (std::ranges::contains(library.node_types, type.id, &NodeType::id) || _catalog.findNodeType(type.id).has_value())
        {
            reader.report(reader.at("id"), std::format("node type '{}' is already defined", type.id));
        }

        std::set<std::string> names;
        NodeScopes scopes{
            .formulas = { .symbols = {}, .index_sets = _catalog.index_sets },
            .outputs = { .symbols = {}, .index_sets = _catalog.index_sets },
        };

        if (const auto parameters = reader.array("parameters", false))
        {
            for (const auto [index, element] : core::indexed(*parameters))
            {
                decodeParameter(element, reader.at("parameters").child(index), type, names, scopes.formulas);
            }
        }
        if (const auto pins = reader.array("pins", false))
        {
            for (const auto [index, element] : core::indexed(*pins))
            {
                decodePin(element, reader.at("pins").child(index), type, names, scopes);
            }
        }
        if (const auto values = reader.array("values", false))
        {
            for (const auto [index, element] : core::indexed(*values))
            {
                decodeValue(element, reader.at("values").child(index), type, names, scopes.formulas);
            }
        }
        if (const auto outputs = reader.object("outputs", false))
        {
            decodeOutputs(*outputs, reader.at("outputs"), type, scopes);
        }
        reportUnassignedOutputs(type, reader);

        // Checks see everything, including the output fields.
        for (const auto & [key, symbol] : scopes.outputs.symbols)
        {
            scopes.formulas.symbols.insert_or_assign(key, symbol);
        }
        if (const auto checks = reader.array("checks", false))
        {
            for (const auto [index, element] : core::indexed(*checks))
            {
                decodeCheck(element, reader.at("checks").child(index), type, scopes.formulas);
            }
        }
        reader.finish();
        library.node_types.push_back(std::move(type));
    }

    /// @brief Decodes a parameter and checks its default value against its kind.
    /// @param[in] value       the parameter definition.
    /// @param[in] location    where it is.
    /// @param[in,out] type    receives the parameter.
    /// @param[in,out] names   the names used so far in the node type.
    /// @param[in,out] scope   receives the parameter as a symbol.
    void decodeParameter(const data::Value & value,
                         const core::Location & location,
                         NodeType & type,
                         std::set<std::string> & names,
                         expr::Scope & scope)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto name = reader.string("name", true);
        const auto parameter_kind = kind(reader, "kind");
        const auto default_text = reader.string("default", true);
        const auto description = reader.string("description", false);
        reader.finish();
        if (!name.has_value() || !parameter_kind.has_value() || !default_text.has_value() || !claimName(names, *name, reader, "name"))
        {
            return;
        }
        const auto quantity = units::parseQuantity(*default_text, _catalog.registry);
        if (!quantity.has_value())
        {
            reader.report(reader.at("default").at(quantity.error().column), quantity.error().message);
            return;
        }
        const expr::Type wanted = expr::quantityType(_catalog.registry, *parameter_kind);
        const expr::Type given{
            .category = expr::Category::QUANTITY,
            .dimension = quantity->dimension,
            .kind = quantity->kind,
            .index_set = std::nullopt,
            .size = 1,
        };
        if (!expr::isAssignable(given, wanted))
        {
            reader.report(reader.at("default"),
                          std::format("default needs {}, got {}",
                                      expr::describe(wanted, _catalog.registry),
                                      expr::describe(given, _catalog.registry)));
            return;
        }
        type.parameters.push_back({
            .name = *name,
            .kind = *parameter_kind,
            .default_value = { .value = quantity->value, .dimension = quantity->dimension, .kind = parameter_kind },
            .default_text = *default_text,
            .description = description.value_or(""),
        });
        scope.symbols.insert_or_assign(*name, expr::Symbol{ .type = wanted, .group_size = std::nullopt });
    }

    /// @brief Decodes a pin (or a pin group) and makes its fields visible to formulas.
    /// @param[in] value              the pin definition.
    /// @param[in] location           where it is.
    /// @param[in,out] type           receives the pin.
    /// @param[in,out] names          the names used so far in the node type.
    /// @param[in,out] scopes         receives the fields of input pins (formulas) and output pins (outputs).
    void decodePin(const data::Value & value,
                   const core::Location & location,
                   NodeType & type,
                   std::set<std::string> & names,
                   NodeScopes & scopes)
    {
        ObjectReader reader{ value, location, _diagnostics };
        PinDeclaration pin;
        const auto name = reader.string("name", true);
        const auto direction = reader.string("direction", true);
        const auto pin_type_id = reader.string("type", true);
        pin.connector = reader.string("connector", false);
        if (const auto count = reader.optional("count"))
        {
            const std::optional<double> number = count->asNumber();
            // Written as "is valid" so that NaN, which fails every comparison, is rejected too.
            const bool is_valid_count = number.has_value() && *number >= 1.0 && *number <= static_cast<double>(MAX_PIN_COUNT)
                                        && !std::islessgreater(std::trunc(*number), *number);
            if (!is_valid_count)
            {
                reader.report(reader.at("count"), std::format("count must be an integer between 1 and {}", MAX_PIN_COUNT));
                return;
            }
            pin.count = static_cast<std::size_t>(*number);
        }
        reader.finish();
        if (!name.has_value() || !direction.has_value() || !pin_type_id.has_value() || !claimName(names, *name, reader, "name"))
        {
            return;
        }
        if (*direction != "input" && *direction != "output")
        {
            reader.report(reader.at("direction"), std::format("direction must be 'input' or 'output', got '{}'", *direction));
            return;
        }
        pin.name = *name;
        pin.direction = *direction == "input" ? Direction::INPUT : Direction::OUTPUT;
        pin.type = *pin_type_id;
        if (pin.direction == Direction::OUTPUT && pin.count != 1)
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
        for (const Field & field : pin_type->fields)
        {
            expr::Symbol symbol{ .type = fieldType(_catalog, field), .group_size = std::nullopt };
            if (pin.count > 1)
            {
                symbol.group_size = pin.count;
                scopes.formulas.symbols.insert_or_assign(std::format("{}[*].{}", pin.name, field.name), symbol);
            }
            else
            {
                (pin.direction == Direction::INPUT ? scopes.formulas : scopes.outputs)
                    .symbols.insert_or_assign(std::format("{}.{}", pin.name, field.name), symbol);
            }
        }
        type.pins.push_back(std::move(pin));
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
    /// @param[in,out] type    receives the value.
    /// @param[in,out] names   the names used so far in the node type.
    /// @param[in,out] scope   receives the value as a symbol for later formulas.
    void decodeValue(const data::Value & value,
                     const core::Location & location,
                     NodeType & type,
                     std::set<std::string> & names,
                     expr::Scope & scope)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto name = reader.string("name", true);
        const auto formula = reader.string("formula", true);
        const auto kind_name = reader.string("kind", false);
        reader.finish();
        if (!name.has_value() || !formula.has_value() || !claimName(names, *name, reader, "name"))
        {
            return;
        }
        auto checked = compile(*formula, reader.at("formula"), scope);
        if (!checked.has_value())
        {
            return;
        }
        expr::Type value_type = checked->type();
        if (kind_name.has_value())
        {
            const auto declared = _catalog.registry.findKind(*kind_name);
            if (!declared.has_value())
            {
                reader.report(reader.at("kind"), std::format("unknown kind '{}'", *kind_name));
                return;
            }
            expr::Type wanted = expr::quantityType(_catalog.registry, *declared);
            wanted.index_set = value_type.index_set;
            wanted.size = value_type.size;
            if (!expr::isAssignable(value_type, wanted))
            {
                reader.report(reader.at("formula"),
                              std::format("formula gives {}, but the value is declared as {}",
                                          expr::describe(value_type, _catalog.registry),
                                          expr::describe(wanted, _catalog.registry)));
                return;
            }
            value_type = std::move(wanted);
        }
        scope.symbols.insert_or_assign(*name, expr::Symbol{ .type = value_type, .group_size = std::nullopt });
        type.values.push_back({ .target = *name, .formula = std::move(*checked), .type = value_type });
    }

    /// @brief Decodes the formulas of the output fields ("pin.field": "formula").
    /// @param[in] outputs       the output formulas by target.
    /// @param[in] location      where they are.
    /// @param[in,out] type      receives the output definitions.
    /// @param[in] scopes        the names the formulas may use and the output fields with their types.
    void decodeOutputs(const data::Object & outputs, const core::Location & location, NodeType & type, const NodeScopes & scopes)
    {
        for (const data::Member & member : outputs)
        {
            const core::Location here = location.child(member.key);
            const auto target = scopes.outputs.symbols.find(member.key);
            if (target == scopes.outputs.symbols.end())
            {
                report(here, std::format("'{}' is not a field of an output pin", member.key));
                continue;
            }
            if (std::ranges::contains(type.outputs, member.key, &Definition::target))
            {
                report(here, std::format("'{}' is defined twice", member.key));
                continue;
            }
            const auto formula = stringValue(member.value, here, *_diagnostics);
            if (!formula.has_value())
            {
                continue;
            }
            auto checked = compile(*formula, here, scopes.formulas);
            if (!checked.has_value())
            {
                continue;
            }
            if (!expr::isAssignable(checked->type(), target->second.type))
            {
                report(here,
                       std::format("'{}' needs {}, the formula gives {}",
                                   member.key,
                                   expr::describe(target->second.type, _catalog.registry),
                                   expr::describe(checked->type(), _catalog.registry)));
                continue;
            }
            type.outputs.push_back({ .target = member.key, .formula = std::move(*checked), .type = target->second.type });
        }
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
    /// @param[in,out] type    receives the check.
    /// @param[in] scope       the names the condition and the message may use.
    void decodeCheck(const data::Value & value, const core::Location & location, NodeType & type, const expr::Scope & scope)
    {
        ObjectReader reader{ value, location, _diagnostics };
        const auto condition_text = reader.string("condition", true);
        const auto severity_text = reader.string("severity", false).value_or("error");
        const auto message_text = reader.string("message", true);
        reader.finish();
        if (!condition_text.has_value() || !message_text.has_value())
        {
            return;
        }
        Check check;
        if (severity_text == "error")
        {
            check.severity = core::Severity::ERROR;
        }
        else if (severity_text == "warning")
        {
            check.severity = core::Severity::WARNING;
        }
        else if (severity_text == "info")
        {
            check.severity = core::Severity::INFO;
        }
        else
        {
            reader.report(reader.at("severity"), std::format("severity must be 'error', 'warning' or 'info', got '{}'", severity_text));
            return;
        }
        auto condition = compile(*condition_text, reader.at("condition"), scope);
        if (!condition.has_value())
        {
            return;
        }
        if (condition->type() != expr::booleanType())
        {
            reader.report(
                reader.at("condition"),
                std::format("a condition must be a scalar boolean, got {}", expr::describe(condition->type(), _catalog.registry)));
            return;
        }
        check.condition = std::move(*condition);

        auto message = decodeMessage(*message_text, reader.at("message"), scope);
        if (!message.has_value())
        {
            return;
        }
        check.message = std::move(*message);
        type.checks.push_back(std::move(check));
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
        std::vector<MessagePart> parts;
        std::string literal;
        std::size_t position = 0;
        while (position < text.size())
        {
            const char character = text.at(position);
            if ((character == '{' || character == '}') && position + 1 < text.size() && text.at(position + 1) == character)
            {
                literal += character;
                position += 2;
                continue;
            }
            if (character == '}')
            {
                report(location.at(position + 1), "unmatched '}' (write '}}' for a literal brace)");
                return std::nullopt;
            }
            if (character != '{')
            {
                literal += character;
                ++position;
                continue;
            }
            const std::size_t close = text.find('}', position);
            if (close == std::string_view::npos)
            {
                report(location.at(position + 1), "unmatched '{' (write '{{' for a literal brace)");
                return std::nullopt;
            }
            if (!literal.empty())
            {
                parts.emplace_back(std::move(literal));
                literal.clear();
            }
            auto formula = compile(std::string{ text.substr(position + 1, close - position - 1) }, location, scope);
            if (!formula.has_value())
            {
                return std::nullopt;
            }
            parts.emplace_back(std::move(*formula));
            position = close + 1;
        }
        if (!literal.empty())
        {
            parts.emplace_back(std::move(literal));
        }
        return parts;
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
