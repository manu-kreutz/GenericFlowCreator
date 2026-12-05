#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

using gfc::core::Location;
using gfc::core::Severity;

TEST(Location, BuildsEscapedJsonPointers)
{
    const Location root{ .source = "lib.json", .pointer = {}, .column = std::nullopt };
    EXPECT_EQ(root.child("node_types").child(std::size_t{ 2 }).pointer, "/node_types/2");
    EXPECT_EQ(root.child("a/b~c").pointer, "/a~1b~0c");
    EXPECT_EQ(root.child("x").at(5).column, 5U);
}

TEST(Diagnostic, FormatsAllParts)
{
    const Location location{ .source = "lib.json", .pointer = "/a", .column = 3 };
    EXPECT_EQ(gfc::core::format(gfc::core::error(location, "boom")), "lib.json:/a:3: error: boom");
    EXPECT_EQ(
        gfc::core::format(
            { .severity = Severity::WARNING, .message = "hm", .location = { .source = "", .pointer = "/a", .column = std::nullopt } }),
        "/a: warning: hm");
    EXPECT_EQ(gfc::core::format({ .severity = Severity::INFO, .message = "fyi", .location = {} }), "info: fyi");
}

TEST(Diagnostic, DetectsErrors)
{
    gfc::core::Diagnostics diagnostics{
        { .severity = Severity::WARNING, .message = "w", .location = {} },
    };
    EXPECT_FALSE(gfc::core::hasErrors(diagnostics));
    diagnostics.push_back(gfc::core::error({}, "e"));
    EXPECT_TRUE(gfc::core::hasErrors(diagnostics));
}

} // namespace
