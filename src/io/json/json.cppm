module;

#include <nlohmann/json.hpp>

export module gfc.io.json;

import std;
import gfc.core;
import gfc.data;

namespace gfc::io::json::detail {

/// @brief Thrown by the parser callback when the document nests too deeply; caught in `Json::parse`.
struct TooDeep : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

/// @brief Thrown by the parser callback when an object contains a key twice; caught in `Json::parse`.
struct DuplicateKey : std::runtime_error
{
    /// @brief Describes the key.
    /// @param[in] key       the key.
    /// @param[in] location  the member that repeats it.
    DuplicateKey(std::string_view key, core::Location location) :
        std::runtime_error{ std::format("member '{}' appears twice", key) },
        member{ std::move(location) }
    {}

    core::Location member; ///< The member that repeats the key.
};

/// Finds keys that appear twice in an object while a document is parsed. The parsed document cannot tell: it
/// keeps only one of the members.
class DuplicateKeyCheck
{
public:
    /// @brief Follows the parser into, through and out of objects and arrays.
    /// @param[in] event   what was parsed.
    /// @param[in] parsed  the key, if @p event is one.
    /// @param[in] root    the location of the document, for the error.
    /// @throws DuplicateKey if the key appeared in the same object before.
    void follow(nlohmann::ordered_json::parse_event_t event, const nlohmann::ordered_json & parsed, const core::Location & root)
    {
        switch (event) // GCOVR_EXCL_BR_LINE: exhaustive switch over nlohmann's parse events
        {
        case nlohmann::ordered_json::parse_event_t::object_start:
        case nlohmann::ordered_json::parse_event_t::array_start:
            countElement();
            _levels.emplace_back();
            break;
        case nlohmann::ordered_json::parse_event_t::object_end:
        case nlohmann::ordered_json::parse_event_t::array_end:
            _levels.pop_back();
            break;
        case nlohmann::ordered_json::parse_event_t::value:
            countElement();
            break;
        case nlohmann::ordered_json::parse_event_t::key:
            enterMember(parsed.get<std::string>(), root);
            break;
        }
    }

private:
    /// An object or array that is being parsed.
    struct Level
    {
        std::set<std::string> keys; ///< The keys of an object so far; empty for an array.
        std::string key;            ///< The current key of an object.
        std::size_t elements{};     ///< Number of values so far.
    };

    /// @brief Counts a value of the innermost object or array.
    void countElement()
    {
        if (!_levels.empty())
        {
            ++_levels.back().elements;
        }
    }

    /// @brief Records a key of the innermost object.
    /// @param[in] key   the key.
    /// @param[in] root  the location of the document, for the error.
    /// @throws DuplicateKey if the object has the key already.
    void enterMember(std::string key, const core::Location & root)
    {
        Level & object = _levels.back();
        object.key = std::move(key);
        if (!object.keys.insert(object.key).second)
        {
            throw DuplicateKey{ object.key, location(root) };
        }
    }

    /// @brief The location of the member or element that is being parsed.
    /// @param[in] root  the location of the document.
    /// @return the location below @p root.
    [[nodiscard]] core::Location location(const core::Location & root) const
    {
        core::Location here = root;
        for (const Level & level : _levels)
        {
            here = level.keys.empty() ? here.child(level.elements - 1) : here.child(level.key);
        }
        return here;
    }

    std::vector<Level> _levels; ///< The open objects and arrays, outermost first.
};

/// @brief Converts a parsed nlohmann document into a GFC document tree.
/// @param[in] json  the parsed document, at most MAX_DEPTH levels deep.
/// @return the equivalent document tree.
// NOLINTNEXTLINE(misc-no-recursion): recursion depth is bounded by MAX_DEPTH, enforced while parsing
[[nodiscard]] data::Value toValue(const nlohmann::ordered_json & json)
{
    switch (json.type()) // GCOVR_EXCL_BR_LINE: exhaustive switch over nlohmann's value types
    {
    case nlohmann::ordered_json::value_t::null:
    case nlohmann::ordered_json::value_t::discarded:
        return {};
    case nlohmann::ordered_json::value_t::boolean:
        return { json.get<bool>() };
    case nlohmann::ordered_json::value_t::number_integer:
    case nlohmann::ordered_json::value_t::number_unsigned:
    case nlohmann::ordered_json::value_t::number_float:
        return { json.get<double>() };
    case nlohmann::ordered_json::value_t::string:
        return { json.get<std::string>() };
    case nlohmann::ordered_json::value_t::binary: // GCOVR_EXCL_LINE: the text parser never produces binary values
        return {};                                // GCOVR_EXCL_LINE
    case nlohmann::ordered_json::value_t::array:
        {
            data::Array array;
            array.reserve(json.size());
            for (const nlohmann::ordered_json & element : json)
            {
                array.push_back(toValue(element));
            }
            return { std::move(array) };
        }
    case nlohmann::ordered_json::value_t::object:
        {
            data::Object object;
            object.reserve(json.size());
            for (const auto & [key, element] : json.items())
            {
                object.push_back({ .key = key, .value = toValue(element) });
            }
            return { std::move(object) };
        }
    }
    std::unreachable();
}

/// Converts the alternatives of a document tree into nlohmann values: one overload per alternative of
/// data::Value::content, called through std::visit.
struct ToJson
{
    /// @brief Converts a whole document tree by visiting its alternative.
    /// @param[in] value  the document tree.
    /// @return the equivalent nlohmann document; object members keep their order.
    // NOLINTNEXTLINE(misc-no-recursion): recursion depth is bounded by the depth of the parsed or built tree
    [[nodiscard]] nlohmann::ordered_json convert(const data::Value & value) const
    {
        return std::visit(*this, value.content);
    }

    /// @brief Converts null.
    /// @return the JSON null.
    [[nodiscard]] nlohmann::ordered_json operator()(data::Null /*null*/) const
    {
        // NOLINTNEXTLINE(modernize-return-braced-init-list): braces would build an array holding null
        return nlohmann::ordered_json(nlohmann::ordered_json::value_t::null);
    }

    /// @brief Converts a boolean.
    /// @param[in] value  the boolean.
    /// @return the JSON boolean.
    [[nodiscard]] nlohmann::ordered_json operator()(bool value) const
    {
        return value;
    }

    /// @brief Converts a number; integral values are written without a fraction, so "count": 6 stays 6.
    /// @param[in] value  the number.
    /// @return a JSON integer if @p value is integral and exactly representable, otherwise a JSON float.
    [[nodiscard]] nlohmann::ordered_json operator()(double value) const
    {
        // A double holds every integer up to 2^53 exactly; beyond that the conversion could change the value.
        constexpr double MAX_EXACT = 9007199254740992.0; // 2^53
        const bool integral = std::isfinite(value) && !std::islessgreater(std::trunc(value), value);
        if (integral && std::abs(value) <= MAX_EXACT)
        {
            return static_cast<std::int64_t>(value);
        }
        return value;
    }

    /// @brief Converts a string.
    /// @param[in] text  the string.
    /// @return the JSON string.
    [[nodiscard]] nlohmann::ordered_json operator()(const std::string & text) const
    {
        return text;
    }

    /// @brief Converts an array element by element.
    /// @param[in] elements  the array.
    /// @return the JSON array.
    // NOLINTNEXTLINE(misc-no-recursion): recursion depth is bounded by the depth of the parsed or built tree
    [[nodiscard]] nlohmann::ordered_json operator()(const data::Array & elements) const
    {
        nlohmann::ordered_json array = nlohmann::ordered_json::array();
        for (const data::Value & element : elements)
        {
            array.push_back(convert(element));
        }
        return array;
    }

    /// @brief Converts an object member by member, keeping their order.
    /// @param[in] members  the object.
    /// @return the JSON object.
    // NOLINTNEXTLINE(misc-no-recursion): recursion depth is bounded by the depth of the parsed or built tree
    [[nodiscard]] nlohmann::ordered_json operator()(const data::Object & members) const
    {
        nlohmann::ordered_json object = nlohmann::ordered_json::object();
        for (const data::Member & member : members)
        {
            object.emplace(member.key, convert(member.value));
        }
        return object;
    }
};

/// @brief Converts a GFC document tree into an nlohmann document for writing.
/// @param[in] value  the document tree.
/// @return the equivalent nlohmann document; object members keep their order.
[[nodiscard]] nlohmann::ordered_json toJson(const data::Value & value)
{
    const ToJson converter;
    return converter.convert(value);
}

} // namespace gfc::io::json::detail

export namespace gfc::io::json {

/// Maximum nesting depth of arrays and objects; deeper documents are rejected (no stack exhaustion).
inline constexpr std::size_t MAX_DEPTH = 128;

/// JSON implementation of `data::FormatImplementation`, based on nlohmann/json (DEP-003).
class Json
{
public:
    /// @brief Names the format.
    /// @return "JSON".
    [[nodiscard]] static std::string_view name() noexcept
    {
        return "JSON";
    }

    /// @brief Lists the file extensions of JSON files.
    /// @return {".json"}.
    [[nodiscard]] static std::vector<std::string> extensions()
    {
        return { ".json" };
    }

    /// @brief Parses JSON text (RFC 8259, no comments). An object must not contain a key twice (JSN-004).
    /// @param[in] text    the document.
    /// @param[in] source  name used in diagnostics.
    /// @return the document tree, or a diagnostic with the byte offset of the syntax error or the location of
    ///         the repeated key.
    [[nodiscard]] static std::expected<data::Value, core::Diagnostic> parse(std::string_view text, std::string_view source)
    {
        const core::Location document{ .source = std::string{ source }, .pointer = {}, .column = std::nullopt };
        detail::DuplicateKeyCheck duplicate_keys;
        const auto check = [&](int depth, nlohmann::ordered_json::parse_event_t event, const nlohmann::ordered_json & parsed)
        {
            if (std::cmp_greater_equal(depth, MAX_DEPTH))
            {
                throw detail::TooDeep{ "nesting too deep" };
            }
            duplicate_keys.follow(event, parsed, document);
            return true;
        };

        try
        {
            const auto parsed = nlohmann::ordered_json::parse(text, check);
            return detail::toValue(parsed);
        }
        catch (const nlohmann::ordered_json::exception & exception)
        {
            return std::unexpected{ core::error(document, exception.what()) };
        }
        catch (const detail::DuplicateKey & exception)
        {
            return std::unexpected{ core::error(exception.member, exception.what()) };
        }
        catch (const detail::TooDeep &)
        {
            std::string message = std::format("document nests deeper than {} levels", MAX_DEPTH);
            return std::unexpected{ core::error(document, std::move(message)) };
        }
    }

    /// @brief Writes a document as JSON indented by INDENT_WIDTH spaces. Invalid UTF-8 is replaced, never thrown.
    /// @param[in] value  the document tree.
    /// @return the JSON text, ending with a newline.
    [[nodiscard]] static std::string write(const data::Value & value)
    {
        constexpr int INDENT_WIDTH = 2;
        constexpr char INDENT_CHARACTER = ' ';
        constexpr bool ESCAPE_NON_ASCII = false; // files are UTF-8, so non-ASCII text is written as it is
        constexpr auto INVALID_UTF8 = nlohmann::ordered_json::error_handler_t::replace;
        const nlohmann::ordered_json document = detail::toJson(value);
        return document.dump(INDENT_WIDTH, INDENT_CHARACTER, ESCAPE_NON_ASCII, INVALID_UTF8) + "\n";
    }
};

static_assert(data::FormatImplementation<Json>);

/// @brief Creates the JSON format for a `data::FormatSet`.
/// @return the JSON format as a `data::Format` value.
[[nodiscard]] data::Format format()
{
    return data::Format{ Json{} };
}

} // namespace gfc::io::json
