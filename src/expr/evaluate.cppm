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

/// A binary operation on single elements. A plain function type rather than a template, so all
/// operators share one implementation of broadcast().
using ElementOperation = double (*)(double, double);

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
    for (std::size_t index = 0; index < size; ++index)
    {
        const double left = lhs.elements.at(lhs.elements.size() == 1 ? 0 : index);
        const double right = rhs.elements.at(rhs.elements.size() == 1 ? 0 : index);
        result.elements.push_back(operation(left, right));
    }
    return result;
}

/// @brief Applies a function to every element of a value.
/// @param[in] operand    the value.
/// @param[in] operation  the function applied to each element.
/// @return the value of the results, as large as @p operand.
[[nodiscard]] Value map(const Value & operand, const std::function<double(double)> & operation)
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

        switch (binary.op) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
        {
        case BinaryOperator::OR:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(isTrue(left) || isTrue(right));
                             });
        case BinaryOperator::AND:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(isTrue(left) && isTrue(right));
                             });
        case BinaryOperator::LESS:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(std::isless(left, right));
                             });
        case BinaryOperator::LESS_EQUAL:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(std::islessequal(left, right));
                             });
        case BinaryOperator::GREATER:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(std::isgreater(left, right));
                             });
        case BinaryOperator::GREATER_EQUAL:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(std::isgreaterequal(left, right));
                             });
        case BinaryOperator::EQUAL:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(!std::islessgreater(left, right));
                             });
        case BinaryOperator::NOT_EQUAL:
            return broadcast(*lhs,
                             *rhs,
                             [](double left, double right)
                             {
                                 return truth(std::islessgreater(left, right));
                             });
        case BinaryOperator::ADD:
            return finite(broadcast(*lhs,
                                    *rhs,
                                    [](double left, double right)
                                    {
                                        return left + right;
                                    }),
                          site.column);
        case BinaryOperator::SUBTRACT:
            return finite(broadcast(*lhs,
                                    *rhs,
                                    [](double left, double right)
                                    {
                                        return left - right;
                                    }),
                          site.column);
        case BinaryOperator::MULTIPLY:
            return finite(broadcast(*lhs,
                                    *rhs,
                                    [](double left, double right)
                                    {
                                        return left * right;
                                    }),
                          site.column);
        case BinaryOperator::DIVIDE:
            if (std::ranges::any_of(rhs->elements,
                                    [](double value)
                                    {
                                        return !std::islessgreater(value, 0.0);
                                    }))
            {
                return fail(site.column, "division by zero");
            }
            return finite(broadcast(*lhs,
                                    *rhs,
                                    [](double left, double right)
                                    {
                                        return left / right;
                                    }),
                          site.column);
        }
        std::unreachable();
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
        return finite(map(*base,
                          [&](double value)
                          {
                              return std::pow(value, power.exponent);
                          }),
                      site.column);
    }

    /// @brief Evaluates a function call.
    /// @param[in] call  the call.
    /// @param[in] site  the node's position and result size.
    /// @return the result, or an argument's error, or a domain error such as sqrt() of a negative value.
    NodeResult evaluate(const Call & call, const NodeSite & site) const
    {
        if (call.function == "if")
        {
            return evaluateIf(call, site.result_size);
        }
        if (call.function == "positions")
        {
            // 1, 2, …, n over the index set; the argument names the set and has no value itself.
            auto positions = std::views::iota(std::size_t{ 1 }, site.result_size + 1)
                             | std::views::transform(
                                 [](std::size_t position)
                                 {
                                     return static_cast<double>(position);
                                 })
                             | std::ranges::to<std::vector<double>>();
            return Value{ std::move(positions) };
        }

        const NodeResult & argument = _results.at(call.arguments.at(0));
        if (!argument.has_value())
        {
            return argument;
        }
        if (call.function == "abs")
        {
            return map(std::get<Value>(*argument),
                       [](double value)
                       {
                           return std::abs(value);
                       });
        }
        if (call.function == "sqrt")
        {
            const auto & operand = std::get<Value>(*argument);
            if (std::ranges::any_of(operand.elements,
                                    [](double value)
                                    {
                                        return value < 0.0;
                                    }))
            {
                return fail(site.column, "sqrt() of a negative value");
            }
            return map(operand,
                       [](double value)
                       {
                           return std::sqrt(value);
                       });
        }
        return reduce(call.function, *argument, site);
    }

    /// @brief Chooses element-wise between two values; only the branches actually chosen must be valid.
    /// @param[in] call  the `if` call with condition, value if true and value if false.
    /// @param[in] size  the number of elements of the result.
    /// @return the chosen elements, or the error of the condition or of a chosen branch.
    [[nodiscard]] NodeResult evaluateIf(const Call & call, std::size_t size) const
    {
        auto condition = scalarOrVector(call.arguments.at(0));
        if (!condition.has_value())
        {
            return std::unexpected{ std::move(condition.error()) };
        }
        const auto chosen = [&](std::size_t element)
        {
            return isTrue(condition->elements.at(condition->elements.size() == 1 ? 0 : element));
        };
        std::optional<Value> when_true;
        std::optional<Value> when_false;
        Value result;
        for (std::size_t element = 0; element < size; ++element)
        {
            std::optional<Value> & branch = chosen(element) ? when_true : when_false;
            if (!branch.has_value())
            {
                auto value = scalarOrVector(call.arguments.at(chosen(element) ? 1 : 2));
                if (!value.has_value())
                {
                    return std::unexpected{ std::move(value.error()) };
                }
                branch = std::move(*value);
            }
            result.elements.push_back(branch->elements.at(branch->elements.size() == 1 ? 0 : element));
        }
        return result;
    }

    /// @brief Computes sum, min, max or avg over the pins of a group (element-wise) or over the elements of a vector.
    /// @param[in] function  "sum", "min", "max" or "avg".
    /// @param[in] argument  the pin group or the vector.
    /// @param[in] site      the node's position and result size (an empty sum has this many zeros).
    /// @return the result, or an error if min, max or avg get no connected pins.
    [[nodiscard]] static NodeResult reduce(std::string_view function, const NodeValue & argument, const NodeSite & site)
    {
        std::vector<Value> items;
        if (const auto group = core::alternative<GroupValue>(argument))
        {
            for (const std::optional<Value> & pin : *group)
            {
                if (pin.has_value())
                {
                    items.push_back(*pin);
                }
            }
        }
        else
        {
            for (const double element : std::get<Value>(argument).elements)
            {
                items.push_back(Value{ { element } });
            }
        }

        if (items.empty())
        {
            if (function == "sum")
            {
                return Value{ std::vector<double>(site.result_size, 0.0) };
            }
            return fail(site.column, std::format("{}() of no connected pins", function));
        }

        Value result = items.front();
        for (const Value & item : items | std::views::drop(1))
        {
            if (function == "min")
            {
                result = broadcast(result,
                                   item,
                                   [](double left, double right)
                                   {
                                       return std::min(left, right);
                                   });
            }
            else if (function == "max")
            {
                result = broadcast(result,
                                   item,
                                   [](double left, double right)
                                   {
                                       return std::max(left, right);
                                   });
            }
            else
            {
                result = broadcast(result,
                                   item,
                                   [](double left, double right)
                                   {
                                       return left + right;
                                   });
            }
        }
        if (function == "avg")
        {
            const auto count = static_cast<double>(items.size());
            result = map(result,
                         [count](double value)
                         {
                             return value / count;
                         });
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
