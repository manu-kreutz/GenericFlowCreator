module;

#include "gfc/contracts.hpp"

export module gfc.expr:check;

import std;
import gfc.core;
import gfc.units;
import :syntax;
import :types;

export namespace gfc::expr {

/// A parsed formula whose types were inferred and verified against a scope. Only checked formulas can
/// be evaluated, so dimension and kind errors are found when a definition is loaded, not at runtime.
struct CheckedExpression
{
    std::string source;                         ///< The formula text.
    Syntax syntax;                              ///< The syntax tree.
    std::vector<Type> types;                    ///< Inferred type of every node.
    std::vector<std::size_t> element_positions; ///< For `Element` nodes: position of the label in its index set.

    /// @brief Gives the result type of the formula.
    /// @return the type of the whole formula.
    [[nodiscard]] const Type & type() const
    {
        return types.at(syntax.root);
    }

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const CheckedExpression &) const = default;
};

/// The built-in functions of the formula language (LNG-016).
enum class Function : std::uint8_t
{
    SUM,       ///< `sum(x)`: sum over the pins of a group or the elements of a vector.
    MIN,       ///< `min(x)`: smallest value, like sum; `min(x, y)`: the smaller one, element-wise.
    MAX,       ///< `max(x)`: largest value, like sum; `max(x, y)`: the larger one, element-wise.
    AVG,       ///< `avg(x)`: mean value, like sum.
    ABS,       ///< `abs(x)`: magnitude, element-wise.
    SQRT,      ///< `sqrt(x)`: square root, element-wise; halves the dimension's exponents.
    IF,        ///< `if(condition, then, else)`: element-wise choice.
    POSITIONS, ///< `positions(set)`: 1, 2, …, n over an index set.
};

/// How a built-in function is written in formulas.
struct FunctionSignature
{
    std::string_view name;  ///< The name in formulas.
    Function function{};    ///< The function.
    std::size_t arity{};    ///< Number of arguments it needs.
    std::size_t optional{}; ///< Number of further arguments it may take.
};

/// All built-in functions with their names and arities.
inline constexpr std::array FUNCTIONS{
    FunctionSignature{ .name = "sum", .function = Function::SUM, .arity = 1 },
    FunctionSignature{ .name = "min", .function = Function::MIN, .arity = 1, .optional = 1 },
    FunctionSignature{ .name = "max", .function = Function::MAX, .arity = 1, .optional = 1 },
    FunctionSignature{ .name = "avg", .function = Function::AVG, .arity = 1 },
    FunctionSignature{ .name = "abs", .function = Function::ABS, .arity = 1 },
    FunctionSignature{ .name = "sqrt", .function = Function::SQRT, .arity = 1 },
    FunctionSignature{ .name = "if", .function = Function::IF, .arity = 3 },
    FunctionSignature{ .name = "positions", .function = Function::POSITIONS, .arity = 1 },
};

/// @brief Looks up a built-in function by its name in formulas.
/// @param[in] name  the name, e.g. "sum".
/// @return the function's signature, or std::nullopt if there is no such function.
[[nodiscard]] constexpr core::OptionalRef<FunctionSignature> signatureOf(std::string_view name) noexcept
{
    return core::findFirst(FUNCTIONS, name, &FunctionSignature::name);
}

/// @brief Looks up a built-in function by its name in formulas.
/// @param[in] name  the name, e.g. "sum".
/// @return the function, or std::nullopt if there is no such function.
[[nodiscard]] constexpr std::optional<Function> functionNamed(std::string_view name) noexcept
{
    return signatureOf(name).transform(&FunctionSignature::function);
}

/// @brief Names a built-in function.
/// @param[in] function  the function.
/// @return its name in formulas, e.g. "sum".
[[nodiscard]] std::string_view nameOf(Function function)
{
    const core::OptionalRef<FunctionSignature> signature = core::findFirst(FUNCTIONS, function, &FunctionSignature::function);
    GFC_ASSERT(signature.has_value()); // FUNCTIONS lists every enumerator
    return signature->name;
}

/// @brief Describes how many arguments a function takes, for error messages.
/// @param[in] signature  the function's signature.
/// @return e.g. "3", or "1 or 2" if the last argument is optional.
[[nodiscard]] std::string arityText(const FunctionSignature & signature)
{
    if (signature.optional == 0)
    {
        return std::to_string(signature.arity);
    }
    return std::format("{} or {}", signature.arity, signature.arity + signature.optional);
}

/// @brief Checks whether a function reduces a pin group or a vector to one value.
/// @param[in] function  the function.
/// @return true for sum, min, max and avg, which may take a pin group.
[[nodiscard]] constexpr bool isReduction(Function function) noexcept
{
    return function == Function::SUM || function == Function::MIN || function == Function::MAX || function == Function::AVG;
}

} // namespace gfc::expr

namespace gfc::expr::detail {

/// Position of the condition among the arguments of `if(condition, then, else)`.
inline constexpr std::size_t IF_CONDITION = 0;
/// Position of the value chosen where the condition is true.
inline constexpr std::size_t IF_THEN = 1;
/// Position of the value chosen where the condition is false.
inline constexpr std::size_t IF_ELSE = 2;

/// Groups of binary operators that share their typing rules.
enum class OperatorGroup : std::uint8_t
{
    LOGIC,          ///< `and`, `or`.
    COMPARISON,     ///< `<`, `<=`, `>`, `>=`, `==`, `!=`.
    ADDITIVE,       ///< `+`, `-`.
    MULTIPLICATIVE, ///< `*`, `/`.
};

/// @brief Classifies a binary operator.
/// @param[in] op  the operator.
/// @return the group whose typing rules apply to @p op.
[[nodiscard]] constexpr OperatorGroup groupOf(BinaryOperator op) noexcept
{
    switch (op) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class
    {
    case BinaryOperator::OR:
    case BinaryOperator::AND:
        return OperatorGroup::LOGIC;
    case BinaryOperator::LESS:
    case BinaryOperator::LESS_EQUAL:
    case BinaryOperator::GREATER:
    case BinaryOperator::GREATER_EQUAL:
    case BinaryOperator::EQUAL:
    case BinaryOperator::NOT_EQUAL:
        return OperatorGroup::COMPARISON;
    case BinaryOperator::ADD:
    case BinaryOperator::SUBTRACT:
        return OperatorGroup::ADDITIVE;
    case BinaryOperator::MULTIPLY:
    case BinaryOperator::DIVIDE:
        return OperatorGroup::MULTIPLICATIVE;
    }
    std::unreachable();
}

/// @brief What the checker knows about a node after checking it.
struct NodeInfo
{
    Type type;                      ///< The node's type.
    bool group{};                   ///< Whether the node is a pin group selection (`in[*].P`) that must be reduced.
    std::size_t element_position{}; ///< For Element nodes: position of the label in its index set.
};

/// @brief The facts about a node, or the type error found in it.
using CheckResult = std::expected<NodeInfo, FormulaError>;

/// @brief What checking one node needs to know about it besides its content.
struct CheckSite
{
    std::size_t column{};          ///< 1-based column of the node in the formula, for errors.
    bool names_index_set{ false }; ///< Whether the node is the argument of positions(), so it names an index set.
};

/// @brief Checks the nodes of a syntax tree in index order (children before parents, no recursion).
///
/// The checker owns copies of its inputs (value semantics); it only runs while libraries load.
class Checker
{
public:
    /// @brief Prepares checking a syntax tree.
    /// @param[in] syntax    the syntax tree.
    /// @param[in] scope     the names the formula may use.
    /// @param[in] registry  the known kinds (for messages).
    Checker(Syntax syntax, Scope scope, units::Registry registry) :
        _syntax{ std::move(syntax) },
        _scope{ std::move(scope) },
        _registry{ std::move(registry) },
        _group_allowed(_syntax.nodes.size(), false),
        _index_set_argument(_syntax.nodes.size(), false)
    {
        // Parents have larger indices than their children, so a reverse pass passes the permission
        // to use a pin group down from a reduction through element accesses (sum(in[*].P[L1])).
        for (const auto & [index, node] : std::views::enumerate(_syntax.nodes) | std::views::reverse)
        {
            const auto call = core::alternative<Call>(node.content);
            const auto function_of = [](const Call & named)
            {
                return functionNamed(named.function);
            };
            const std::optional<Function> function = call.and_then(function_of);
            if (function.has_value() && isReduction(*function))
            {
                for (const NodeIndex argument : call->arguments)
                {
                    _group_allowed.at(argument) = true;
                }
            }
            const bool single_argument = call.has_value() && call->arguments.size() == 1;
            if (single_argument && function == Function::POSITIONS)
            {
                _index_set_argument.at(call->arguments.front()) = true;
            }
            if (const auto element = core::alternative<Element>(node.content);
                element.has_value() && _group_allowed.at(static_cast<std::size_t>(index)))
            {
                _group_allowed.at(element->operand) = true;
            }
        }
    }

    /// @brief Checks all nodes.
    /// @param[in] source  the formula text, kept in the result for diagnostics.
    /// @return the checked formula, or the first type error.
    [[nodiscard]] std::expected<CheckedExpression, FormulaError> run(std::string source)
    {
        CheckedExpression checked{ .source = std::move(source), .syntax = _syntax, .types = {}, .element_positions = {} };
        checked.types.reserve(_syntax.nodes.size());
        checked.element_positions.reserve(_syntax.nodes.size());

        for (const auto [index, node] : core::indexed(_syntax.nodes))
        {
            const CheckSite site{ .column = node.column, .names_index_set = _index_set_argument.at(index) };
            auto info = std::visit(
                [&](const auto & content)
                {
                    return check(content, site);
                },
                node.content);
            if (!info.has_value())
            {
                return std::unexpected{ std::move(info.error()) };
            }
            if (info->group && !_group_allowed.at(index))
            {
                return fail(node.column, "a pin group selection ('[*]') must be reduced with sum, min, max or avg");
            }
            _infos.push_back(*info);
            checked.types.push_back(info->type);
            checked.element_positions.push_back(info->element_position);
        }
        return checked;
    }

private:
    /// @brief Builds a type error.
    /// @param[in] column   where the error is.
    /// @param[in] message  what is wrong.
    /// @return the error.
    [[nodiscard]] static std::unexpected<FormulaError> fail(std::size_t column, std::string message)
    {
        return std::unexpected{ FormulaError{ .message = std::move(message), .column = column } };
    }

    /// @brief Describes a type for error messages.
    /// @param[in] type  the type.
    /// @return e.g. "power[phases]".
    [[nodiscard]] std::string describe(const Type & type) const
    {
        return expr::describe(type, _registry);
    }

    /// @brief Gives the facts about an already checked node.
    /// @param[in] index  the node index; it is smaller than the index of the node being checked.
    /// @return the facts about the node.
    [[nodiscard]] const NodeInfo & info(NodeIndex index) const
    {
        return _infos.at(index);
    }

    /// @brief Gives a result type the shape (index set and size) of its vector operand.
    /// @param[in] result  the result type without shape.
    /// @param[in] lhs     the left operand type.
    /// @param[in] rhs     the right operand type.
    /// @param[in] column  where to report an error.
    /// @return @p result with the shape of the vector operand, or an error if both operands are
    ///         vectors over different index sets.
    [[nodiscard]] static std::expected<Type, FormulaError> mergeShape(Type result, const Type & lhs, const Type & rhs, std::size_t column)
    {
        if (lhs.index_set.has_value() && rhs.index_set.has_value() && lhs.index_set != rhs.index_set)
        {
            return fail(column, std::format("cannot combine [{}] with [{}]", *lhs.index_set, *rhs.index_set));
        }
        const Type & shaped = lhs.index_set.has_value() ? lhs : rhs;
        result.index_set = shaped.index_set;
        result.size = shaped.size;
        return result;
    }

    /// @brief Gives the type of `lhs + rhs` (also used for comparisons and `if`): same dimension, compatible kinds.
    /// @param[in] lhs     the left operand type.
    /// @param[in] rhs     the right operand type.
    /// @param[in] column  where to report an error.
    /// @param[in] what    the operation for error messages, e.g. "add".
    /// @return the combined type, or why the operands do not fit.
    [[nodiscard]] std::expected<Type, FormulaError>
        compatible(const Type & lhs, const Type & rhs, std::size_t column, std::string_view what) const
    {
        if (lhs.category != Category::QUANTITY || rhs.category != Category::QUANTITY)
        {
            return fail(column, std::format("{} needs quantities, got {} and {}", what, describe(lhs), describe(rhs)));
        }
        if (lhs.dimension != rhs.dimension || (lhs.kind.has_value() && rhs.kind.has_value() && lhs.kind != rhs.kind))
        {
            return fail(column, std::format("cannot {} {} and {}", what, describe(lhs), describe(rhs)));
        }
        Type result = lhs;
        result.kind = lhs.kind.has_value() ? lhs.kind : rhs.kind;
        return mergeShape(result, lhs, rhs, column);
    }

    /// @brief Tells whether a type is a plain number (dimensionless and without kind).
    /// @param[in] type  the type.
    /// @return true for plain numbers such as `2` or `0.95`.
    [[nodiscard]] static bool isPlainNumber(const Type & type) noexcept
    {
        return type.category == Category::QUANTITY && type.dimension.isDimensionless() && !type.kind.has_value();
    }

    /// @brief Types a literal: its unit gives dimension and kind.
    /// @param[in] literal  the literal.
    /// @param[in] site     the node's position (unused).
    /// @return the facts about the node.
    static CheckResult check(const Literal & literal, [[maybe_unused]] const CheckSite & site)
    {
        return NodeInfo{
            .type = { .category = Category::QUANTITY,
                     .dimension = literal.value.dimension,
                     .kind = literal.value.kind,
                     .index_set = std::nullopt,
                     .size = 1, },
            .group = false,
        };
    }

    /// @brief Types a reference from the scope; an argument of positions() must name an index set.
    /// @param[in] reference  the reference.
    /// @param[in] site       the node's position.
    /// @return the facts about the node, or why the reference is invalid.
    CheckResult check(const Reference & reference, const CheckSite & site) const
    {
        if (site.names_index_set)
        {
            return checkIndexSetName(reference, site.column);
        }
        return checkSymbol(reference, site.column);
    }

    /// @brief Types the argument of positions(), which names an index set instead of a value.
    /// @param[in] reference  the reference.
    /// @param[in] column     the column of the reference, for errors.
    /// @return a vector type over the index set, or why the reference names none.
    CheckResult checkIndexSetName(const Reference & reference, std::size_t column) const
    {
        const auto set = _scope.index_sets.find(reference.name);
        if (reference.pin.has_value() || reference.field.has_value() || set == _scope.index_sets.end())
        {
            return fail(column, std::format("positions() needs the name of an index set, got '{}'", keyOf(reference)));
        }
        return NodeInfo{
            .type = { .category = Category::QUANTITY,
                     .dimension = {},
                     .kind = std::nullopt,
                     .index_set = reference.name,
                     .size = set->second.size(), },
            .group = false,
        };
    }

    /// @brief Types a reference to a parameter, value or pin from the scope.
    /// @param[in] reference  the reference.
    /// @param[in] column     the column of the reference, for errors.
    /// @return the facts about the node, or why the reference is invalid.
    CheckResult checkSymbol(const Reference & reference, std::size_t column) const
    {
        const std::string key = keyOf(reference);
        const auto found = _scope.symbols.find(key);
        if (found == _scope.symbols.end())
        {
            if (!reference.pin.has_value() && reference.field.has_value()
                && _scope.symbols.contains(std::format("{}[*].{}", reference.name, *reference.field)))
            {
                return fail(column,
                            std::format("'{}' is a pin group: select pins with {}[*].{} or {}[0].{}",
                                        reference.name,
                                        reference.name,
                                        *reference.field,
                                        reference.name,
                                        *reference.field));
            }
            return fail(column, std::format("unknown name '{}'", key));
        }
        const Symbol & symbol = found->second;
        if (!reference.pin.has_value())
        {
            return NodeInfo{ .type = symbol.type, .group = false };
        }
        if (reference.pin->index.has_value() && *reference.pin->index >= symbol.group_size.value_or(0))
        {
            return fail(column,
                        std::format("pin index {} is out of range, '{}' has {} pins",
                                    *reference.pin->index,
                                    reference.name,
                                    symbol.group_size.value_or(0)));
        }
        return NodeInfo{ .type = symbol.type, .group = !reference.pin->index.has_value() };
    }

    /// @brief Types an element access such as `P[L1]`: the label must belong to the operand's index set.
    /// @param[in] element  the element access.
    /// @param[in] site     the node's position.
    /// @return the facts about the node including the label's position, or why the access is invalid.
    CheckResult check(const Element & element, const CheckSite & site) const
    {
        const std::size_t column = site.column;
        const Type & operand = info(element.operand).type;
        if (!operand.index_set.has_value())
        {
            return fail(column, std::format("[{}] needs a vector, got {}", element.label, describe(operand)));
        }
        const auto set = _scope.index_sets.find(*operand.index_set);
        if (set == _scope.index_sets.end())
        {
            return fail(column, std::format("unknown index set '{}'", *operand.index_set));
        }
        const auto label = std::ranges::find(set->second, element.label);
        if (label == set->second.end())
        {
            return fail(column, std::format("'{}' is not a label of index set '{}'", element.label, *operand.index_set));
        }
        Type result = operand;
        result.index_set.reset();
        result.size = 1;
        return NodeInfo{
            .type = std::move(result),
            .group = info(element.operand).group,
            .element_position = static_cast<std::size_t>(std::distance(set->second.begin(), label)),
        };
    }

    /// @brief Types a unary operation: minus keeps the kind, `not` needs a boolean.
    /// @param[in] unary  the operation.
    /// @param[in] site   the node's position.
    /// @return the facts about the node, or why the operand does not fit.
    CheckResult check(const Unary & unary, const CheckSite & site) const
    {
        const std::size_t column = site.column;
        const Type & operand = info(unary.operand).type;
        const Category expected = unary.op == UnaryOperator::NOT ? Category::BOOLEAN : Category::QUANTITY;
        if (operand.category != expected)
        {
            return fail(column,
                        std::format("'{}' cannot be applied to {}", unary.op == UnaryOperator::NOT ? "not" : "-", describe(operand)));
        }
        return NodeInfo{ .type = operand, .group = false };
    }

    /// @brief Types a binary operation (arithmetic, comparison, logic) following the kind rules.
    /// @param[in] binary  the operation.
    /// @param[in] site    the node's position.
    /// @return the facts about the node, or why the operands do not fit.
    CheckResult check(const Binary & binary, const CheckSite & site) const
    {
        const std::size_t column = site.column;
        const Type & lhs = info(binary.lhs).type;
        const Type & rhs = info(binary.rhs).type;
        const auto result = [&]() -> std::expected<Type, FormulaError>
        {
            switch (groupOf(binary.op)) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class
            {
            case OperatorGroup::LOGIC:
                return checkLogic(lhs, rhs, column);
            case OperatorGroup::COMPARISON:
                return checkComparison(lhs, rhs, column);
            case OperatorGroup::ADDITIVE:
                return compatible(lhs, rhs, column, binary.op == BinaryOperator::ADD ? "add" : "subtract");
            case OperatorGroup::MULTIPLICATIVE:
                return checkProduct(binary.op, lhs, rhs, column);
            }
            std::unreachable();
        }();
        if (!result.has_value())
        {
            return std::unexpected{ result.error() };
        }
        return NodeInfo{ .type = *result, .group = false };
    }

    /// @brief Types `and` and `or`: both operands are booleans.
    /// @param[in] lhs     the left operand type.
    /// @param[in] rhs     the right operand type.
    /// @param[in] column  where to report an error.
    /// @return the boolean result type, or why the operands do not fit.
    [[nodiscard]] std::expected<Type, FormulaError> checkLogic(const Type & lhs, const Type & rhs, std::size_t column) const
    {
        if (lhs.category != Category::BOOLEAN || rhs.category != Category::BOOLEAN)
        {
            return fail(column, std::format("'and'/'or' need booleans, got {} and {}", describe(lhs), describe(rhs)));
        }
        return mergeShape(booleanType(), lhs, rhs, column);
    }

    /// @brief Types a comparison: the operands must be addable, the result is a boolean of their shape.
    /// @param[in] lhs     the left operand type.
    /// @param[in] rhs     the right operand type.
    /// @param[in] column  where to report an error.
    /// @return the boolean result type, or why the operands do not fit.
    [[nodiscard]] std::expected<Type, FormulaError> checkComparison(const Type & lhs, const Type & rhs, std::size_t column) const
    {
        const auto boolean_of_shape = [&](const Type & merged)
        {
            return mergeShape(booleanType(), merged, merged, column);
        };
        return compatible(lhs, rhs, column, "compare").and_then(boolean_of_shape);
    }

    /// @brief Types `*` and `/`: the dimensions multiply or divide; scaling by a plain number keeps the kind.
    /// @param[in] op      MULTIPLY or DIVIDE.
    /// @param[in] lhs     the left operand type.
    /// @param[in] rhs     the right operand type.
    /// @param[in] column  where to report an error.
    /// @return the product or quotient type, or why the operands do not fit.
    [[nodiscard]] std::expected<Type, FormulaError>
        checkProduct(BinaryOperator op, const Type & lhs, const Type & rhs, std::size_t column) const
    {
        if (lhs.category != Category::QUANTITY || rhs.category != Category::QUANTITY)
        {
            return fail(column, std::format("'*'/'/' need quantities, got {} and {}", describe(lhs), describe(rhs)));
        }
        const bool multiply = op == BinaryOperator::MULTIPLY;
        const std::optional<units::Dimension> dimension =
            multiply ? lhs.dimension.multipliedBy(rhs.dimension) : lhs.dimension.dividedBy(rhs.dimension);
        if (!dimension.has_value())
        {
            return fail(column, "dimension exponent out of range");
        }
        Type product{
            .category = Category::QUANTITY,
            .dimension = *dimension,
            .kind = std::nullopt,
            .index_set = std::nullopt,
            .size = 1,
        };
        // Scaling by a plain number keeps the kind: 2 * P and P / 2 are still powers, but 2 / P is not.
        if (isPlainNumber(rhs))
        {
            product.kind = lhs.kind;
        }
        else if (multiply && isPlainNumber(lhs))
        {
            product.kind = rhs.kind;
        }
        return mergeShape(product, lhs, rhs, column);
    }

    /// @brief Types a power: the dimension is raised; the kind is kept only for exponent 1.
    /// @param[in] power  the operation.
    /// @param[in] site   the node's position.
    /// @return the facts about the node, or why the base does not fit.
    CheckResult check(const Power & power, const CheckSite & site) const
    {
        const std::size_t column = site.column;
        const Type & base = info(power.base).type;
        if (base.category != Category::QUANTITY)
        {
            return fail(column, std::format("'^' needs a quantity, got {}", describe(base)));
        }
        const std::optional<units::Dimension> dimension = base.dimension.raisedTo(power.exponent);
        if (!dimension.has_value())
        {
            return fail(column, "dimension exponent out of range");
        }
        Type result = base;
        result.dimension = *dimension;
        if (power.exponent != 1)
        {
            result.kind.reset();
        }
        return NodeInfo{ .type = std::move(result), .group = false };
    }

    /// @brief Types a reduction (sum, min, max, avg): a pin group or vector becomes one value.
    /// @param[in] call    the call, with one argument.
    /// @param[in] column  the column of the call, for errors.
    /// @return the facts about the node, or why the argument does not fit.
    CheckResult checkReduction(const Call & call, std::size_t column) const
    {
        const NodeInfo & argument = info(call.arguments.front());
        if (argument.type.category != Category::QUANTITY)
        {
            return fail(column, std::format("{}() needs a quantity, got {}", call.function, describe(argument.type)));
        }
        Type result = argument.type;
        if (!argument.group)
        {
            result.index_set.reset();
            result.size = 1;
        }
        return NodeInfo{ .type = std::move(result), .group = false };
    }

    /// @brief Types min(x, y) and max(x, y): two compatible quantities, compared element by element. A pin
    /// group counts as the type of one of its pins, because all of them take part.
    /// @param[in] call    the call, with two arguments.
    /// @param[in] column  the column of the call, for errors.
    /// @return the facts about the node, or why the arguments do not fit.
    CheckResult checkExtremum(const Call & call, std::size_t column) const
    {
        const Type & first = info(call.arguments.front()).type;
        const Type & second = info(call.arguments.back()).type;
        const auto to_info = [](Type type)
        {
            return NodeInfo{ .type = std::move(type), .group = false };
        };
        return compatible(first, second, column, "compare").transform(to_info);
    }

    /// @brief Types abs() and sqrt(); sqrt() halves every exponent of the dimension.
    /// @param[in] call      the call, with one argument.
    /// @param[in] function  ABS or SQRT.
    /// @param[in] column    the column of the call, for errors.
    /// @return the facts about the node, or why the argument does not fit.
    CheckResult checkMagnitude(const Call & call, Function function, std::size_t column) const
    {
        Type result = info(call.arguments.front()).type;
        if (result.category != Category::QUANTITY)
        {
            return fail(column, std::format("{}() needs a quantity, got {}", call.function, describe(result)));
        }
        if (function == Function::SQRT)
        {
            // √(L^a·M^b·…) = L^(a/2)·M^(b/2)·…: the square root halves every exponent.
            constexpr int SQUARE_ROOT_DEGREE = 2;
            const std::optional<units::Dimension> root = result.dimension.root(SQUARE_ROOT_DEGREE);
            if (!root.has_value())
            {
                return fail(column, std::format("sqrt() of {} has no valid dimension", describe(result)));
            }
            result.dimension = *root;
            result.kind.reset();
        }
        return NodeInfo{ .type = std::move(result), .group = false };
    }

    /// @brief Types if(condition, then, else): a boolean condition and two compatible branches.
    /// @param[in] call    the call, with three arguments.
    /// @param[in] column  the column of the call, for errors.
    /// @return the facts about the node, or why the arguments do not fit.
    CheckResult checkIf(const Call & call, std::size_t column) const
    {
        const Type & condition = info(call.arguments.at(IF_CONDITION)).type;
        if (condition.category != Category::BOOLEAN)
        {
            return fail(column, std::format("if() needs a boolean condition, got {}", describe(condition)));
        }
        const Type & when_true = info(call.arguments.at(IF_THEN)).type;
        const Type & when_false = info(call.arguments.at(IF_ELSE)).type;
        const auto shaped_by_condition = [&](const Type & branches)
        {
            return mergeShape(branches, branches, condition, column);
        };
        auto result = compatible(when_true, when_false, column, "choose between").and_then(shaped_by_condition);
        if (!result.has_value())
        {
            return std::unexpected{ std::move(result.error()) };
        }
        return NodeInfo{ .type = *result, .group = false };
    }

    /// @brief Types a function call (sum, min, max, avg, abs, sqrt, if, positions).
    /// @param[in] call  the call.
    /// @param[in] site  the node's position.
    /// @return the facts about the node, or why the function or its arguments do not fit.
    CheckResult check(const Call & call, const CheckSite & site) const
    {
        const std::size_t column = site.column;
        const core::OptionalRef<FunctionSignature> signature = signatureOf(call.function);
        if (!signature.has_value())
        {
            return fail(column, std::format("unknown function '{}'", call.function));
        }
        const std::size_t given = call.arguments.size();
        const std::size_t most = signature->arity + signature->optional;
        if (given < signature->arity || given > most)
        {
            return fail(column, std::format("{}() takes {} argument(s), got {}", call.function, arityText(*signature), given));
        }
        switch (signature->function) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class
        {
        case Function::SUM:
        case Function::MIN:
        case Function::MAX:
        case Function::AVG:
            return given == 1 ? checkReduction(call, column) : checkExtremum(call, column);
        case Function::IF:
            return checkIf(call, column);
        case Function::POSITIONS:
            return NodeInfo{ .type = info(call.arguments.front()).type, .group = false };
        case Function::ABS:
        case Function::SQRT:
            return checkMagnitude(call, signature->function, column);
        }
        std::unreachable();
    }

    Syntax _syntax;                        ///< The syntax tree being checked.
    Scope _scope;                          ///< The names the formula may use.
    units::Registry _registry;             ///< The known kinds, for messages.
    std::vector<bool> _group_allowed;      ///< Per node: whether it may be a pin group (it is reduced).
    std::vector<bool> _index_set_argument; ///< Per node: whether it is the argument of positions().
    std::vector<NodeInfo> _infos;          ///< The facts about all nodes checked so far.
};

} // namespace gfc::expr::detail

export namespace gfc::expr {

/// @brief Infers and verifies the types of a parsed formula.
/// @param[in] source    the formula text (kept for diagnostics).
/// @param[in] syntax    its syntax tree.
/// @param[in] scope     the names the formula may use.
/// @param[in] registry  the known kinds (for messages).
/// @return the checked formula, or the first type error.
[[nodiscard]] std::expected<CheckedExpression, FormulaError>
    check(std::string source, Syntax syntax, const Scope & scope, const units::Registry & registry)
{
    return detail::Checker{ std::move(syntax), scope, registry }.run(std::move(source));
}

/// @brief Parses and checks a formula.
/// @param[in] text      the formula.
/// @param[in] scope     the names the formula may use.
/// @param[in] registry  the known units and kinds.
/// @return the checked formula, or the first syntax or type error.
[[nodiscard]] std::expected<CheckedExpression, FormulaError>
    compile(std::string_view text, const Scope & scope, const units::Registry & registry)
{
    return parse(text, registry)
        .and_then(
            [&](Syntax syntax)
            {
                return check(std::string{ text }, std::move(syntax), scope, registry);
            });
}

} // namespace gfc::expr
