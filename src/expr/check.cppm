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

/// @brief Checks whether a function reduces a pin group to one value.
/// @param[in] name  the function name.
/// @return true if @p name is a reduction function (sum, min, max, avg), which may take a pin group.
[[nodiscard]] constexpr bool isReduction(std::string_view name) noexcept
{
    return name == "sum" || name == "min" || name == "max" || name == "avg";
}

} // namespace gfc::expr

namespace gfc::expr::detail {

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
            if (call.has_value() && call->arguments.size() == 1 && isReduction(call->function))
            {
                _group_allowed.at(call->arguments.front()) = true;
            }
            if (call.has_value() && call->arguments.size() == 1 && call->function == "positions")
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
        const std::size_t column = site.column;
        if (site.names_index_set)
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
        std::expected<Type, FormulaError> result = std::unexpected{ FormulaError{} };

        switch (binary.op) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
        {
        case BinaryOperator::OR:
        case BinaryOperator::AND:
            if (lhs.category != Category::BOOLEAN || rhs.category != Category::BOOLEAN)
            {
                return fail(column, std::format("'and'/'or' need booleans, got {} and {}", describe(lhs), describe(rhs)));
            }
            result = mergeShape(booleanType(), lhs, rhs, column);
            break;
        case BinaryOperator::LESS:
        case BinaryOperator::LESS_EQUAL:
        case BinaryOperator::GREATER:
        case BinaryOperator::GREATER_EQUAL:
        case BinaryOperator::EQUAL:
        case BinaryOperator::NOT_EQUAL:
            result = compatible(lhs, rhs, column, "compare")
                         .and_then(
                             [&](const Type & merged)
                             {
                                 return mergeShape(booleanType(), merged, merged, column);
                             });
            break;
        case BinaryOperator::ADD:
            result = compatible(lhs, rhs, column, "add");
            break;
        case BinaryOperator::SUBTRACT:
            result = compatible(lhs, rhs, column, "subtract");
            break;
        case BinaryOperator::MULTIPLY:
        case BinaryOperator::DIVIDE:
            {
                if (lhs.category != Category::QUANTITY || rhs.category != Category::QUANTITY)
                {
                    return fail(column, std::format("'*'/'/' need quantities, got {} and {}", describe(lhs), describe(rhs)));
                }
                const bool multiply = binary.op == BinaryOperator::MULTIPLY;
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
                // Scaling by a plain number keeps the kind: 2 * P is still a power.
                if (isPlainNumber(rhs))
                {
                    product.kind = lhs.kind;
                }
                else if (multiply && isPlainNumber(lhs))
                {
                    product.kind = rhs.kind;
                }
                result = mergeShape(product, lhs, rhs, column);
                break;
            }
        }
        if (!result.has_value())
        {
            return std::unexpected{ std::move(result.error()) };
        }
        return NodeInfo{ .type = *result, .group = false };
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

    /// @brief Gives the number of arguments a built-in function takes.
    /// @param[in] function  the function name.
    /// @return the number of arguments, or std::nullopt if there is no such function.
    [[nodiscard]] static std::optional<std::size_t> arityOf(std::string_view function) noexcept
    {
        if (isReduction(function) || function == "abs" || function == "sqrt" || function == "positions")
        {
            return 1;
        }
        if (function == "if")
        {
            return 3;
        }
        return std::nullopt;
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

    /// @brief Types abs() and sqrt(); sqrt() halves every exponent of the dimension.
    /// @param[in] call    the call, with one argument.
    /// @param[in] column  the column of the call, for errors.
    /// @return the facts about the node, or why the argument does not fit.
    CheckResult checkMagnitude(const Call & call, std::size_t column) const
    {
        Type result = info(call.arguments.front()).type;
        if (result.category != Category::QUANTITY)
        {
            return fail(column, std::format("{}() needs a quantity, got {}", call.function, describe(result)));
        }
        if (call.function == "sqrt")
        {
            const std::optional<units::Dimension> root = result.dimension.root(2);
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
        const Type & condition = info(call.arguments.at(0)).type;
        if (condition.category != Category::BOOLEAN)
        {
            return fail(column, std::format("if() needs a boolean condition, got {}", describe(condition)));
        }
        auto result = compatible(info(call.arguments.at(1)).type, info(call.arguments.at(2)).type, column, "choose between")
                          .and_then(
                              [&](const Type & branches)
                              {
                                  return mergeShape(branches, branches, condition, column);
                              });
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
        const std::optional<std::size_t> arity = arityOf(call.function);
        if (!arity.has_value())
        {
            return fail(column, std::format("unknown function '{}'", call.function));
        }
        if (call.arguments.size() != *arity)
        {
            return fail(column, std::format("{}() takes {} argument(s), got {}", call.function, *arity, call.arguments.size()));
        }
        if (isReduction(call.function))
        {
            return checkReduction(call, column);
        }
        if (call.function == "if")
        {
            return checkIf(call, column);
        }
        if (call.function == "positions")
        {
            return NodeInfo{ .type = info(call.arguments.front()).type, .group = false };
        }
        return checkMagnitude(call, column);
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
