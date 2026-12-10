#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.data;

namespace {

using gfc::data::Value;

/// Minimal format: the document is a single string value.
struct PlainText
{
    /// @brief Names the format.
    /// @return "text".
    [[nodiscard]] static std::string_view name() noexcept
    {
        return "text";
    }
    /// @brief Lists the file extensions of the format.
    /// @return {".txt"}.
    [[nodiscard]] static std::vector<std::string> extensions()
    {
        return { ".txt" };
    }
    /// @brief Reads a document: the whole text becomes one string value.
    /// @param[in] text    the document text.
    /// @param[in] source  file name used in diagnostics.
    /// @return the string value, or an error if @p text is empty.
    [[nodiscard]] static std::expected<Value, gfc::core::Diagnostic> parse(std::string_view text, std::string_view source)
    {
        if (text.empty())
        {
            return std::unexpected{ gfc::core::error({ .source = std::string{ source }, .pointer = {}, .column = std::nullopt }, "empty") };
        }
        return Value{ std::string{ text } };
    }
    /// @brief Writes a document.
    /// @param[in] value  a string value.
    /// @return the string.
    [[nodiscard]] static std::string write(const Value & value)
    {
        return *value.asString();
    }
};

static_assert(gfc::data::FormatImplementation<PlainText>);

TEST(Value, AccessorsMatchContent)
{
    const Value document = gfc::data::object({
        { .key = "n", .value = Value{ 2.0 } },
        { .key = "s", .value = Value{ std::string{ "x" } } },
        { .key = "b", .value = Value{ true } },
        { .key = "a", .value = Value{ gfc::data::Array{ Value{} } } },
    });
    EXPECT_EQ(*document.find("n")->asNumber(), 2.0);
    EXPECT_EQ(*document.find("s")->asString(), "x");
    EXPECT_TRUE(*document.find("b")->asBool());
    EXPECT_TRUE(document.find("a")->asArray()->front().isNull());
    EXPECT_FALSE((document.find("missing")).has_value());
    EXPECT_FALSE((Value{ 1.0 }.find("n")).has_value());
    EXPECT_FALSE((Value{ 1.0 }.asString()).has_value());
    EXPECT_EQ(gfc::data::typeName(document), "object");
    EXPECT_EQ(gfc::data::typeName(Value{}), "null");
    EXPECT_EQ(document, document);
    EXPECT_NE(document, Value{});
}

TEST(Format, ErasesTheImplementation)
{
    const gfc::data::Format format{ PlainText{} };
    EXPECT_EQ(format.name(), "text");
    EXPECT_EQ(format.parse("hi", "x.txt"), Value{ std::string{ "hi" } });
    EXPECT_FALSE(format.parse("", "x.txt").has_value());
    EXPECT_EQ(format.write(Value{ std::string{ "hi" } }), "hi");

    const gfc::data::FormatSet formats{ { format } };
    EXPECT_EQ(formats.forPath("a/b.txt")->name(), "text");
    EXPECT_FALSE((formats.forPath("a/b.json")).has_value());
}

} // namespace
