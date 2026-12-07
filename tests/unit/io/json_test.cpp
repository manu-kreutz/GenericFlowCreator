#include <gtest/gtest.h>

import std;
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

TEST(Json, WritesNonFiniteNumbersAsNull)
{
    EXPECT_EQ(gfc::io::json::Json::write(Value{ std::numeric_limits<double>::infinity() }), "null\n");
    EXPECT_EQ(gfc::io::json::Json::write(Value{ 1e300 }), "1e+300\n");
}

} // namespace
