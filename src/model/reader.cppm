/// @file
/// @brief Reading format-neutral document trees with collected, located diagnostics.
export module gfc.model:reader;

import std;
import gfc.core;
import gfc.data;

namespace gfc::model::detail {

/// @brief The diagnostics of one decoding run, shared by all readers of that run.
using SharedDiagnostics = std::shared_ptr<core::Diagnostics>;

/// @brief Whether a member must be present (LNG-016).
enum class Presence : std::uint8_t
{
    OPTIONAL, ///< A missing member is fine.
    REQUIRED, ///< A missing member is an error.
};

/// @brief Reads the members of an object while collecting diagnostics.
///
/// Unknown members are reported by `finish`, so typos in definition files do not go unnoticed.
/// The reader borrows the object's members through a span: it must not outlive the document.
class ObjectReader
{
public:
    /// @brief Starts reading a value that should be an object; reports an error if it is not.
    /// @param[in] value        the value to read.
    /// @param[in] location     where the value is, for diagnostics.
    /// @param[in] diagnostics  receives all errors.
    ObjectReader(const data::Value & value, core::Location location, SharedDiagnostics diagnostics) :
        _location{ std::move(location) },
        _diagnostics{ std::move(diagnostics) }
    {
        if (const auto object = value.asObject())
        {
            _members = *object;
            _valid = true;
        }
        else
        {
            report(_location, std::format("expected an object, got {}", data::typeName(value)));
        }
    }

    /// @brief Tells whether the value is an object.
    /// @return true if the value is an object.
    [[nodiscard]] bool valid() const noexcept
    {
        return _valid;
    }

    /// @brief Gives the location of the object.
    /// @return the location of the object.
    [[nodiscard]] const core::Location & location() const noexcept
    {
        return _location;
    }

    /// @brief Starts reading a nested object; errors go to the same diagnostics.
    /// @param[in] value     the nested value, e.g. an element of an array member.
    /// @param[in] location  where the nested value is.
    /// @return a reader for @p value.
    [[nodiscard]] ObjectReader child(const data::Value & value, core::Location location) const
    {
        return ObjectReader{ value, std::move(location), _diagnostics };
    }

    /// @brief Gives access to the diagnostics of the decoding run.
    /// @return the diagnostics, for reading plain values with stringValue().
    [[nodiscard]] core::Diagnostics & diagnostics() const noexcept
    {
        return *_diagnostics;
    }

    /// @brief Gives the location of a member.
    /// @param[in] key  the member name.
    /// @return the location of member @p key.
    [[nodiscard]] core::Location at(std::string_view key) const
    {
        return _location.child(key);
    }

    /// @brief Reads an optional member and marks it as known.
    /// @param[in] key  the member name.
    /// @return the member value, or std::nullopt if it is absent.
    [[nodiscard]] core::OptionalRef<data::Value> optional(std::string_view key)
    {
        _known.emplace_back(key);
        return core::findFirst(_members, key, &data::Member::key)
            .transform(
                [](const data::Member & member) -> const data::Value &
                {
                    return member.value;
                });
    }

    /// @brief Reads a required member and marks it as known; reports an error if it is missing.
    /// @param[in] key  the member name.
    /// @return the member value, or std::nullopt if it is missing.
    [[nodiscard]] core::OptionalRef<data::Value> required(std::string_view key)
    {
        const auto value = optional(key);
        if (!value.has_value() && _valid)
        {
            report(_location, std::format("missing member '{}'", key));
        }
        return value;
    }

    /// @brief Reads a string member; reports an error if it has another type.
    /// @param[in] key          the member name.
    /// @param[in] presence  whether a missing member is an error.
    /// @return the text, or std::nullopt if the member is absent or not a string.
    [[nodiscard]] std::optional<std::string> string(std::string_view key, Presence presence)
    {
        return typed<std::string>(key, presence, "a string")
            .transform(
                [](const std::string & text)
                {
                    return text;
                });
    }

    /// @brief Reads an array member; reports an error if it has another type.
    /// @param[in] key          the member name.
    /// @param[in] presence  whether a missing member is an error.
    /// @return the elements, or std::nullopt if the member is absent or not an array.
    [[nodiscard]] core::OptionalRef<data::Array> array(std::string_view key, Presence presence)
    {
        return typed<data::Array>(key, presence, "an array");
    }

    /// @brief Reads an object member; reports an error if it has another type.
    /// @param[in] key          the member name.
    /// @param[in] presence  whether a missing member is an error.
    /// @return the members, or std::nullopt if the member is absent or not an object.
    [[nodiscard]] core::OptionalRef<data::Object> object(std::string_view key, Presence presence)
    {
        return typed<data::Object>(key, presence, "an object");
    }

    /// @brief Reports every member that was never asked for.
    void finish()
    {
        for (const data::Member & member : _members
                                               | std::views::filter(
                                                   [&](const data::Member & candidate)
                                                   {
                                                       return !std::ranges::contains(_known, candidate.key);
                                                   }))
        {
            report(at(member.key), std::format("unknown member '{}'", member.key));
        }
    }

    /// @brief Reports an error.
    /// @param[in] location  where the error is.
    /// @param[in] message   what is wrong.
    void report(core::Location location, std::string message)
    {
        _diagnostics->push_back(core::error(std::move(location), std::move(message)));
    }

private:
    /// @brief Reads a member of a given type.
    /// @tparam T  the expected alternative of data::Value.
    /// @param[in] key       the member name.
    /// @param[in] presence  whether a missing member is an error.
    /// @param[in] expected  the expected type for the error message, e.g. "a string".
    /// @return the content, or std::nullopt if the member is absent or of another type.
    template<typename T>
        requires core::HasAlternative<decltype(data::Value::content), T>
    [[nodiscard]] core::OptionalRef<T> typed(std::string_view key, Presence presence, std::string_view expected)
    {
        const auto value = presence == Presence::REQUIRED ? required(key) : optional(key);
        if (!value.has_value())
        {
            return std::nullopt;
        }
        const auto content = core::alternative<T>(value->content);
        if (!content.has_value())
        {
            report(at(key), std::format("expected {}, got {}", expected, data::typeName(*value)));
        }
        return content;
    }

    /// The members of the object (empty if the value is no object); a view into the document, which outlives
    /// the reader (D-18), so subtrees are never copied.
    std::span<const data::Member> _members;
    bool _valid{ false };            ///< Whether the value is an object.
    core::Location _location;        ///< Where the object is.
    SharedDiagnostics _diagnostics;  ///< Receives all errors of the decoding run.
    std::vector<std::string> _known; ///< Names of all members asked for so far.
};

/// @brief Reads the optional `$schema` member of a document: the address of a JSON schema, which editors use to
/// help with writing the file. GFC itself does not use it (DOC-005).
/// @param[in,out] root  the document object; receives the error if the member is not a string.
/// @return the address, or an empty text if there is none.
[[nodiscard]] std::string schemaAddress(ObjectReader & root)
{
    return root.string("$schema", Presence::OPTIONAL).value_or("");
}

/// @brief Reads the "version" member of an object; reports an error if it is no semantic version (JSN-091).
/// @param[in,out] reader  the object; receives the error.
/// @param[in] presence    whether a missing member is an error.
/// @return the version as written, or std::nullopt if it is absent or invalid.
[[nodiscard]] std::optional<std::string> readVersion(ObjectReader & reader, Presence presence)
{
    auto text = reader.string("version", presence);
    const auto version = text.and_then(core::parseVersion);
    if (text.has_value() && !version.has_value())
    {
        reader.report(reader.at("version"), std::format("expected a version MAJOR.MINOR.PATCH such as 1.2.0, got '{}'", *text));
        return std::nullopt;
    }
    return text;
}

/// @brief Reads a string from a plain value; reports an error if it is not a string.
/// @param[in] value        the value.
/// @param[in] location     where the value is, for diagnostics.
/// @param[in,out] diagnostics  receives the error.
/// @return the text, or std::nullopt if @p value is not a string.
[[nodiscard]] std::optional<std::string>
    stringValue(const data::Value & value, const core::Location & location, core::Diagnostics & diagnostics)
{
    if (const auto text = value.asString())
    {
        return std::string{ *text };
    }
    diagnostics.push_back(core::error(location, std::format("expected a string, got {}", data::typeName(value))));
    return std::nullopt;
}

} // namespace gfc::model::detail
