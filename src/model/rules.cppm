/// @file
/// @brief Reading checks: what the checks of a library and the checks of a flow have in common.
export module gfc.model:rules;

import std;
import gfc.core;
import gfc.expr;
import gfc.units;
import :definitions;
import :reader;

namespace gfc::model::detail {

/// The severities a check may have; written as core::toString names them.
inline constexpr std::array CHECK_SEVERITIES{ core::Severity::INFO, core::Severity::WARNING, core::Severity::ERROR };

/// A check as it is written, with its formulas still as text.
struct WrittenCheck
{
    std::string condition;     ///< The condition.
    core::Severity severity{}; ///< The severity; DEFAULT_CHECK_SEVERITY if none is written.
    std::string message;       ///< The message with formulas in braces.
};

/// @brief Reads the severity of a check.
/// @param[in,out] reader  the check object; receives the error.
/// @param[in] text        the written severity, if any.
/// @return the severity (DEFAULT_CHECK_SEVERITY if none is written), or std::nullopt if it is unknown.
[[nodiscard]] std::optional<core::Severity> checkSeverity(ObjectReader & reader, const std::optional<std::string> & text)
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

/// @brief Reads the members of a check without looking into its formulas.
/// @param[in,out] reader  the check object; receives errors.
/// @return the check, or std::nullopt if a member is missing or invalid.
[[nodiscard]] std::optional<WrittenCheck> readCheck(ObjectReader & reader)
{
    auto condition = reader.string("condition", Presence::REQUIRED);
    const auto severity_text = reader.string("severity", Presence::OPTIONAL);
    auto message = reader.string("message", Presence::REQUIRED);
    reader.finish();
    if (!condition.has_value() || !message.has_value())
    {
        return std::nullopt;
    }
    const auto severity = checkSeverity(reader, severity_text);
    if (!severity.has_value())
    {
        return std::nullopt;
    }
    return WrittenCheck{ .condition = std::move(*condition), .severity = *severity, .message = std::move(*message) };
}

/// Compiles a formula with the names that are visible where it is written.
using FormulaCompiler = std::function_ref<std::expected<expr::CheckedExpression, expr::FormulaError>(std::string_view)>;

/// @brief Compiles the condition of a check, which must be a scalar boolean.
/// @param[in] text      the condition.
/// @param[in] compile   compiles the formula.
/// @param[in] registry  the known kinds, for the error message.
/// @return the checked condition, or its first error.
[[nodiscard]] std::expected<expr::CheckedExpression, expr::FormulaError>
    compileCondition(std::string_view text, FormulaCompiler compile, const units::Registry & registry)
{
    auto condition = compile(text);
    if (condition.has_value() && condition->type() != expr::booleanType())
    {
        constexpr std::size_t WHOLE_FORMULA = 1;
        return std::unexpected{
            expr::FormulaError{
                .message = std::format("a condition must be a scalar boolean, got {}", expr::describe(condition->type(), registry)),
                .column = WHOLE_FORMULA,
            },
        };
    }
    return condition;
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

/// @brief Finds the brace that closes a formula embedded in a message.
/// @param[in] text   the message text.
/// @param[in] brace  the position of a single (not doubled) brace in @p text.
/// @return the position of the closing '}', or an error if @p brace is a '}' or no '}' follows.
[[nodiscard]] std::expected<std::size_t, expr::FormulaError> closingBrace(std::string_view text, std::size_t brace)
{
    // Columns are counted from 1.
    const std::size_t column = brace + 1;
    if (text.at(brace) == '}')
    {
        return std::unexpected{ expr::FormulaError{ .message = "unmatched '}' (write '}}' for a literal brace)", .column = column } };
    }
    const std::size_t close = text.find('}', brace);
    if (close == std::string_view::npos)
    {
        return std::unexpected{ expr::FormulaError{ .message = "unmatched '{' (write '{{' for a literal brace)", .column = column } };
    }
    return close;
}

/// @brief Splits "text {formula} text" into parts; "{{" and "}}" stand for literal braces.
/// @param[in] text     the message of a check or the caption of a link type.
/// @param[in] compile  compiles the embedded formulas.
/// @return the text and formula parts, or the first error: the braces do not match or a formula is invalid. The
///         column of an invalid formula is counted from its own start.
[[nodiscard]] std::expected<std::vector<MessagePart>, expr::FormulaError> compileMessage(std::string_view text, FormulaCompiler compile)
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
        const auto close = closingBrace(text, brace);
        if (!close.has_value())
        {
            return std::unexpected{ close.error() };
        }
        // The formula is the text between the braces.
        auto formula = compile(text.substr(brace + 1, *close - brace - 1));
        if (!formula.has_value())
        {
            return std::unexpected{ std::move(formula.error()) };
        }
        message.addFormula(std::move(*formula));
        position = *close + 1;
    }
    return std::move(message).parts();
}

} // namespace gfc::model::detail
