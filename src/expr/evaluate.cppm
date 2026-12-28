module;

#include "gfc/contracts.hpp"

export module gfc.expr:evaluate;

import std;
import gfc.core;
import :check;
import :syntax;
import :types;

export namespace gfc::expr {

/// The values of one field over all pins of a pin group; unconnected pins have no value.
using GroupValue = std::vector<std::optional<Value>>;

/// The runtime values of the symbols a formula refers to, by scope key (see `keyOf`).
struct Environment
{
    std::map<std::string, Value, std::less<>> values;      ///< Values of parameters, named values and single pins.
    std::map<std::string, GroupValue, std::less<>> groups; ///< Values of pin group fields ("pin[*].field").
};

} // namespace gfc::expr

namespace gfc::expr::detail {

using NodeValue = std::variant<Value, GroupValue>;
using NodeResult = std::expected<NodeValue, FormulaError>;

/// A binary operation on single elements.
using ElementOperation = std::function_ref<double(double, double)>;

/// @brief Reads an element of an operand that takes part in an element-wise operation; a scalar stands for
/// every element (broadcast).
/// @param[in] value    the operand.
/// @param[in] element  the element position in the result.
/// @return the element at @p element, or the only element of a scalar.
[[nodiscard]] double elementAt(const Value & value, std::size_t element)
{
    const std::size_t position = value.elements.size() == 1 ? 0 : element;
    return value.elements.at(position);
}

/// @brief Combines two values element by element; a scalar operand is used for every element.
/// @param[in] lhs        the left operand.
/// @param[in] rhs        the right operand; same size as @p lhs, or either of them is a scalar.
/// @param[in] operation  combines one element of each operand.
/// @return the combined value, as large as the larger operand.
[[nodiscard]] Value broadcast(const Value & lhs, const Value & rhs, ElementOperation operation)
{
    const std::size_t size = std::max(lhs.elements.size(), rhs.elements.size());
    Value result;
    result.elements.reserve(size);
    for (std::size_t element = 0; element < size; ++element)
    {
        const double left = elementAt(lhs, element);
        const double right = elementAt(rhs, element);
        result.elements.push_back(operation(left, right));
    }
    return result;
}

/// @brief Applies a function to every element of a value.
/// @param[in] operand    the value.
/// @param[in] operation  the function applied to each element.
/// @return the value of the results, as large as @p operand.
[[nodiscard]] Value map(const Value & operand, std::function_ref<double(double)> operation)
{
    Value result;
    result.elements.reserve(operand.elements.size());
    std::ranges::transform(operand.elements, std::back_inserter(result.elements), operation);
    return result;
}

/// @brief Encodes a boolean as an element value (booleans are stored as 1 and 0).
/// @param[in] value  the boolean.
/// @return 1.0 for true, 0.0 for false.
[[nodiscard]] double truth(bool value) noexcept
{
    return value ? 1.0 : 0.0;
}

/// Largest relative difference of two numbers that comparisons treat as equal. Rounding errors of a formula
/// are around 1e-15 of its value, and no rating or measured value is known to 1e-9.
inline constexpr double COMPARISON_TOLERANCE = 1e-9;

/// @brief Tells whether two numbers are equal except for rounding errors.
/// @param[in] left   a number.
/// @param[in] right  another number.
/// @return true if they differ by at most COMPARISON_TOLERANCE of the larger one.
[[nodiscard]] bool nearlyEqual(double left, double right) noexcept
{
    // |l − r| ≤ ε · max(|l|, |r|): relative, because values in SI units span many orders of magnitude.
    const double magnitude = std::max(std::abs(left), std::abs(right));
    return std::islessequal(std::abs(left - right), COMPARISON_TOLERANCE * magnitude);
}

/// @brief Applies a binary operator to one element of each operand. Comparisons treat nearly equal numbers
/// as equal, so a value that reaches its limit exactly does not exceed it because of a rounding error. They
/// use the quiet comparison functions, so NaN never raises a floating-point exception.
/// @param[in] op     the operator.
/// @param[in] left   the element of the left operand.
/// @param[in] right  the element of the right operand.
/// @return the result element; booleans are 1 or 0.
[[nodiscard]] double applyBinary(BinaryOperator op, double left, double right) noexcept
{
    switch (op) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
    {
    case BinaryOperator::OR:
        return truth(isTrue(left) || isTrue(right));
    case BinaryOperator::AND:
        return truth(isTrue(left) && isTrue(right));
    case BinaryOperator::LESS:
        return truth(std::isless(left, right) && !nearlyEqual(left, right));
    case BinaryOperator::LESS_EQUAL:
        return truth(std::isless(left, right) || nearlyEqual(left, right));
    case BinaryOperator::GREATER:
        return truth(std::isgreater(left, right) && !nearlyEqual(left, right));
    case BinaryOperator::GREATER_EQUAL:
        return truth(std::isgreater(left, right) || nearlyEqual(left, right));
    case BinaryOperator::EQUAL:
        return truth(nearlyEqual(left, right));
    case BinaryOperator::NOT_EQUAL:
        return truth(!nearlyEqual(left, right));
    case BinaryOperator::ADD:
        return left + right;
    case BinaryOperator::SUBTRACT:
        return left - right;
    case BinaryOperator::MULTIPLY:
        return left * right;
    case BinaryOperator::DIVIDE:
        return left / right;
    }
    std::unreachable();
}

/// @brief Folds one element into the running result of a reduction.
/// @param[in] function     SUM, MIN, MAX or AVG (AVG sums here and divides at the end).
/// @param[in] accumulated  the result so far.
/// @param[in] next         the next element.
/// @return the new result.
/// @pre `isReduction(function)`
[[nodiscard]] double accumulate(Function function, double accumulated, double next) GFC_PRE(isReduction(function))
{
    if (function == Function::MIN)
    {
        return std::min(accumulated, next);
    }
    if (function == Function::MAX)
    {
        return std::max(accumulated, next);
    }
    return accumulated + next;
}

/// @brief What the evaluation of one node needs to know about it besides its content.
struct NodeSite
{
    std::size_t column{};           ///< 1-based column of the node in the formula, for errors.
    std::size_t result_size{};      ///< Number of elements of the node's checked type.
    std::size_t element_position{}; ///< Element picked by an Element node (0 for other nodes).
};

/// @brief Evaluates nodes in index order (children before parents).
///
/// Each node keeps its own result or error; an error only propagates into nodes that use it, so
/// `if` can skip a failing branch. The evaluator owns only its results; the expression and the
/// environment are passed to `run`.
class Evaluator
{
public:
    /// @brief Evaluates all nodes of an expression.
    /// @param[in] expression   the checked formula.
    /// @param[in] environment  the values of all symbols it refers to.
    /// @return the value of the root node, or the error that reached it.
    [[nodiscard]] std::expected<Value, FormulaError> run(const CheckedExpression & expression, const Environment & environment)
    {
        _results.reserve(expression.syntax.nodes.size());
        for (const auto [index, node] : core::indexed(expression.syntax.nodes))
        {
            const NodeSite site{
                .column = node.column,
                .result_size = expression.types.at(index).size,
                .element_position = expression.element_positions.at(index),
            };
            _results.push_back(std::visit(
                [&](const auto & content) -> NodeResult
                {
                    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(content)>, Reference>)
                    {
                        return evaluate(content, site, environment);
                    }
                    else
                    {
                        return evaluate(content, site);
                    }
                },
                node.content));
        }
        return scalarOrVector(expression.syntax.root);
    }

private:
    /// @brief Builds an evaluation error.
    /// @param[in] column   where the error is.
    /// @param[in] message  what is wrong.
    /// @return the error.
    [[nodiscard]] static std::unexpected<FormulaError> fail(std::size_t column, std::string message)
    {
        return std::unexpected{ FormulaError{ .message = std::move(message), .column = column } };
    }

    /// @brief Reads the result of an already evaluated node that is not a pin group.
    /// @param[in] index  the node.
    /// @return the value of the node, or the error its evaluation produced.
    [[nodiscard]] std::expected<Value, FormulaError> scalarOrVector(NodeIndex index) const
    {
        const NodeResult & result = _results.at(index);
        if (!result.has_value())
        {
            return std::unexpected{ result.error() };
        }
        return std::get<Value>(*result);
    }

    /// @brief Evaluates a literal.
    /// @param[in] literal  the literal.
    /// @param[in] site     the node's position (unused).
    /// @return the literal's value in SI units.
    static NodeResult evaluate(const Literal & literal, [[maybe_unused]] const NodeSite & site)
    {
        return Value{ { literal.value.value } };
    }

    /// @brief Looks up the value of a reference.
    /// @param[in] reference    the reference.
    /// @param[in] site         the node's position.
    /// @param[in] environment  the values of all symbols.
    /// @return the value, the pin group, or why it has no value (unconnected pin).
    static NodeResult evaluate(const Reference & reference, const NodeSite & site, const Environment & environment)
    {
        const std::string key = keyOf(reference);
        if (!reference.pin.has_value())
        {
            const auto found = environment.values.find(key);
            if (found == environment.values.end())
            {
                return fail(site.column, std::format("'{}' has no value", key));
            }
            return found->second;
        }
        const auto found = environment.groups.find(key);
        if (found == environment.groups.end())
        {
            return fail(site.column, std::format("'{}' has no value", key));
        }
        if (!reference.pin->index.has_value())
        {
            return found->second;
        }
        const std::size_t pin = *reference.pin->index;
        if (pin >= found->second.size() || !found->second.at(pin).has_value())
        {
            return fail(site.column, std::format("pin {}[{}] is not connected", reference.name, pin));
        }
        return *found->second.at(pin);
    }

    /// @brief Picks an element of a vector (for each pin of a group).
    /// @param[in] element  the element access.
    /// @param[in] site     the node's position, with the element position found by the checker.
    /// @return the element, or the operand's error.
    NodeResult evaluate(const Element & element, const NodeSite & site) const
    {
        const NodeResult & operand = _results.at(element.operand);
        if (!operand.has_value())
        {
            return operand;
        }
        const std::size_t position = site.element_position;
        const auto pick = [&](const Value & value) -> std::expected<Value, FormulaError>
        {
            if (position >= value.elements.size())
            {
                return fail(site.column, std::format("value has no element '{}'", element.label));
            }
            return Value{ { value.elements.at(position) } };
        };
        if (const auto group = core::alternative<GroupValue>(*operand))
        {
            GroupValue picked;
            picked.reserve(group->size());
            for (const std::optional<Value> & pin : *group)
            {
                if (!pin.has_value())
                {
                    picked.emplace_back();
                    continue;
                }
                auto value = pick(*pin);
                if (!value.has_value())
                {
                    return std::unexpected{ std::move(value.error()) };
                }
                picked.emplace_back(std::move(*value));
            }
            return picked;
        }
        return pick(std::get<Value>(*operand));
    }

    /// @brief Evaluates a unary minus, plus or `not`.
    /// @param[in] unary  the operation.
    /// @param[in] site   the node's position (unused).
    /// @return the result, or the operand's error.
    NodeResult evaluate(const Unary & unary, [[maybe_unused]] const NodeSite & site) const
    {
        return scalarOrVector(unary.operand)
            .transform(
                [&](const Value & operand) -> NodeValue
                {
                    if (unary.op == UnaryOperator::NOT)
                    {
                        return map(operand,
                                   [](double value)
                                   {
                                       return truth(!isTrue(value));
                                   });
                    }
                    return map(operand,
                               [](double value)
                               {
                                   return -value;
                               });
                });
    }

    /// @brief Evaluates a binary operation element-wise (scalars are broadcast).
    /// @param[in] binary  the operation.
    /// @param[in] site    the node's position.
    /// @return the result, an operand's error, or division by zero and overflow errors.
    NodeResult evaluate(const Binary & binary, const NodeSite & site) const
    {
        auto lhs = scalarOrVector(binary.lhs);
        if (!lhs.has_value())
        {
            return std::unexpected{ std::move(lhs.error()) };
        }
        auto rhs = scalarOrVector(binary.rhs);
        if (!rhs.has_value())
        {
            return std::unexpected{ std::move(rhs.error()) };
        }
        const auto is_zero = [](double value)
        {
            return !std::islessgreater(value, 0.0);
        };
        if (binary.op == BinaryOperator::DIVIDE && std::ranges::any_of(rhs->elements, is_zero))
        {
            return fail(site.column, "division by zero");
        }
        const auto apply = [op = binary.op](double left, double right)
        {
            return applyBinary(op, left, right);
        };
        // Comparisons and logic always give 1 or 0; only arithmetic can overflow.
        return finite(broadcast(*lhs, *rhs, apply), site.column);
    }

    /// @brief Evaluates a power element-wise.
    /// @param[in] power  the operation.
    /// @param[in] site   the node's position.
    /// @return the result, the base's error, or an overflow error.
    NodeResult evaluate(const Power & power, const NodeSite & site) const
    {
        auto base = scalarOrVector(power.base);
        if (!base.has_value())
        {
            return std::unexpected{ std::move(base.error()) };
        }
        const auto raise = [&](double value)
        {
            return std::pow(value, power.exponent);
        };
        return finite(map(*base, raise), site.column);
    }

    /// @brief Evaluates a function call.
    /// @param[in] call  the call.
    /// @param[in] site  the node's position and result size.
    /// @return the result, or an argument's error, or a domain error such as sqrt() of a negative value.
    NodeResult evaluate(const Call & call, const NodeSite & site) const
    {
        const std::optional<Function> function = functionNamed(call.function);
        GFC_ASSERT(function.has_value()); // the checker rejected unknown functions
        switch (*function)                // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class
        {
        case Function::IF:
            return evaluateIf(call, site.result_size);
        case Function::POSITIONS:
            return positions(site.result_size);
        case Function::ABS:
        case Function::SQRT:
        case Function::SUM:
        case Function::MIN:
        case Function::MAX:
        case Function::AVG:
            break;
        }
        if (isReduction(*function))
        {
            return evaluateReduction(*function, call, site);
        }
        const NodeResult & argument = _results.at(call.arguments.front());
        if (!argument.has_value())
        {
            return argument;
        }
        if (*function == Function::ABS)
        {
            return map(std::get<Value>(*argument), absolute);
        }
        return squareRoot(std::get<Value>(*argument), site.column);
    }

    /// @brief Evaluates sum, min, max and avg. One argument is reduced; two arguments of min and max are
    /// compared element by element.
    /// @param[in] function  SUM, MIN, MAX or AVG.
    /// @param[in] call      the call, with one or two arguments.
    /// @param[in] site      the node's position and result size.
    /// @return the result, or an argument's error, or that no pin is connected.
    /// @pre `isReduction(function)`
    [[nodiscard]] NodeResult evaluateReduction(Function function, const Call & call, const NodeSite & site) const
        GFC_PRE(isReduction(function))
    {
        const bool single_argument = call.arguments.size() == 1;
        std::vector<Value> items;
        for (const NodeIndex index : call.arguments)
        {
            const NodeResult & argument = _results.at(index);
            if (!argument.has_value())
            {
                return argument;
            }
            items.append_range(single_argument ? reductionItems(*argument) : comparedItems(*argument));
        }
        return reduce(function, items, site);
    }

    /// @brief Computes the magnitude of an element.
    /// @param[in] value  the element.
    /// @return |@p value|.
    [[nodiscard]] static double absolute(double value) noexcept
    {
        return std::abs(value);
    }

    /// @brief Numbers the elements of an index set: 1, 2, …, n. The argument of positions() names the set
    /// and has no value itself.
    /// @param[in] size  the number of elements n.
    /// @return the positions.
    [[nodiscard]] static NodeResult positions(std::size_t size)
    {
        const auto to_number = [](std::size_t position)
        {
            return static_cast<double>(position);
        };
        constexpr std::size_t FIRST_POSITION = 1;
        const std::size_t past_last = size + 1;
        auto numbered =
            std::views::iota(FIRST_POSITION, past_last) | std::views::transform(to_number) | std::ranges::to<std::vector<double>>();
        return Value{ std::move(numbered) };
    }

    /// @brief Takes the square root element-wise.
    /// @param[in] operand  the value.
    /// @param[in] column   where to report an error.
    /// @return the roots, or an error if an element is negative.
    [[nodiscard]] static NodeResult squareRoot(const Value & operand, std::size_t column)
    {
        const auto is_negative = [](double value)
        {
            return value < 0.0;
        };
        if (std::ranges::any_of(operand.elements, is_negative))
        {
            return fail(column, "sqrt() of a negative value");
        }
        const auto root = [](double value)
        {
            return std::sqrt(value);
        };
        return map(operand, root);
    }

    /// @brief Chooses element-wise between two values; only the branches actually chosen must be valid.
    /// @param[in] call  the `if` call with condition, value if true and value if false.
    /// @param[in] size  the number of elements of the result.
    /// @return the chosen elements, or the error of the condition or of a chosen branch.
    [[nodiscard]] NodeResult evaluateIf(const Call & call, std::size_t size) const
    {
        auto condition = scalarOrVector(call.arguments.at(IF_CONDITION));
        if (!condition.has_value())
        {
            return std::unexpected{ std::move(condition.error()) };
        }
        // Each branch is evaluated at most once, and only if an element chooses it.
        std::optional<Value> when_true;
        std::optional<Value> when_false;
        Value result;
        for (std::size_t element = 0; element < size; ++element)
        {
            const bool chosen = isTrue(elementAt(*condition, element));
            std::optional<Value> & branch = chosen ? when_true : when_false;
            if (!branch.has_value())
            {
                const std::size_t argument = chosen ? IF_THEN : IF_ELSE;
                auto value = scalarOrVector(call.arguments.at(argument));
                if (!value.has_value())
                {
                    return std::unexpected{ std::move(value.error()) };
                }
                branch = std::move(*value);
            }
            result.elements.push_back(elementAt(*branch, element));
        }
        return result;
    }

    /// @brief Collects the values of the connected pins of a group.
    /// @param[in] group  the pin group.
    /// @return the values, without the unconnected pins.
    [[nodiscard]] static std::vector<Value> connectedPins(const GroupValue & group)
    {
        const auto is_connected = [](const std::optional<Value> & pin)
        {
            return pin.has_value();
        };
        std::vector<Value> pins;
        for (const std::optional<Value> & pin : group | std::views::filter(is_connected))
        {
            pins.push_back(*pin);
        }
        return pins;
    }

    /// @brief Collects what one of two arguments of min or max adds to the comparison: the connected pins of
    /// a group, or the value as a whole.
    /// @param[in] argument  the pin group or the value.
    /// @return the items.
    [[nodiscard]] static std::vector<Value> comparedItems(const NodeValue & argument)
    {
        if (const auto group = core::alternative<GroupValue>(argument))
        {
            return connectedPins(*group);
        }
        return { std::get<Value>(argument) };
    }

    /// @brief Collects the items a reduction runs over: the connected pins of a group, or the elements of a
    /// vector as scalars.
    /// @param[in] argument  the pin group or the vector.
    /// @return the items.
    [[nodiscard]] static std::vector<Value> reductionItems(const NodeValue & argument)
    {
        if (const auto group = core::alternative<GroupValue>(argument))
        {
            return connectedPins(*group);
        }
        std::vector<Value> items;
        for (const double element : std::get<Value>(argument).elements)
        {
            items.push_back(Value{ { element } });
        }
        return items;
    }

    /// @brief Computes sum, min, max or avg over several items, element by element.
    /// @param[in] function  SUM, MIN, MAX or AVG.
    /// @param[in] items     the items, e.g. the values of the connected pins.
    /// @param[in] site      the node's position and result size (a scalar result is repeated to this size).
    /// @return the result, or an error if min, max or avg get no items.
    /// @pre `isReduction(function)`
    [[nodiscard]] static NodeResult reduce(Function function, const std::vector<Value> & items, const NodeSite & site)
        GFC_PRE(isReduction(function))
    {
        if (items.empty())
        {
            if (function == Function::SUM)
            {
                return Value{ std::vector<double>(site.result_size, 0.0) };
            }
            return fail(site.column, std::format("{}() of no connected pins", nameOf(function)));
        }
        const auto fold = [function](double accumulated, double next)
        {
            return accumulate(function, accumulated, next);
        };
        const auto combine = [&fold](const Value & accumulated, const Value & item)
        {
            return broadcast(accumulated, item, fold);
        };
        // `items` is not empty, so the fold has a result.
        Value result = *std::ranges::fold_left_first(items, combine);
        if (function == Function::AVG)
        {
            // mean = sum of the n items / n
            const auto count = static_cast<double>(items.size());
            const auto divide_by_count = [count](double value)
            {
                return value / count;
            };
            result = map(result, divide_by_count);
        }
        if (result.elements.size() < site.result_size)
        {
            // max(outlets[*].P, 0 W) without a connected pin: the scalar stands for every element.
            result = Value{ std::vector<double>(site.result_size, result.elements.front()) };
        }
        return finite(std::move(result), site.column);
    }

    /// @brief Rejects results that overflowed.
    /// @param[in] value        the result.
    /// @param[in] node_column  where to report the error.
    /// @return @p value, or an error if an element is infinite or NaN.
    [[nodiscard]] static NodeResult finite(Value value, std::size_t node_column)
    {
        if (!std::ranges::all_of(value.elements,
                                 [](double element)
                                 {
                                     return std::isfinite(element);
                                 }))
        {
            return fail(node_column, "result is out of range");
        }
        return value;
    }

    std::vector<NodeResult> _results; ///< The result or error of every node evaluated so far.
};

} // namespace gfc::expr::detail

export namespace gfc::expr {

/// @brief Evaluates a checked formula.
/// @param[in] expression   the formula.
/// @param[in] environment  the values of all symbols it refers to.
/// @return the value (one element per index of the result type), or the first error that reached the
///         result: division by zero, overflow, unconnected pins, missing values.
[[nodiscard]] std::expected<Value, FormulaError> evaluate(const CheckedExpression & expression, const Environment & environment)
{
    return detail::Evaluator{}.run(expression, environment);
}

} // namespace gfc::expr
