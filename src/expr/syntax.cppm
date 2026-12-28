export module gfc.expr:syntax;

import std;
import gfc.core;
import gfc.units;

export namespace gfc::expr {

/// Binary operators, from lowest to highest precedence group.
enum class BinaryOperator : std::uint8_t
{
    OR,
    AND,
    LESS,
    LESS_EQUAL,
    GREATER,
    GREATER_EQUAL,
    EQUAL,
    NOT_EQUAL,
    ADD,
    SUBTRACT,
    MULTIPLY,
    DIVIDE,
};

/// Unary operators.
enum class UnaryOperator : std::uint8_t
{
    NEGATE,
    NOT,
};

/// Index of a node in `Syntax::nodes`.
using NodeIndex = std::uint32_t;

/// A number with an optional unit, e.g. `2 kW` or `0.95`.
struct Literal
{
    units::Quantity value; ///< The value; a single unit symbol gives it the unit's kind.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Literal &) const = default;
};

/// Which pins of a pin group a reference selects: `[*]` (all) or `[n]` (one).
struct PinSelector
{
    std::optional<std::size_t> index; ///< Selected pin, or empty for all pins.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const PinSelector &) const = default;
};

/// A name: `P_phase`, `supply.P`, `outlets[*].P` or `outlets[2].P`. In the checks of a flow, the name of a node
/// comes first: `main.P` or `sound.supply.P`.
struct Reference
{
    std::string name;                 ///< Parameter, value or pin name; in the checks of a flow, the node id.
    std::optional<PinSelector> pin;   ///< Pin selector, for pin groups.
    std::optional<std::string> field; ///< Field of the pin; of a node: a parameter, a value or "pin.field".

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Reference &) const = default;
};

/// Element access by index label, e.g. `P[L1]`.
struct Element
{
    NodeIndex operand{}; ///< The indexed expression.
    std::string label;   ///< Label of the index set, e.g. "L1".

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Element &) const = default;
};

/// A unary operation.
struct Unary
{
    UnaryOperator op{};  ///< The operator.
    NodeIndex operand{}; ///< The operand.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Unary &) const = default;
};

/// A binary operation.
struct Binary
{
    BinaryOperator op{}; ///< The operator.
    NodeIndex lhs{};     ///< Left operand.
    NodeIndex rhs{};     ///< Right operand.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Binary &) const = default;
};

/// An integer power, e.g. `I^2`.
struct Power
{
    NodeIndex base{}; ///< The base.
    int exponent{};   ///< The integer exponent.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Power &) const = default;
};

/// A function call, e.g. `sum(outlets[*].P)`.
struct Call
{
    std::string function;             ///< Function name.
    std::vector<NodeIndex> arguments; ///< Arguments.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Call &) const = default;
};

/// One node of the syntax tree.
struct Node
{
    std::variant<Literal, Reference, Element, Unary, Binary, Power, Call> content; ///< What the node is.
    std::size_t column{};                                                          ///< 1-based column in the formula.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Node &) const = default;
};

/// A parsed formula: a syntax tree stored as a flat array (a regular, copyable value type).
/// Children always have smaller indices than their parent.
struct Syntax
{
    std::vector<Node> nodes; ///< All nodes.
    NodeIndex root{};        ///< The root node.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const Syntax &) const = default;
};

/// A formula that could not be parsed, checked or evaluated.
struct FormulaError
{
    std::string message;  ///< What is wrong.
    std::size_t column{}; ///< 1-based column.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const FormulaError &) const = default;
};

/// Longest formula accepted, in bytes.
inline constexpr std::size_t MAX_FORMULA_LENGTH = 4096;

/// Deepest nesting of sub-expressions accepted (keeps the recursive parser and evaluator bounded).
inline constexpr std::size_t MAX_NESTING = 64;

/// @brief Builds the key under which a reference is looked up in a scope.
/// @param[in] reference  the reference.
/// @return the scope key of a reference: "P_phase", "supply.P", or "outlets[*].P" for any pin of a group.
[[nodiscard]] std::string keyOf(const Reference & reference)
{
    if (!reference.field.has_value())
    {
        return reference.name;
    }
    if (reference.pin.has_value())
    {
        return std::format("{}[*].{}", reference.name, *reference.field);
    }
    return std::format("{}.{}", reference.name, *reference.field);
}

} // namespace gfc::expr

namespace gfc::expr::detail {

/// @brief Kinds of tokens of the formula language.
enum class TokenType : std::uint8_t
{
    NUMBER,     ///< A number such as "2.5" or "1e3".
    IDENTIFIER, ///< A name, keyword or unit symbol such as "P", "and" or "kW".
    SYMBOL,     ///< An operator or punctuation such as "<=" or "(".
    END,        ///< The end of the formula.
};

/// @brief A token of a formula.
struct Token
{
    TokenType type{};     ///< What kind of token this is.
    std::string text;     ///< The characters of the token.
    std::size_t column{}; ///< 1-based column of the first character.
};

/// @brief Creates a formula error result.
/// @param[in] message  what is wrong.
/// @param[in] column   1-based column of the problem.
/// @return the error, ready to be returned as an unexpected result.
[[nodiscard]] std::unexpected<FormulaError> formulaError(std::string message, std::size_t column)
{
    return std::unexpected{ FormulaError{ .message = std::move(message), .column = column } };
}

/// Words that are operators, so they cannot name a value or a function.
inline constexpr std::array<std::string_view, 3> KEYWORDS{ "and", "or", "not" };

/// The percent sign: a unit symbol on its own, never part of a name.
inline constexpr std::string_view PERCENT = "%";

/// @brief First byte value outside ASCII; bytes from here on belong to UTF-8 sequences.
inline constexpr unsigned char FIRST_NON_ASCII = 0x80U;

/// @brief Tells whether a character may start a name.
/// @param[in] character  the character.
/// @return true for letters, '_', '%' and bytes of UTF-8 sequences.
[[nodiscard]] constexpr bool isIdentifierStart(char character) noexcept
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_' || character == '%'
           || static_cast<unsigned char>(character) >= FIRST_NON_ASCII;
}

/// @brief Tells whether a character is a decimal digit.
/// @param[in] character  the character.
/// @return true for '0' to '9'.
[[nodiscard]] constexpr bool isDigit(char character) noexcept
{
    return character >= '0' && character <= '9';
}

/// @brief Tells whether a character may continue a name.
/// @param[in] character  the character.
/// @return true for name start characters except '%', and for digits.
[[nodiscard]] constexpr bool isIdentifierPart(char character) noexcept
{
    return (isIdentifierStart(character) && character != '%') || isDigit(character);
}

/// @brief Tells whether a character separates tokens.
/// @param[in] character  the character.
/// @return true for space, tab, carriage return and line feed.
[[nodiscard]] constexpr bool isWhitespace(char character) noexcept
{
    return character == ' ' || character == '\t' || character == '\n' || character == '\r';
}

/// @brief Measures the number at the start of a text: digits and dots, then an optional exponent.
/// @param[in] rest  the remaining formula text, starting with a digit or a dot.
/// @return the number of characters of the number token.
[[nodiscard]] std::size_t numberLength(std::string_view rest)
{
    std::size_t length = core::prefixLength(rest,
                                            [](char character)
                                            {
                                                return isDigit(character) || character == '.';
                                            });
    const std::string_view after = rest.substr(length);
    if (after.starts_with('e') || after.starts_with('E'))
    {
        const std::string_view exponent = after.substr(1);
        const std::size_t sign_length = exponent.starts_with('+') || exponent.starts_with('-') ? 1 : 0;
        const std::size_t digit_count = core::prefixLength(exponent.substr(sign_length), isDigit);
        if (digit_count > 0)
        {
            length += 1 + sign_length + digit_count;
        }
    }
    return length;
}

/// @brief The type and length of a token.
struct TokenShape
{
    TokenType type{};     ///< What kind of token it is.
    std::size_t length{}; ///< Number of characters.
};

/// @brief Recognises the token at the start of a text.
/// @param[in] rest  the remaining formula text, not empty and not starting with whitespace.
/// @return the type and length of the token, or std::nullopt if no token starts with this character.
[[nodiscard]] std::optional<TokenShape> shapeOf(std::string_view rest)
{
    static constexpr std::array<std::string_view, 6> TWO_CHAR_SYMBOLS{ "<=", ">=", "==", "!=", "&&", "||" };
    static constexpr std::string_view ONE_CHAR_SYMBOLS{ "+-*/^()[],.<>" };
    constexpr std::size_t SINGLE = 1;
    constexpr std::size_t PAIR = 2;

    const char character = rest.front();
    const bool starts_fraction = character == '.' && rest.size() > 1 && isDigit(rest.at(1)); // ".5"
    if (isDigit(character) || starts_fraction)
    {
        return TokenShape{ .type = TokenType::NUMBER, .length = numberLength(rest) };
    }
    if (rest.starts_with(PERCENT))
    {
        return TokenShape{ .type = TokenType::IDENTIFIER, .length = PERCENT.size() };
    }
    if (isIdentifierStart(character))
    {
        return TokenShape{ .type = TokenType::IDENTIFIER, .length = core::prefixLength(rest, isIdentifierPart) };
    }
    if (std::ranges::contains(TWO_CHAR_SYMBOLS, rest.substr(0, PAIR)))
    {
        return TokenShape{ .type = TokenType::SYMBOL, .length = PAIR };
    }
    if (ONE_CHAR_SYMBOLS.contains(character))
    {
        return TokenShape{ .type = TokenType::SYMBOL, .length = SINGLE };
    }
    return std::nullopt;
}

/// @brief Splits a formula into tokens.
/// @param[in] text  the formula.
/// @return the tokens, ending with an END token, or the first invalid character.
[[nodiscard]] std::expected<std::vector<Token>, FormulaError> tokenize(std::string_view text)
{
    std::vector<Token> tokens;
    std::size_t position = 0;
    while (position < text.size())
    {
        const std::string_view rest = text.substr(position);
        const std::size_t column = position + 1;
        if (isWhitespace(rest.front()))
        {
            ++position;
            continue;
        }
        const std::optional<TokenShape> shape = shapeOf(rest);
        if (!shape.has_value())
        {
            return formulaError(std::format("unexpected character '{}'", rest.front()), column);
        }
        std::string token_text{ rest.substr(0, shape->length) };
        tokens.push_back({ .type = shape->type, .text = std::move(token_text), .column = column });
        position += shape->length;
    }
    const std::size_t end_column = text.size() + 1;
    tokens.push_back({ .type = TokenType::END, .text = {}, .column = end_column });
    return tokens;
}

/// @brief Recursive-descent parser.
///
/// `depth` counts real nesting (parentheses, call arguments, unary operators) and is bounded by
/// MAX_NESTING. The parser owns its tokens and a copy of the registry (value semantics); it only
/// runs while libraries load.
class Parser
{
public:
    /// @brief Prepares parsing a token sequence.
    /// @param[in] tokens    the tokens, ending with an END token.
    /// @param[in] registry  the known units, for unit literals such as "2 kW".
    Parser(std::vector<Token> tokens, units::Registry registry) :
        _tokens{ std::move(tokens) },
        _registry{ std::move(registry) }
    {}

    /// @brief Parses all tokens.
    /// @return the syntax tree, or the first syntax error.
    [[nodiscard]] std::expected<Syntax, FormulaError> parse()
    {
        auto root = parseOr(0);
        if (!root.has_value())
        {
            return std::unexpected{ std::move(root.error()) };
        }
        if (peek().type != TokenType::END)
        {
            return unexpected(peek());
        }
        return Syntax{ .nodes = std::move(_nodes), .root = *root };
    }

private:
    /// @brief The index of the parsed node, or the first syntax error.
    using Result = std::expected<NodeIndex, FormulaError>;

    /// @brief How an operator is written and which operator it is.
    using OperatorEntry = std::pair<std::string_view, BinaryOperator>;

    /// @brief Looks at the current token without consuming it.
    /// @return the current token.
    [[nodiscard]] const Token & peek() const
    {
        return _tokens.at(_position);
    }

    /// @brief Consumes the current token; the END token is never consumed.
    /// @return the consumed token.
    const Token & advance()
    {
        const Token & token = _tokens.at(_position);
        if (token.type != TokenType::END)
        {
            ++_position;
        }
        return token;
    }

    /// @brief Tells whether the current token is a given symbol.
    /// @param[in] symbol  the symbol, e.g. "(".
    /// @return true if the current token is @p symbol.
    [[nodiscard]] bool isSymbol(std::string_view symbol) const
    {
        return peek().type == TokenType::SYMBOL && peek().text == symbol;
    }

    /// @brief Tells whether the current token is a given keyword.
    /// @param[in] keyword  the keyword, e.g. "not".
    /// @return true if the current token is @p keyword.
    [[nodiscard]] bool isKeyword(std::string_view keyword) const
    {
        return peek().type == TokenType::IDENTIFIER && peek().text == keyword;
    }

    /// @brief Builds the error for a token that does not fit the grammar.
    /// @param[in] token  the token.
    /// @return the error, located at @p token.
    [[nodiscard]] static std::unexpected<FormulaError> unexpected(const Token & token)
    {
        if (token.type == TokenType::END)
        {
            return formulaError("unexpected end of formula", token.column);
        }
        return formulaError(std::format("unexpected '{}'", token.text), token.column);
    }

    /// @brief Consumes a required symbol.
    /// @param[in] symbol  the symbol, e.g. ")".
    /// @return nothing, or an error if the current token is not @p symbol.
    [[nodiscard]] std::expected<void, FormulaError> expect(std::string_view symbol)
    {
        if (!isSymbol(symbol))
        {
            return unexpected(peek());
        }
        advance();
        return {};
    }

    /// @brief Appends a node; its children were appended before, so they have smaller indices.
    /// @param[in] node  the node.
    /// @return the index of the node.
    NodeIndex add(Node node)
    {
        _nodes.push_back(std::move(node));
        return static_cast<NodeIndex>(_nodes.size() - 1);
    }

    /// @brief Enforces the nesting limit.
    /// @param[in] depth  the current nesting depth.
    /// @param[in] at     the token where nesting starts, for the error location.
    /// @return nothing, or an error if @p depth exceeds MAX_NESTING.
    [[nodiscard]] static std::expected<void, FormulaError> checkDepth(std::size_t depth, const Token & at)
    {
        if (depth > MAX_NESTING)
        {
            return formulaError(std::format("formula nests deeper than {} levels", MAX_NESTING), at.column);
        }
        return {};
    }

    /// @brief Parses a left-associative chain of binary operators, e.g. "a + b - c".
    /// @tparam Next  a member function of Parser that parses the next-higher precedence level.
    /// @param[in] depth      the current nesting depth.
    /// @param[in] next       parses an operand (the next-higher precedence level).
    /// @param[in] operators  the operator texts of this level and their operators.
    /// @return the index of the root node of the chain, or the first syntax error.
    template<typename Next>
        requires std::is_invocable_r_v<Result, Next, Parser &, std::size_t>
    [[nodiscard]] Result parseLeftAssociative(std::size_t depth, Next next, std::span<const OperatorEntry> operators)
    {
        const auto is_current_operator = [&](const OperatorEntry & entry)
        {
            const bool spelled = peek().type == TokenType::SYMBOL || peek().type == TokenType::IDENTIFIER;
            return spelled && peek().text == entry.first;
        };
        auto lhs = std::invoke(next, *this, depth);
        while (lhs.has_value())
        {
            const auto found = core::findFirstIf(operators, is_current_operator);
            if (!found.has_value())
            {
                break;
            }
            const std::size_t column = advance().column;
            auto rhs = std::invoke(next, *this, depth);
            if (!rhs.has_value())
            {
                return rhs;
            }
            lhs = add({
                .content = Binary{ .op = found->second, .lhs = *lhs, .rhs = *rhs },
                .column = column,
            });
        }
        return lhs;
    }

    /// @brief Parses `a or b`, the lowest precedence level.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseOr(std::size_t depth)
    {
        if (auto ok = checkDepth(depth, peek()); !ok)
        {
            return std::unexpected{ std::move(ok.error()) };
        }
        static constexpr std::array<OperatorEntry, 2> OPERATORS{
            { { "or", BinaryOperator::OR }, { "||", BinaryOperator::OR } },
        };
        return parseLeftAssociative(depth, &Parser::parseAnd, OPERATORS);
    }

    /// @brief Parses `a and b`.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseAnd(std::size_t depth)
    {
        static constexpr std::array<OperatorEntry, 2> OPERATORS{
            { { "and", BinaryOperator::AND }, { "&&", BinaryOperator::AND } },
        };
        return parseLeftAssociative(depth, &Parser::parseNot, OPERATORS);
    }

    /// @brief Parses `not a`.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    // NOLINTNEXTLINE(misc-no-recursion): recursion depth is bounded by MAX_NESTING (checkDepth)
    [[nodiscard]] Result parseNot(std::size_t depth)
    {
        if (auto ok = checkDepth(depth, peek()); !ok)
        {
            return std::unexpected{ std::move(ok.error()) };
        }
        if (isKeyword("not"))
        {
            const std::size_t column = advance().column;
            auto operand = parseNot(depth + 1);
            if (!operand.has_value())
            {
                return operand;
            }
            return add({
                .content = Unary{ .op = UnaryOperator::NOT, .operand = *operand },
                .column = column,
            });
        }
        return parseComparison(depth);
    }

    /// @brief Parses a comparison such as `a <= b` (not chainable).
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseComparison(std::size_t depth)
    {
        static constexpr std::array<OperatorEntry, 6> OPERATORS{
            {
                { "<", BinaryOperator::LESS },
                { "<=", BinaryOperator::LESS_EQUAL },
                { ">", BinaryOperator::GREATER },
                { ">=", BinaryOperator::GREATER_EQUAL },
                { "==", BinaryOperator::EQUAL },
                { "!=", BinaryOperator::NOT_EQUAL },
            },
        };
        auto lhs = parseAdditive(depth);
        if (!lhs.has_value() || peek().type != TokenType::SYMBOL)
        {
            return lhs;
        }
        const core::OptionalRef<OperatorEntry> found = core::findFirst(OPERATORS, peek().text, &OperatorEntry::first);
        if (!found.has_value())
        {
            return lhs;
        }
        const std::size_t column = advance().column;
        auto rhs = parseAdditive(depth);
        if (!rhs.has_value())
        {
            return rhs;
        }
        return add({
            .content = Binary{ .op = found->second, .lhs = *lhs, .rhs = *rhs },
            .column = column,
        });
    }

    /// @brief Parses `a + b` and `a - b`.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseAdditive(std::size_t depth)
    {
        static constexpr std::array<OperatorEntry, 2> OPERATORS{
            { { "+", BinaryOperator::ADD }, { "-", BinaryOperator::SUBTRACT } },
        };
        return parseLeftAssociative(depth, &Parser::parseMultiplicative, OPERATORS);
    }

    /// @brief Parses `a * b` and `a / b`.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseMultiplicative(std::size_t depth)
    {
        static constexpr std::array<OperatorEntry, 2> OPERATORS{
            { { "*", BinaryOperator::MULTIPLY }, { "/", BinaryOperator::DIVIDE } },
        };
        return parseLeftAssociative(depth, &Parser::parseUnary, OPERATORS);
    }

    /// @brief Parses a unary minus or plus.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    // NOLINTNEXTLINE(misc-no-recursion): recursion depth is bounded by MAX_NESTING (checkDepth)
    [[nodiscard]] Result parseUnary(std::size_t depth)
    {
        if (auto ok = checkDepth(depth, peek()); !ok)
        {
            return std::unexpected{ std::move(ok.error()) };
        }
        if (isSymbol("-"))
        {
            const std::size_t column = advance().column;
            auto operand = parseUnary(depth + 1);
            if (!operand.has_value())
            {
                return operand;
            }
            return add({
                .content = Unary{ .op = UnaryOperator::NEGATE, .operand = *operand },
                .column = column,
            });
        }
        return parsePower(depth);
    }

    /// @brief Parses `a ^ n` with an integer exponent n.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parsePower(std::size_t depth)
    {
        auto base = parsePostfix(depth);
        if (!base.has_value() || !isSymbol("^"))
        {
            return base;
        }
        const std::size_t column = advance().column;
        const bool negative = isSymbol("-");
        if (negative)
        {
            advance();
        }
        const Token & token = peek();
        const std::optional<int> exponent = token.type == TokenType::NUMBER ? core::parseWholeNumber<int>(token.text) : std::nullopt;
        if (!exponent.has_value())
        {
            return formulaError("integer exponent expected", token.column);
        }
        advance();
        return add({
            .content = Power{ .base = *base, .exponent = negative ? -*exponent : *exponent },
            .column = column,
        });
    }

    /// @brief Parses element accesses such as `P[L1]`.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parsePostfix(std::size_t depth)
    {
        auto operand = parsePrimary(depth);
        while (operand.has_value() && isSymbol("["))
        {
            const std::size_t column = advance().column;
            if (peek().type != TokenType::IDENTIFIER)
            {
                return formulaError("index label expected", peek().column);
            }
            const std::string label{ advance().text };
            if (auto ok = expect("]"); !ok)
            {
                return std::unexpected{ std::move(ok.error()) };
            }
            operand = add({
                .content = Element{ .operand = *operand, .label = label },
                .column = column,
            });
        }
        return operand;
    }

    /// @brief Parses a literal, a reference, a call or a parenthesized formula.
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parsePrimary(std::size_t depth)
    {
        if (auto ok = checkDepth(depth, peek()); !ok)
        {
            return std::unexpected{ std::move(ok.error()) };
        }
        const Token & token = peek();
        if (token.type == TokenType::NUMBER)
        {
            return parseLiteral();
        }
        if (isSymbol("("))
        {
            advance();
            auto inner = parseOr(depth + 1);
            if (!inner.has_value())
            {
                return inner;
            }
            if (auto ok = expect(")"); !ok)
            {
                return std::unexpected{ std::move(ok.error()) };
            }
            return inner;
        }
        const bool names_something = token.text != PERCENT && !std::ranges::contains(KEYWORDS, token.text);
        if (token.type == TokenType::IDENTIFIER && names_something)
        {
            advance();
            if (isSymbol("("))
            {
                return parseCall(token, depth);
            }
            return parseReference(token);
        }
        return unexpected(token);
    }

    /// @brief Parses a number with an optional unit symbol, e.g. "2 kW".
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseLiteral()
    {
        const Token & number_token = advance();
        // from_chars reports overflow as an error, and number tokens never spell "inf" or "nan".
        const std::optional<double> parsed = core::parseWholeNumber<double>(number_token.text);
        if (!parsed.has_value())
        {
            return formulaError(std::format("invalid number '{}'", number_token.text), number_token.column);
        }
        const double number = *parsed;
        units::Quantity value{ .value = number, .dimension = {}, .kind = std::nullopt };
        if (peek().type == TokenType::IDENTIFIER)
        {
            if (const auto unit = _registry.findUnit(peek().text))
            {
                advance();
                value = { .value = number * unit->factor, .dimension = _registry.kind(unit->kind).dimension, .kind = unit->kind };
                if (!std::isfinite(value.value))
                {
                    return formulaError("value out of range", number_token.column);
                }
            }
        }
        return add({ .content = Literal{ value }, .column = number_token.column });
    }

    /// @brief Parses the argument list of a function call.
    /// @param[in] name   the function name token (already consumed).
    /// @param[in] depth  the current nesting depth.
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseCall(const Token & name, std::size_t depth)
    {
        advance(); // (
        Call call{ .function = std::string{ name.text }, .arguments = {} };
        if (!isSymbol(")"))
        {
            while (true)
            {
                auto argument = parseOr(depth + 1);
                if (!argument.has_value())
                {
                    return argument;
                }
                call.arguments.push_back(*argument);
                if (!isSymbol(","))
                {
                    break;
                }
                advance();
            }
        }
        if (auto ok = expect(")"); !ok)
        {
            return std::unexpected{ std::move(ok.error()) };
        }
        return add({ .content = std::move(call), .column = name.column });
    }

    /// @brief Parses a reference such as `P`, `supply.P`, `in[*].P`, `in[2].P` or `sound.supply.P`.
    /// @param[in] name  the name token (already consumed).
    /// @return the index of the parsed node, or the first syntax error.
    [[nodiscard]] Result parseReference(const Token & name)
    {
        Reference reference{ .name = std::string{ name.text }, .pin = std::nullopt, .field = std::nullopt };
        if (startsPinSelector())
        {
            auto selector = parsePinSelector();
            if (!selector.has_value())
            {
                return std::unexpected{ std::move(selector.error()) };
            }
            reference.pin = *selector;
        }
        if (isSymbol("."))
        {
            auto field = parseField();
            if (!field.has_value())
            {
                return std::unexpected{ std::move(field.error()) };
            }
            reference.field = std::move(*field);
        }
        const bool names_output = isSymbol(".") && !reference.pin.has_value(); // "node.pin.field"
        if (names_output)
        {
            auto field = parseField();
            if (!field.has_value())
            {
                return std::unexpected{ std::move(field.error()) };
            }
            reference.field = std::format("{}.{}", *reference.field, *field);
        }
        return add({ .content = std::move(reference), .column = name.column });
    }

    /// @brief Parses the `.field` of a reference.
    /// @return the name after the dot, or the syntax error if none follows.
    [[nodiscard]] std::expected<std::string, FormulaError> parseField()
    {
        advance(); // .
        if (peek().type != TokenType::IDENTIFIER)
        {
            return formulaError("field name expected", peek().column);
        }
        return advance().text;
    }

    /// @brief Tells whether a pin selector `[*]` or `[n]` follows; `[label]` is an element access handled by
    /// parsePostfix.
    /// @return true if the current token is "[" followed by a number or "*".
    [[nodiscard]] bool startsPinSelector() const
    {
        if (!isSymbol("["))
        {
            return false;
        }
        const Token & inside = _tokens.at(_position + 1); // the END token always follows "[", so this is valid
        return inside.type == TokenType::NUMBER || (inside.type == TokenType::SYMBOL && inside.text == "*");
    }

    /// @brief Parses a pin selector `[*]` or `[n]`, which must be followed by `.field`.
    /// @return the selector, or the first syntax error.
    [[nodiscard]] std::expected<PinSelector, FormulaError> parsePinSelector()
    {
        advance(); // [
        const Token & inside = advance();
        PinSelector selector;
        if (inside.type == TokenType::NUMBER)
        {
            const std::optional<std::size_t> index = core::parseWholeNumber<std::size_t>(inside.text);
            if (!index.has_value())
            {
                return formulaError("pin index expected", inside.column);
            }
            selector.index = index;
        }
        if (auto ok = expect("]"); !ok)
        {
            return std::unexpected{ std::move(ok.error()) };
        }
        if (!isSymbol("."))
        {
            return formulaError("'.field' expected after pin selector", peek().column);
        }
        return selector;
    }

    /// @brief The tokens of the formula.
    std::vector<Token> _tokens;
    /// The known units, for unit literals.
    units::Registry _registry;
    /// Index of the current token.
    std::size_t _position{};
    /// The parsed nodes, children before parents.
    std::vector<Node> _nodes;
};

} // namespace gfc::expr::detail

export namespace gfc::expr {

/// @brief Parses a formula. Numbers directly followed by a unit symbol of @p registry are unit literals.
/// @param[in] text      the formula, at most MAX_FORMULA_LENGTH bytes.
/// @param[in] registry  the known units.
/// @return the syntax tree, or the first syntax error.
[[nodiscard]] std::expected<Syntax, FormulaError> parse(std::string_view text, const units::Registry & registry)
{
    if (text.size() > MAX_FORMULA_LENGTH)
    {
        constexpr std::size_t WHOLE_FORMULA = 1;
        return detail::formulaError(std::format("formula longer than {} characters", MAX_FORMULA_LENGTH), WHOLE_FORMULA);
    }
    auto tokens = detail::tokenize(text);
    if (!tokens.has_value())
    {
        return std::unexpected{ std::move(tokens.error()) };
    }
    return detail::Parser{ std::move(*tokens), registry }.parse();
}

/// @brief Tells whether a character can be part of a name in a formula.
/// @param[in] character  the character.
/// @return true for letters, digits, '_' and bytes of UTF-8 sequences.
[[nodiscard]] constexpr bool isNamePart(char character) noexcept
{
    return detail::isIdentifierPart(character);
}

/// @brief Tells whether a formula can refer to something by a text, e.g. by the id of a node.
/// @param[in] text  the text.
/// @return true if @p text consists of name characters, starts with no digit and is not an operator like "and".
[[nodiscard]] constexpr bool isName(std::string_view text) noexcept
{
    return !text.empty() && !detail::isDigit(text.front()) && std::ranges::all_of(text, isNamePart)
           && !std::ranges::contains(detail::KEYWORDS, text);
}

} // namespace gfc::expr
