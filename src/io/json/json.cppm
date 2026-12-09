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

/// @brief Converts a GFC document tree into an nlohmann document for writing.
/// @param[in] value  the document tree.
/// @return the equivalent nlohmann document; object members keep their order.
// NOLINTNEXTLINE(misc-no-recursion): recursion depth is bounded by the depth of the parsed or built tree
[[nodiscard]] nlohmann::ordered_json toJson(const data::Value & value)
{
    return std::visit(
        [](const auto & content) -> nlohmann::ordered_json
        {
            using T = std::remove_cvref_t<decltype(content)>;
            if constexpr (std::is_same_v<T, data::Null>)
            {
                // NOLINTNEXTLINE(modernize-return-braced-init-list): braces would build an array holding null
                return nlohmann::ordered_json(nlohmann::ordered_json::value_t::null);
            }
            else if constexpr (std::is_same_v<T, double>)
            {
                // Integral values are written without fraction, so "count": 6 stays 6.
                constexpr double MAX_EXACT = 9007199254740992.0; // 2^53
                const bool integral = std::isfinite(content) && !std::islessgreater(std::trunc(content), content);
                if (integral && std::abs(content) <= MAX_EXACT)
                {
                    return static_cast<std::int64_t>(content);
                }
                return content;
            }
            else if constexpr (std::is_same_v<T, data::Array>)
            {
                nlohmann::ordered_json array = nlohmann::ordered_json::array();
                for (const data::Value & element : content)
                {
                    array.push_back(toJson(element));
                }
                return array;
            }
            else if constexpr (std::is_same_v<T, data::Object>)
            {
                nlohmann::ordered_json object = nlohmann::ordered_json::object();
                for (const data::Member & member : content)
                {
                    object.emplace(member.key, toJson(member.value));
                }
                return object;
            }
            else
            {
                return content;
            }
        },
        value.content);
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

    /// @brief Parses JSON text (RFC 8259, no comments).
    /// @param[in] text    the document.
    /// @param[in] source  name used in diagnostics.
    /// @return the document tree, or a diagnostic with the byte offset of the syntax error.
    [[nodiscard]] static std::expected<data::Value, core::Diagnostic> parse(std::string_view text, std::string_view source)
    {
        const auto limit_depth = [](int depth, nlohmann::ordered_json::parse_event_t /*event*/, nlohmann::ordered_json & /*parsed*/)
        {
            if (std::cmp_greater_equal(depth, MAX_DEPTH))
            {
                throw detail::TooDeep{ "nesting too deep" };
            }
            return true;
        };

        try
        {
            return detail::toValue(nlohmann::ordered_json::parse(text, limit_depth));
        }
        catch (const nlohmann::ordered_json::exception & exception)
        {
            return std::unexpected{ core::error({ .source = std::string{ source }, .pointer = {}, .column = std::nullopt },
                                                exception.what()) };
        }
        catch (const detail::TooDeep &)
        {
            return std::unexpected{ core::error({ .source = std::string{ source }, .pointer = {}, .column = std::nullopt },
                                                std::format("document nests deeper than {} levels", MAX_DEPTH)) };
        }
    }

    /// @brief Writes a document as JSON indented by 2 spaces. Invalid UTF-8 is replaced, never thrown.
    /// @param[in] value  the document tree.
    /// @return the JSON text, ending with a newline.
    [[nodiscard]] static std::string write(const data::Value & value)
    {
        return detail::toJson(value).dump(2, ' ', false, nlohmann::ordered_json::error_handler_t::replace) + "\n";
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
