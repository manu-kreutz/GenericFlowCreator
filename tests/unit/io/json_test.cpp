#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.data;
import gfc.io.json;

namespace {

using gfc::data::Value;

TEST(Json, ParsesAllValueTypes)
{
    const auto document = gfc::io::json::Json::parse(R"({"a": [1, 2.5, -3], "b": true, "c": null, "d": "x", "e": {}})", "test");
    ASSERT_TRUE(document.has_value());
    EXPECT_EQ(*document->find("a")->asArray()->at(1).asNumber(), 2.5);
    EXPECT_EQ(*document->find("a")->asArray()->at(2).asNumber(), -3.0);
    EXPECT_TRUE(*document->find("b")->asBool());
    EXPECT_TRUE(document->find("c")->isNull());
    EXPECT_EQ(*document->find("d")->asString(), "x");
    EXPECT_TRUE((document->find("e")->asObject()).has_value());
}

TEST(Json, RoundTripsAndKeepsMemberOrder)
{
    const gfc::data::Format format = gfc::io::json::format();
    const std::string text = "{\n  \"z\": 6,\n  \"a\": [\n    0.5,\n    null,\n    false\n  ],\n  \"s\": \"t\"\n}\n";
    const auto document = format.parse(text, "test");
    ASSERT_TRUE(document.has_value());
    EXPECT_EQ(format.write(*document), text);
    EXPECT_EQ(format.extensions(), std::vector<std::string>{ ".json" });
    EXPECT_EQ(format.name(), "JSON");
}

TEST(Json, ReportsSyntaxErrors)
{
    const auto result = gfc::io::json::Json::parse("{\"a\": }", "broken.json");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().location.source, "broken.json");
    EXPECT_FALSE(result.error().message.empty());
}

TEST(Json, RejectsDeepNesting)
{
    const std::string deep = std::string(gfc::io::json::MAX_DEPTH + 1, '[') + std::string(gfc::io::json::MAX_DEPTH + 1, ']');
    const auto result = gfc::io::json::Json::parse(deep, "deep.json");
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(result.error().message.contains("nests deeper"));
}

TEST(Json, AcceptsTheDeepestAllowedNesting)
{
    const std::string deepest = std::string(gfc::io::json::MAX_DEPTH, '[') + "1" + std::string(gfc::io::json::MAX_DEPTH, ']');
    EXPECT_TRUE(gfc::io::json::Json::parse(deepest, "deep.json").has_value());
}

TEST(Json, ReadsAndWritesLargeObjectsInTheOrderOfTheirMembers)
{
    // Searching all earlier members for every new one would take minutes here.
    constexpr int MEMBERS = 100'000;
    gfc::data::Object members;
    for (const int number : std::views::iota(0, MEMBERS))
    {
        members.push_back({ .key = std::format("member {}", MEMBERS - number), .value = { static_cast<double>(number) } });
    }
    const Value large{ std::move(members) };
    EXPECT_TRUE(gfc::io::json::Json::parse(gfc::io::json::Json::write(large), "large.json") == large);
}

TEST(Json, RejectsAKeyThatAppearsTwice)
{
    const auto error = [](std::string_view text)
    {
        const auto result = gfc::io::json::Json::parse(text, "twice.json");
        return result.has_value() ? gfc::core::Diagnostic{} : result.error();
    };

    const gfc::core::Diagnostic top = error(R"({"nodes": [1], "links": [], "nodes": []})");
    EXPECT_EQ(top.message, "member 'nodes' appears twice");
    EXPECT_EQ(top.location.source, "twice.json");
    EXPECT_EQ(top.location.pointer, "/nodes");
    EXPECT_EQ(error(R"({"a": [0, [], {"b": {}}, {"c": 1, "d": {"e": 1, "e": 2}}]})").location.pointer, "/a/3/d/e");
    EXPECT_EQ(error(R"([{"a": 1}, {"": 1, "": 2}])").location.pointer, "/1/");

    // The same key in different objects is fine.
    EXPECT_TRUE(gfc::io::json::Json::parse(R"([{"a": {"a": 1}}, {"a": 2}])", "fine.json").has_value());
}

TEST(Json, WritesNonFiniteNumbersAsNull)
{
    EXPECT_EQ(gfc::io::json::Json::write(Value{ std::numeric_limits<double>::infinity() }), "null\n");
    EXPECT_EQ(gfc::io::json::Json::write(Value{ 1e300 }), "1e+300\n");
}

} // namespace
