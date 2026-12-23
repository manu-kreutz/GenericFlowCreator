module;

#include <nlohmann/json.hpp>

export module gfc.io.json;

import std;
import gfc.core;
import gfc.data;

namespace gfc::io::json::detail {

/// Maximum nesting depth of arrays and objects; deeper documents are rejected (no stack exhaustion).
inline constexpr std::size_t DEPTH_LIMIT = 128;

/// Builds the document tree while nlohmann's parser reads a text (its SAX interface, whose member names it
/// prescribes). The detour over an `ordered_json` document would be slow for large objects, because that
/// searches all earlier members for every new one, and it would hide keys that appear twice (JSN-004).
///
/// Every event returns whether parsing goes on; the first problem ends it.
class TreeBuilder
{
public:
    using Integer = nlohmann::ordered_json::number_integer_t;   ///< A negative integer.
    using Unsigned = nlohmann::ordered_json::number_unsigned_t; ///< A positive integer.
    using Text = nlohmann::ordered_json::string_t;              ///< A string; the parser gives it away.
    using Binary = nlohmann::ordered_json::binary_t;            ///< Binary data, which JSON text does not have.

    /// @brief Prepares building.
    /// @param[in] document  the location of the document, for diagnostics.
    explicit TreeBuilder(core::Location document) :
        _document(std::move(document))
    {}

    /// @brief Finishes building.
    /// @return the document tree, or the first problem.
    [[nodiscard]] std::expected<data::Value, core::Diagnostic> finish() &&
    {
        if (_problem.has_value())
        {
            return std::unexpected{ std::move(*_problem) };
        }
        return std::move(_root);
    }

    /// @brief Adds null.
    /// @return true.
    bool null()
    {
        add({});
        return true;
    }

    /// @brief Adds a boolean.
    /// @param[in] value  the boolean.
    /// @return true.
    bool boolean(bool value)
    {
        add({ value });
        return true;
    }

    /// @brief Adds a negative integer.
    /// @param[in] value  the number.
    /// @return true.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool number_integer(Integer value)
    {
        add({ static_cast<double>(value) });
        return true;
    }

    /// @brief Adds a positive integer.
    /// @param[in] value  the number.
    /// @return true.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool number_unsigned(Unsigned value)
    {
        add({ static_cast<double>(value) });
        return true;
    }

    /// @brief Adds a number with a fraction or an exponent.
    /// @param[in] value  the number.
    /// @return true.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool number_float(double value, const Text & /*written*/)
    {
        add({ value });
        return true;
    }

    /// @brief Adds a string.
    /// @param[in] value  the string; moved from.
    /// @return true.
    bool string(Text & value)
    {
        add({ std::move(value) });
        return true;
    }

    /// @brief Never called: JSON text has no binary data.
    /// @return false.
    static bool binary(Binary & /*value*/) // GCOVR_EXCL_LINE
    {
        return false; // GCOVR_EXCL_LINE
    }

    /// @brief Starts an object.
    /// @return true unless it nests too deeply.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool start_object(std::size_t /*size*/)
    {
        return open({ data::Object{} });
    }

    /// @brief Starts a member of the innermost object.
    /// @param[in] name  the key; moved from.
    /// @return true unless the object has the key already.
    bool key(Text & name)
    {
        Level & object = _levels.back();
        object.key = std::move(name);
        if (!object.keys.insert(object.key).second)
        {
            _problem = core::error(location(), std::format("member '{}' appears twice", object.key));
            return false;
        }
        return true;
    }

    /// @brief Ends the innermost object.
    /// @return true.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool end_object()
    {
        close();
        return true;
    }

    /// @brief Starts an array.
    /// @return true unless it nests too deeply.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool start_array(std::size_t /*size*/)
    {
        return open({ data::Array{} });
    }

    /// @brief Ends the innermost array.
    /// @return true.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool end_array()
    {
        close();
        return true;
    }

    /// @brief Records a syntax error.
    /// @param[in] error  the error with its position in the text.
    /// @return false.
    // NOLINTNEXTLINE(readability-identifier-naming): the name nlohmann's parser calls
    bool parse_error(std::size_t /*position*/, const std::string & /*token*/, const nlohmann::ordered_json::exception & error)
    {
        _problem = core::error(_document, error.what());
        return false;
    }

private:
    /// An object or array that is not complete yet.
    struct Level
    {
        data::Value value;          ///< The object or array so far.
        std::string key;            ///< The current key of an object.
        std::set<std::string> keys; ///< All keys of an object so far.
    };

    /// @brief Adds a complete value to the innermost object or array, or makes it the document.
    /// @param[in] value  the value.
    void add(data::Value value)
    {
        if (_levels.empty())
        {
            _root = std::move(value);
            return;
        }
        Level & level = _levels.back();
        if (auto * const array = std::get_if<data::Array>(&level.value.content); array != nullptr)
        {
            array->push_back(std::move(value));
            return;
        }
        std::get<data::Object>(level.value.content).push_back({ .key = std::move(level.key), .value = std::move(value) });
    }

    /// @brief Starts an object or array.
    /// @param[in] value  the empty object or array.
    /// @return true unless it nests too deeply.
    bool open(data::Value value)
    {
        if (_levels.size() >= DEPTH_LIMIT)
        {
            _problem = core::error(_document, std::format("document nests deeper than {} levels", DEPTH_LIMIT));
            return false;
        }
        Level level;
        level.value = std::move(value);
        _levels.push_back(std::move(level));
        return true;
    }

    /// @brief Ends the innermost object or array and adds it to the one around it.
    void close()
    {
        data::Value value = std::move(_levels.back().value);
        _levels.pop_back();
        add(std::move(value));
    }

    /// @brief The location of the member that is being parsed.
    /// @return the location below the document.
    [[nodiscard]] core::Location location() const
    {
        core::Location here = _document;
        for (const Level & level : _levels)
        {
            const auto array = level.value.asArray();
            here = array.has_value() ? here.child(array->size()) : here.child(level.key);
        }
        return here;
    }

    core::Location _document;                 ///< The location of the document.
    data::Value _root;                        ///< The document, once it is complete.
    std::vector<Level> _levels;               ///< The open objects and arrays, outermost first.
    std::optional<core::Diagnostic> _problem; ///< What ended parsing.
};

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
        // An ordered_json object is a vector of members. Appending to it directly avoids the search for the
        // key that its own `emplace` runs for every member: the keys of a document tree are unique.
        auto & appended = object.get_ref<nlohmann::ordered_json::object_t &>();
        appended.reserve(members.size());
        for (const data::Member & member : members)
        {
            appended.emplace_back(member.key, convert(member.value));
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
inline constexpr std::size_t MAX_DEPTH = detail::DEPTH_LIMIT;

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
        detail::TreeBuilder builder{ { .source = std::string{ source }, .pointer = {}, .column = std::nullopt } };
        std::ignore = nlohmann::ordered_json::sax_parse(text, &builder); // the builder keeps the problem, if any
        return std::move(builder).finish();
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
