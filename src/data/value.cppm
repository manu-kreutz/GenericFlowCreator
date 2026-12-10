export module gfc.data:value;

import std;
import gfc.core;

export namespace gfc::data {

struct Value;
struct Member;

/// The JSON-like null.
using Null = std::monostate;
/// An ordered list of values.
using Array = std::vector<Value>;
/// An object; members keep their order so that written files stay stable.
using Object = std::vector<Member>;

/// A format-neutral document tree (ARC-008): what every file format is translated into and from.
///
/// `gfc.model` validates and decodes this tree, so validation is identical for every format. Format
/// modules (e.g. `gfc.io.json`) only translate between their syntax and this tree.
struct Value
{
    /// The content of the value.
    std::variant<Null, bool, double, std::string, Array, Object> content;

    /// @brief Looks up a member of an object.
    /// @param[in] key  the member name.
    /// @return the member value if this is an object containing @p key, otherwise std::nullopt.
    [[nodiscard]] core::OptionalRef<Value> find(std::string_view key) const;

    /// @brief Accesses the members of an object.
    /// @return the members if this is an object, otherwise std::nullopt.
    [[nodiscard]] core::OptionalRef<Object> asObject() const noexcept
    {
        return core::alternative<Object>(content);
    }

    /// @brief Accesses the elements of an array.
    /// @return the elements if this is an array, otherwise std::nullopt.
    [[nodiscard]] core::OptionalRef<Array> asArray() const noexcept
    {
        return core::alternative<Array>(content);
    }

    /// @brief Accesses the text of a string.
    /// @return the text if this is a string, otherwise std::nullopt.
    [[nodiscard]] core::OptionalRef<std::string> asString() const noexcept
    {
        return core::alternative<std::string>(content);
    }

    /// @brief Reads a number.
    /// @return the number if this is a number, otherwise std::nullopt.
    [[nodiscard]] std::optional<double> asNumber() const noexcept
    {
        return core::alternative<double>(content);
    }

    /// @brief Reads a boolean.
    /// @return the boolean if this is a boolean, otherwise std::nullopt.
    [[nodiscard]] std::optional<bool> asBool() const noexcept
    {
        return core::alternative<bool>(content);
    }

    /// @brief Tells whether this is null.
    /// @return true if this is null.
    [[nodiscard]] bool isNull() const noexcept
    {
        return std::holds_alternative<Null>(content);
    }

    /// @brief Compares two values deeply.
    /// @param[in] lhs  the first value.
    /// @param[in] rhs  the second value.
    /// @return true if both values have the same type and content.
    friend bool operator==(const Value & lhs, const Value & rhs);
};

/// A member of an object.
struct Member
{
    std::string key; ///< Member name.
    Value value;     ///< Member value.

    /// @brief Compares key and value.
    /// @return true if both members are equal.
    [[nodiscard]] bool operator==(const Member &) const = default;
};

/// @brief Compares two values deeply.
/// @param[in] lhs  the first value.
/// @param[in] rhs  the second value.
/// @return true if both values have the same type and content.
bool operator==(const Value & lhs, const Value & rhs)
{
    return lhs.content == rhs.content;
}

core::OptionalRef<Value> Value::find(std::string_view key) const
{
    return asObject()
        .and_then(
            [&](const Object & object)
            {
                return core::findFirst(object, key, &Member::key);
            })
        .transform(
            [](const Member & member) -> const Value &
            {
                return member.value;
            });
}

/// @brief Names the type of a value for diagnostics.
/// @param[in] value  the value.
/// @return a short name of the type of @p value ("null", "boolean", "number", "string", "array", "object").
[[nodiscard]] std::string_view typeName(const Value & value) noexcept
{
    // One name per alternative of Value::content, in the order of the alternatives.
    constexpr std::size_t ALTERNATIVES = std::variant_size_v<decltype(Value::content)>;
    static constexpr std::array<std::string_view, ALTERNATIVES> NAMES{ "null", "boolean", "number", "string", "array", "object" };
    return NAMES.at(value.content.index());
}

/// @brief Builds an object value from members (convenience for encoders and tests).
/// @param[in] members  the members in order.
/// @return the object value.
[[nodiscard]] Value object(std::initializer_list<Member> members)
{
    return Value{ Object{ members } };
}

} // namespace gfc::data
