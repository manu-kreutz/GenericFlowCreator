export module gfc.model:definitions;

import std;
import gfc.core;
import gfc.expr;
import gfc.units;

export namespace gfc::model {

/// @brief Largest number of pins in a pin group.
inline constexpr std::size_t MAX_PIN_COUNT = 1024;

/// Whether a pin is a single pin or one pin of a group (LNG-016).
enum class PinKind : std::uint8_t
{
    SINGLE, ///< The only pin of its declaration.
    GROUP,  ///< One of several pins of a declaration, addressed by index.
};

/// @brief Classifies the pins of a declaration by their number.
/// @param[in] count  the number of pins the declaration has.
/// @return GROUP for more than one pin, SINGLE otherwise.
[[nodiscard]] constexpr PinKind pinKind(std::size_t count) noexcept
{
    return count > 1 ? PinKind::GROUP : PinKind::SINGLE;
}

/// Direction of the data flow through a pin. Outputs are computed by their node, inputs receive the
/// values of the output linked to them.
enum class Direction : std::uint8_t
{
    INPUT,
    OUTPUT,
};

/// A field of a pin type, e.g. `P` (power per phase).
struct Field
{
    std::string name;                     ///< Field name.
    units::KindId kind;                   ///< Quantity kind of the field.
    std::optional<std::string> index_set; ///< Index set if the field is a vector, e.g. "phases".

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Field &) const = default;
};

/// A named record of fields that travels over a link (e.g. three-phase demand).
struct PinType
{
    std::string id;            ///< Unique id, e.g. "ac3".
    std::string description;   ///< Human-readable description.
    std::vector<Field> fields; ///< The fields.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const PinType &) const = default;
};

/// A parameter of a node type with its default value.
struct Parameter
{
    std::string name;              ///< Parameter name.
    units::KindId kind;            ///< Quantity kind.
    units::Quantity default_value; ///< Default value.
    std::string default_text;      ///< Default value as written in the definition.
    std::string description;       ///< Human-readable description.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Parameter &) const = default;
};

/// A pin (or a group of `count` equal pins) of a node type.
struct PinDeclaration
{
    std::string name;                     ///< Pin name.
    Direction direction{};                ///< Data flow direction.
    std::string type;                     ///< Pin type id.
    std::optional<std::string> connector; ///< Connector tag; linked pins with tags must have equal tags.
    std::size_t count{ 1 };               ///< Number of pins in the group (inputs only may have more than 1).

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const PinDeclaration &) const = default;
};

/// A formula that defines a named value or an output field (`target` = "pin.field").
struct Definition
{
    std::string target;              ///< Value name or "pin.field".
    expr::CheckedExpression formula; ///< The checked formula.
    expr::Type type;                 ///< Type of the defined value.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Definition &) const = default;
};

/// A part of a check message: literal text or a formula in braces.
using MessagePart = std::variant<std::string, expr::CheckedExpression>;

/// A rule evaluated on every node of the type, e.g. "phase current <= rating".
struct Check
{
    expr::CheckedExpression condition; ///< Boolean scalar condition; the check passes if it is true.
    core::Severity severity{};         ///< Severity reported when the condition is false.
    std::vector<MessagePart> message;  ///< Message shown when the condition is false.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Check &) const = default;
};

/// A node type: parameters, pins, formulas and checks (a template for nodes in flows).
struct NodeType
{
    std::string id;                    ///< Unique id, e.g. "consumer.three_phase".
    std::string title;                 ///< Display title.
    std::string description;           ///< Description.
    std::string library;               ///< Id of the library defining it.
    std::vector<Parameter> parameters; ///< Parameters.
    std::vector<PinDeclaration> pins;  ///< Pins.
    std::vector<Definition> values;    ///< Named values, evaluated in order.
    std::vector<Definition> outputs;   ///< One definition per field of every output pin.
    std::vector<Check> checks;         ///< Checks.

    /// @brief Looks up a pin declaration.
    /// @param[in] name  the pin name.
    /// @return the pin called @p name, or std::nullopt.
    [[nodiscard]] core::OptionalRef<PinDeclaration> findPin(std::string_view name) const
    {
        return core::findFirst(pins, name, &PinDeclaration::name);
    }

    /// @brief Looks up a parameter.
    /// @param[in] name  the parameter name.
    /// @return the parameter called @p name, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Parameter> findParameter(std::string_view name) const
    {
        return core::findFirst(parameters, name, &Parameter::name);
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const NodeType &) const = default;
};

/// A versioned set of pin types and node types.
struct Library
{
    std::string id;                   ///< Unique id, e.g. "power.events".
    std::string version;              ///< Version text.
    std::string description;          ///< Description.
    std::string source;               ///< File the library was loaded from.
    std::vector<PinType> pin_types;   ///< Pin types.
    std::vector<NodeType> node_types; ///< Node types.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Library &) const = default;
};

/// Everything known from loaded libraries: units, index sets, pin types and node types.
/// A regular value type; loading a library produces a new catalog (see `addLibrary`).
struct Catalog
{
    units::Registry registry{ units::Registry::builtin() };                  ///< Units and kinds.
    std::map<std::string, std::vector<std::string>, std::less<>> index_sets; ///< Index sets by name.
    std::vector<Library> libraries;                                          ///< Loaded libraries.

    /// @brief Looks up a loaded library.
    /// @param[in] id  the library id.
    /// @return the library with id @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Library> findLibrary(std::string_view id) const
    {
        return core::findFirst(libraries, id, &Library::id);
    }

    /// @brief Looks up a node type in all loaded libraries.
    /// @param[in] id  the node type id.
    /// @return the node type with id @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<NodeType> findNodeType(std::string_view id) const
    {
        return core::findFirst(libraries | std::views::transform(&Library::node_types) | std::views::join, id, &NodeType::id);
    }

    /// @brief Looks up a pin type in all loaded libraries.
    /// @param[in] id  the pin type id.
    /// @return the pin type with id @p id, or std::nullopt.
    [[nodiscard]] core::OptionalRef<PinType> findPinType(std::string_view id) const
    {
        return core::findFirst(libraries | std::views::transform(&Library::pin_types) | std::views::join, id, &PinType::id);
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Catalog &) const = default;
};

/// @brief Determines the formula type of a pin field.
/// @param[in] catalog  the loaded libraries (provide the registry and the index sets).
/// @param[in] field    the pin field.
/// @return the expression type of a field, using the index sets of @p catalog.
[[nodiscard]] expr::Type fieldType(const Catalog & catalog, const Field & field)
{
    expr::Type type = expr::quantityType(catalog.registry, field.kind);
    if (field.index_set.has_value())
    {
        type.index_set = field.index_set;
        const auto set = catalog.index_sets.find(*field.index_set);
        type.size = set == catalog.index_sets.end() ? 1 : set->second.size();
    }
    return type;
}

/// @brief Checks whether a name can be used in formulas.
/// @param[in] name  the name to check.
/// @return true if @p name is an identifier: a letter or '_' first, then letters, digits or '_'.
[[nodiscard]] constexpr bool isIdentifier(std::string_view name) noexcept
{
    return units::isValidUnitSymbol(name);
}

} // namespace gfc::model
