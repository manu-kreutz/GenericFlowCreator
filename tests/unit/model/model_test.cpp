#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.data;
import gfc.io.json;
import gfc.model;

namespace {

using gfc::model::Catalog;
using gfc::model::Flow;
using gfc::model::Link;
using gfc::model::Node;
using gfc::model::PinRef;

constexpr std::string_view LIBRARY = R"~({
  "format": "gfc.library/1",
  "library": { "id": "test", "version": "1", "description": "test library" },
  "index_sets": { "phases": ["L1", "L2", "L3"] },
  "kinds": [ { "name": "resistance_per_length", "unit": "ohm/m" } ],
  "units": [ { "symbol": "ohm_per_km", "equals": "0.001 ohm/m", "kind": "resistance_per_length" },
             { "symbol": "hp", "equals": "745.7 W" } ],
  "pin_types": [
    { "id": "ac3", "description": "demand", "fields": [ { "name": "P", "kind": "power", "over": "phases" } ] },
    { "id": "dc", "fields": [ { "name": "P", "kind": "power" } ] }
  ],
  "node_types": [
    { "id": "load", "title": "Load",
      "parameters": [ { "name": "P", "kind": "power", "default": "1 kW", "description": "power" } ],
      "pins": [ { "name": "out", "direction": "output", "type": "ac3", "connector": "C16" } ],
      "outputs": { "out.P": "P" } },
    { "id": "dc_load",
      "pins": [ { "name": "out", "direction": "output", "type": "dc" } ],
      "outputs": { "out.P": "1 W" } },
    { "id": "big",
      "pins": [ { "name": "out", "direction": "output", "type": "ac3", "connector": "C32" } ],
      "outputs": { "out.P": "1 kW" } },
    { "id": "hub",
      "parameters": [ { "name": "limit", "kind": "power", "default": "5 kW" } ],
      "pins": [ { "name": "out", "direction": "output", "type": "ac3" },
                { "name": "in", "direction": "input", "type": "ac3", "connector": "C16", "count": 3 } ],
      "values": [ { "name": "total", "kind": "power", "formula": "sum(in[*].P)" } ],
      "outputs": { "out.P": "total" },
      "checks": [ { "condition": "max(out.P) <= limit", "severity": "warning", "message": "{{max}} {max(out.P)} > {limit}" } ] }
  ]
})~";

/// @brief Parses JSON text; a syntax error fails the test.
/// @param[in] text  the JSON text.
/// @return the document tree; null after a failure.
[[nodiscard]] gfc::data::Value parse(std::string_view text)
{
    auto value = gfc::io::json::Json::parse(text, "test");
    EXPECT_TRUE(value.has_value()) << (value.has_value() ? "" : value.error().message);
    return value.value_or(gfc::data::Value{});
}

/// @brief Loads the test library; errors fail the test.
/// @return the catalog with the test library; empty after a failure.
[[nodiscard]] Catalog catalog()
{
    auto loaded = gfc::model::addLibrary(Catalog{}, parse(LIBRARY), "test.json");
    if (!loaded.has_value())
    {
        for (const auto & diagnostic : loaded.error())
        {
            ADD_FAILURE() << gfc::core::format(diagnostic);
        }
        return {};
    }
    return *loaded;
}

/// @brief Loads a modified copy of the test library.
/// @param[in] from  text of LIBRARY to replace; it must occur.
/// @param[in] to    the replacement.
/// @return all error messages; empty if the modified library loads.
[[nodiscard]] std::vector<std::string> libraryErrors(std::string_view from, std::string_view to)
{
    std::string text{ LIBRARY };
    const std::size_t position = text.find(from);
    EXPECT_NE(position, std::string::npos) << from;
    text.replace(position, from.size(), to);
    const auto loaded = gfc::model::addLibrary(Catalog{}, parse(text), "test.json");
    std::vector<std::string> messages;
    if (!loaded.has_value())
    {
        for (const auto & diagnostic : loaded.error())
        {
            messages.push_back(diagnostic.message);
        }
    }
    return messages;
}

/// @brief Checks that a modified copy of the test library fails with a given error; otherwise fails the test.
/// @param[in] from      text of LIBRARY to replace; it must occur.
/// @param[in] to        the replacement.
/// @param[in] expected  the expected error message.
/// @return true if loading reported @p expected.
[[nodiscard]] bool hasError(std::string_view from, std::string_view to, std::string_view expected)
{
    const auto messages = libraryErrors(from, to);
    const bool found = std::ranges::any_of(messages,
                                           [&](const std::string & message)
                                           {
                                               return message == expected;
                                           });
    if (!found)
    {
        ADD_FAILURE() << "expected '" << expected << "', got " << messages.size() << " error(s)"
                      << (messages.empty() ? "" : ": " + messages.front());
    }
    return found;
}

TEST(Library, LoadsDefinitions)
{
    const Catalog loaded = catalog();
    ASSERT_EQ(loaded.libraries.size(), 1U);
    EXPECT_EQ(loaded.libraries.front().description, "test library");
    EXPECT_TRUE((loaded.findNodeType("hub")).has_value());
    EXPECT_FALSE((loaded.findNodeType("nope")).has_value());
    EXPECT_FALSE((loaded.findPinType("nope")).has_value());
    EXPECT_EQ(loaded.findNodeType("dc_load")->title, "dc_load");
    EXPECT_DOUBLE_EQ(loaded.registry.findUnit("ohm_per_km")->factor, 0.001);
    EXPECT_EQ(loaded.registry.kind(loaded.registry.findUnit("hp")->kind).name, "power");
    EXPECT_EQ(loaded.findNodeType("hub")->checks.front().message.size(), 4U);
    EXPECT_FALSE((loaded.findNodeType("hub")->findParameter("nope")).has_value());
}

TEST(Library, RejectsStructuralErrors)
{
    EXPECT_FALSE(gfc::model::addLibrary(Catalog{}, parse("[]"), "x").has_value());
    EXPECT_TRUE(hasError(R"("format": "gfc.library/1")", R"("format": "other")", "expected format 'gfc.library/1', got 'other'"));
    EXPECT_TRUE(hasError(R"("format": "gfc.library/1",)", R"("format": "gfc.library/1", "extra": 1,)", "unknown member 'extra'"));
    EXPECT_TRUE(hasError(R"("version": "1", )", "", "missing member 'version'"));
    EXPECT_TRUE(hasError(R"("version": "1")", R"("version": 1)", "expected a string, got number"));
    EXPECT_TRUE(hasError(R"("pin_types": [)", R"("pin_types": 5, "x": [)", "expected an array, got number"));
    EXPECT_TRUE(hasError(R"("index_sets": { "phases")", R"("index_sets": [], "y": { "phases")", "expected an object, got array"));
    EXPECT_TRUE(hasError(R"("phases": ["L1", "L2", "L3"])", R"("phases": [])", "an index set needs a non-empty array of labels"));
    EXPECT_TRUE(hasError(R"("phases": ["L1", "L2", "L3"])", R"("phases": ["L1", "L1"])", "'L1' is not a valid, unique label"));
    EXPECT_TRUE(hasError(R"("phases": ["L1", "L2", "L3"])", R"("phases": [1])", "expected a string, got number"));

    Catalog twice = catalog();
    const auto again = gfc::model::addLibrary(twice, parse(LIBRARY), "again.json");
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error().front().message, "library 'test' is already loaded");
}

TEST(Library, RejectsBadUnitsAndKinds)
{
    EXPECT_TRUE(hasError(R"("unit": "ohm/m")", R"("unit": "ohm/parsec")", "unknown unit 'parsec'"));
    EXPECT_TRUE(hasError(R"("name": "resistance_per_length", "unit")",
                         R"("name": "power", "unit")",
                         "kind 'power' already exists with dimension m^2*kg*s^-3"));
    EXPECT_TRUE(hasError(R"("equals": "745.7 W")", R"("equals": "W")", "number expected"));
    EXPECT_TRUE(hasError(R"("equals": "745.7 W")", R"("equals": "745.7 W", "kind": "nope")", "unknown kind 'nope'"));
    EXPECT_TRUE(
        hasError(R"("equals": "745.7 W")", R"("equals": "745.7 W/s")", "unit 'hp' needs a 'kind' that matches the dimension m^2*kg*s^-4"));
    EXPECT_TRUE(hasError(R"("symbol": "hp")", R"("symbol": "kW")", "unit 'kW' already exists with a different definition"));
    EXPECT_TRUE(hasError(R"("kind": "power", "over": "phases")", R"("kind": "nope", "over": "phases")", "unknown kind 'nope'"));
    EXPECT_TRUE(hasError(R"("over": "phases")", R"("over": "nope")", "unknown index set 'nope'"));
    EXPECT_TRUE(
        hasError(R"({ "name": "P", "kind": "power" })", R"({ "name": "1P", "kind": "power" })", "'1P' is not a valid, unique field name"));
    EXPECT_TRUE(hasError(R"("id": "dc", )", R"("id": "ac3", )", "pin type 'ac3' is already defined"));
}

TEST(Library, RejectsBadNodeTypes)
{
    EXPECT_TRUE(hasError(R"("id": "dc_load")", R"("id": "load")", "node type 'load' is already defined"));
    EXPECT_TRUE(hasError(R"("default": "1 kW")", R"("default": "1 V")", "default needs power, got voltage"));
    EXPECT_TRUE(hasError(R"("default": "1 kW")", R"("default": "x")", "number expected"));
    EXPECT_TRUE(hasError(R"("name": "limit")", R"("name": "in")", "name 'in' is used twice"));
    EXPECT_TRUE(hasError(R"("name": "limit")", R"("name": "lim it")", "'lim it' is not a valid name"));
    EXPECT_TRUE(hasError(R"("direction": "output", "type": "dc")",
                         R"("direction": "sideways", "type": "dc")",
                         "direction must be 'input' or 'output', got 'sideways'"));
    EXPECT_TRUE(hasError(R"("direction": "output", "type": "dc")", R"("direction": "output", "type": "nope")", "unknown pin type 'nope'"));
    EXPECT_TRUE(hasError(R"("count": 3)", R"("count": 0)", "count must be an integer between 1 and 1024"));
    EXPECT_TRUE(hasError(R"("count": 3)", R"("count": 2.5)", "count must be an integer between 1 and 1024"));
    EXPECT_TRUE(hasError(R"("direction": "output", "type": "ac3" },)",
                         R"("direction": "output", "type": "ac3", "count": 2 },)",
                         "output pins cannot be groups"));
    EXPECT_TRUE(hasError(R"~("formula": "sum(in[*].P)")~", R"("formula": "sum(in[*].P) +")", "unexpected end of formula"));
    EXPECT_TRUE(hasError(R"("kind": "power", "formula")",
                         R"("kind": "voltage", "formula")",
                         "formula gives power[phases], but the value is declared as voltage[phases]"));
    EXPECT_TRUE(hasError(R"("kind": "power", "formula")", R"("kind": "nope", "formula")", "unknown kind 'nope'"));
    EXPECT_TRUE(hasError(R"("out.P": "total")", R"("out.P": "total", "in.P": "total")", "'in.P' is not a field of an output pin"));
    EXPECT_TRUE(
        hasError(R"("out.P": "total")", R"("out.P": "limit / 1 s")", "'out.P' needs power[phases], the formula gives unnamed m^2*kg*s^-4"));
    EXPECT_TRUE(hasError(R"("out.P": "total")", R"("out.P": 5)", "expected a string, got number"));
    EXPECT_TRUE(hasError(R"("out.P": "total")", R"("out.P": "nope")", "unknown name 'nope'"));
    EXPECT_TRUE(hasError(R"("outputs": { "out.P": "1 W" })", R"("outputs": {})", "output 'out.P' has no formula"));
}

TEST(Library, RejectsBadChecks)
{
    EXPECT_TRUE(
        hasError(R"("severity": "warning")", R"("severity": "fatal")", "severity must be 'error', 'warning' or 'info', got 'fatal'"));
    EXPECT_TRUE(
        hasError(R"("condition": "max(out.P) <= limit")", R"("condition": "limit")", "a condition must be a scalar boolean, got power"));
    EXPECT_TRUE(hasError(R"("condition": "max(out.P) <= limit")", R"("condition": "limit <=")", "unexpected end of formula"));
    EXPECT_TRUE(hasError(R"("message": "{{max}} {max(out.P)} > {limit}")",
                         R"("message": "a } b")",
                         "unmatched '}' (write '}}' for a literal brace)"));
    EXPECT_TRUE(hasError(R"("message": "{{max}} {max(out.P)} > {limit}")",
                         R"("message": "a { b")",
                         "unmatched '{' (write '{{' for a literal brace)"));
    EXPECT_TRUE(hasError(R"("message": "{{max}} {max(out.P)} > {limit}")", R"("message": "{nope}")", "unknown name 'nope'"));
    EXPECT_TRUE(libraryErrors(R"("severity": "warning")", R"("severity": "info")").empty());
    EXPECT_TRUE(libraryErrors(R"("severity": "warning")", R"("severity": "error")").empty());
}

constexpr std::string_view FLOW = R"({
  "format": "gfc.flow/1",
  "libraries": ["test"],
  "nodes": [
    { "id": "a", "type": "load", "label": "Load A", "parameters": { "P": "2 kW" } },
    { "id": "b", "type": "load" },
    { "id": "h", "type": "hub" }
  ],
  "links": [ { "from": "a.out", "to": "h.in[0]" }, { "from": "b.out", "to": "h.in[2]" } ],
  "layout": { "a": { "x": 1 } }
})";

TEST(Flow, DecodesAndEncodesLosslessly)
{
    const Catalog loaded = catalog();
    const auto flow = gfc::model::decodeFlow(loaded, parse(FLOW), "flow.json");
    ASSERT_TRUE(flow.has_value());
    EXPECT_EQ(flow->nodes.size(), 3U);
    EXPECT_DOUBLE_EQ(flow->findNode("a")->parameters.at("P").value.value, 2000.0);
    EXPECT_FALSE((flow->findNode("zz")).has_value());

    const gfc::data::Value encoded = gfc::model::encodeFlow(loaded, *flow);
    const auto again = gfc::model::decodeFlow(loaded, encoded, "again");
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*again, *flow);
    EXPECT_EQ(*encoded.find("links")->asArray()->front().find("to")->asString(), "h.in[0]");
}

/// @brief Decodes a modified copy of the test flow.
/// @param[in] from  text of FLOW to replace; it must occur.
/// @param[in] to    the replacement.
/// @return the first error message, or "<no error>".
[[nodiscard]] std::string flowError(std::string_view from, std::string_view to)
{
    std::string text{ FLOW };
    text.replace(text.find(from), from.size(), to);
    const auto flow = gfc::model::decodeFlow(catalog(), parse(text), "flow.json");
    return flow.has_value() ? std::string{ "<no error>" } : flow.error().front().message;
}

TEST(Flow, RejectsInvalidDocuments)
{
    EXPECT_FALSE(gfc::model::decodeFlow(catalog(), parse("5"), "x").has_value());
    EXPECT_EQ(flowError(R"("gfc.flow/1")", R"("gfc.flow/2")"), "expected format 'gfc.flow/1', got 'gfc.flow/2'");
    EXPECT_EQ(flowError(R"(["test"])", R"(["other"])"), "library 'other' is not loaded");
    EXPECT_EQ(flowError(R"(["test"])", R"([1])"), "expected a string, got number");
    EXPECT_EQ(flowError(R"("type": "hub")", R"("type": "nope")"), "unknown node type 'nope'");
    EXPECT_EQ(flowError(R"({ "id": "b", )", R"({ "id": "a", )"), "node 'a' already exists");
    EXPECT_EQ(flowError(R"({ "id": "b", )", R"({ "id": "b.c", )"), "'b.c' is not a valid node id (non-empty, without '.', '[' and ']')");
    EXPECT_EQ(flowError(R"("P": "2 kW")", R"("P": "2 V")"), "parameter 'P' needs power, got voltage");
    EXPECT_EQ(flowError(R"("P": "2 kW")", R"("Q": "2 kW")"), "node type 'load' has no parameter 'Q'");
    EXPECT_EQ(flowError(R"("P": "2 kW")", R"("P": "kW")"), "'kW': number expected (column 1)");
    EXPECT_EQ(flowError(R"("P": "2 kW")", R"("P": 2)"), "expected a string, got number");
    EXPECT_EQ(flowError(R"("to": "h.in[2]")", R"("to": "h.in")"), "'h.in[0]' is already connected");
    EXPECT_EQ(flowError(R"("to": "h.in[0]")", R"("to": "h")"), "pins are written as 'node.pin' or 'node.pin[index]'");
    EXPECT_EQ(flowError(R"("from": "a.out", )", ""), "missing member 'from'");
}

TEST(PinRef, ParsesAndFormats)
{
    EXPECT_EQ(gfc::model::parsePinRef("n.p"), (PinRef{ .node = "n", .pin = "p", .index = 0 }));
    EXPECT_EQ(gfc::model::parsePinRef("n.p[12]"), (PinRef{ .node = "n", .pin = "p", .index = 12 }));
    for (const std::string_view bad : { "n", ".p", "n.", "n.p[", "n.p]", "n.p[]", "n.p[x]", "n.p.q", "n.p[1][2]" })
    {
        EXPECT_FALSE(gfc::model::parsePinRef(bad).has_value()) << bad;
    }
    EXPECT_EQ(gfc::model::toString(PinRef{ .node = "n", .pin = "p", .index = 3 }, gfc::model::PinKind::GROUP), "n.p[3]");
    EXPECT_EQ(gfc::model::toString(PinRef{ .node = "n", .pin = "p", .index = 0 }, gfc::model::PinKind::SINGLE), "n.p");
}

TEST(Edit, EnforcesConnectionRules)
{
    const Catalog loaded = catalog();
    Flow flow;
    for (const auto & [id, type] : {
             std::pair{ "a", "load" },
             { "b", "load" },
             { "d", "dc_load" },
             { "h", "hub" },
             { "g", "hub" },
             { "c", "big" },
         })
    {
        flow = *gfc::model::addNode(loaded, flow, Node{ .id = id, .type = type, .label = {}, .parameters = {} });
    }
    const auto connect = [&](std::string_view from, std::string_view to)
    {
        return gfc::model::connect(
            loaded,
            flow,
            Link{ .from = *gfc::model::parsePinRef(from), .to = *gfc::model::parsePinRef(to), .type = {}, .label = {}, .parameters = {} });
    };

    flow = *connect("a.out", "h.in[0]");
    EXPECT_EQ(connect("x.out", "h.in[1]").error(), "unknown node 'x'");
    EXPECT_EQ(connect("a.nope", "h.in[1]").error(), "node 'a' (load) has no pin 'nope'");
    EXPECT_EQ(connect("b.out", "h.in[3]").error(), "pin index 3 is out of range, 'h.in' has 3 pin(s)");
    EXPECT_EQ(connect("h.in[1]", "g.in[0]").error(), "'h.in[1]' is not an output pin");
    EXPECT_EQ(connect("b.out", "g.out").error(), "'g.out' is not an input pin");
    EXPECT_EQ(connect("d.out", "h.in[1]").error(), "pin types differ: 'd.out' carries dc, 'h.in[1]' expects ac3");
    EXPECT_EQ(connect("c.out", "h.in[1]").error(), "connectors do not fit: C32 into C16");
    EXPECT_EQ(connect("a.out", "h.in[1]").error(), "'a.out' is already connected");
    EXPECT_EQ(connect("b.out", "h.in[0]").error(), "'h.in[0]' is already connected");
    flow = *connect("h.out", "g.in[0]");
    EXPECT_EQ(connect("g.out", "h.in[2]").error(), "linking 'g' to 'h' would create a cycle");

    EXPECT_EQ(gfc::model::evaluationOrder(flow)->back(), 4U);
    EXPECT_EQ(gfc::model::disconnect(flow, *gfc::model::parsePinRef("g.in[1]")).error(), "no link ends at 'g.in[1]'");
    flow = *gfc::model::disconnect(flow, *gfc::model::parsePinRef("g.in[0]"));
    EXPECT_EQ(flow.links.size(), 1U);
}

TEST(Edit, ChangesNodes)
{
    const Catalog loaded = catalog();
    Flow flow = *gfc::model::addNode(loaded, Flow{}, Node{ .id = "a", .type = "load", .label = {}, .parameters = {} });
    flow = *gfc::model::addNode(loaded, flow, Node{ .id = "h", .type = "hub", .label = {}, .parameters = {} });
    flow = *gfc::model::connect(loaded,
                                flow,
                                Link{
                                    .from = { .node = "a", .pin = "out", .index = 0 },
                                    .to = { .node = "h", .pin = "in", .index = 0 },
                                    .type = {},
                                    .label = {},
                                    .parameters = {},
                                });

    flow = *gfc::model::setParameter(loaded, flow, "a", { .name = "P", .text = "3 kW" });
    EXPECT_DOUBLE_EQ(flow.findNode("a")->parameters.at("P").value.value, 3000.0);
    EXPECT_EQ(gfc::model::setParameter(loaded, flow, "x", { .name = "P", .text = "3 kW" }).error(), "unknown node 'x'");
    EXPECT_EQ(gfc::model::setParameter(loaded, flow, "a", { .name = "P", .text = "3 A" }).error(),
              "parameter 'P' needs power, got current");
    EXPECT_EQ(gfc::model::addNode(loaded, flow, Node{ .id = "", .type = "load", .label = {}, .parameters = {} }).error(),
              "'' is not a valid node id (non-empty, without '.', '[' and ']')");
    // Found by the edit_session fuzz target: saving would replace the invalid byte, so reloading gave another id.
    EXPECT_EQ(gfc::model::addNode(loaded, flow, Node{ .id = "n\xFF", .type = "load", .label = {}, .parameters = {} }).error(),
              "a node id must be valid UTF-8 text");
    EXPECT_TRUE(gfc::model::addNode(loaded, flow, Node{ .id = "b\xC3\xBChne", .type = "load", .label = {}, .parameters = {} }).has_value());

    flow = *gfc::model::removeNode(flow, "a");
    EXPECT_TRUE(flow.links.empty());
    EXPECT_EQ(gfc::model::removeNode(flow, "a").error(), "unknown node 'a'");

    Flow unknown = flow;
    unknown.nodes.push_back(Node{ .id = "u", .type = "vanished", .label = {}, .parameters = {} });
    EXPECT_EQ(gfc::model::setParameter(loaded, unknown, "u", { .name = "P", .text = "1 W" }).error(),
              "node 'u' has unknown type 'vanished'");
    EXPECT_EQ(gfc::model::resolvePin(loaded, unknown, { .node = "u", .pin = "out", .index = 0 }).error(),
              "node 'u' has unknown type 'vanished'");
}

TEST(Edit, OrderDetectsBrokenLinks)
{
    Flow flow;
    flow.nodes.push_back(Node{ .id = "a", .type = "load", .label = {}, .parameters = {} });
    flow.nodes.push_back(Node{ .id = "b", .type = "load", .label = {}, .parameters = {} });
    flow.links.push_back(Link{
        .from = { .node = "a", .pin = "out", .index = 0 },
        .to = { .node = "b", .pin = "in", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
    });
    flow.links.push_back(Link{
        .from = { .node = "b", .pin = "out", .index = 0 },
        .to = { .node = "a", .pin = "in", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
    });
    EXPECT_EQ(gfc::model::evaluationOrder(flow).error(), "the links contain a cycle");
    flow.links.push_back(Link{
        .from = { .node = "x", .pin = "out", .index = 0 },
        .to = { .node = "a", .pin = "in", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
    });
    EXPECT_EQ(gfc::model::evaluationOrder(flow).error(), "link x.out -> a.in refers to an unknown node");
}

TEST(Library, CoversDecoderCorners)
{
    EXPECT_TRUE(hasError(R"("phases": ["L1", "L2", "L3"])", R"("phases": "L1")", "an index set needs a non-empty array of labels"));
    EXPECT_TRUE(hasError(R"("phases": ["L1", "L2", "L3"])", R"("phases": ["1L"])", "'1L' is not a valid, unique label"));
    EXPECT_TRUE(hasError(R"({ "name": "resistance_per_length", "unit": "ohm/m" })", R"({ "unit": "ohm/m" })", "missing member 'name'"));
    EXPECT_TRUE(hasError(R"("equals": "0.001 ohm/m", )", "", "missing member 'equals'"));
    EXPECT_TRUE(hasError(R"("equals": "745.7 W")",
                         R"("equals": "745.7 W", "kind": "length")",
                         "unit 'hp' needs a 'kind' that matches the dimension m^2*kg*s^-3"));
    EXPECT_TRUE(hasError(R"({ "name": "P", "kind": "power" })", R"({ "name": "P" })", "missing member 'kind'"));
    EXPECT_TRUE(hasError(R"({ "name": "P", "kind": "power" })",
                         R"({ "name": "P", "kind": "power" }, { "name": "P", "kind": "power" })",
                         "'P' is not a valid, unique field name"));
    EXPECT_TRUE(hasError(R"("fields": [ { "name": "P", "kind": "power" } ])", R"("x": 1)", "missing member 'fields'"));
    EXPECT_TRUE(hasError(R"("pins": [ { "name": "out", "direction": "output", "type": "dc" } ],)",
                         R"("pins": 1,)",
                         "expected an array, got number"));
    EXPECT_TRUE(hasError(R"("default": "1 kW", )", "", "missing member 'default'"));
    EXPECT_TRUE(hasError(R"("count": 3)", R"("count": "3")", "count must be an integer between 1 and 1024"));
    EXPECT_TRUE(hasError(R"("count": 3)", R"("count": 2000)", "count must be an integer between 1 and 1024"));
    EXPECT_TRUE(hasError(R"("direction": "output", "type": "dc")", R"("direction": "output")", "missing member 'type'"));
    EXPECT_TRUE(hasError(R"~(, "formula": "sum(in[*].P)")~", "", "missing member 'formula'"));
    EXPECT_TRUE(hasError(R"("condition": "max(out.P) <= limit", )", "", "missing member 'condition'"));
    EXPECT_TRUE(hasError(R"(, "message": "{{max}} {max(out.P)} > {limit}")", "", "missing member 'message'"));
    EXPECT_TRUE(hasError(R"("message": "{{max}} {max(out.P)} > {limit}")",
                         R"("message": "end {")",
                         "unmatched '{' (write '{{' for a literal brace)"));
    EXPECT_TRUE(hasError(R"("pin_types": [)", R"("pin_types": [ 5,)", "expected an object, got number"));
    EXPECT_TRUE(libraryErrors(R"("message": "{{max}} {max(out.P)} > {limit}")", R"("message": "x}}")").empty());
}

TEST(Library, SharesIndexSetsBetweenLibraries)
{
    const Catalog first = catalog();
    const auto same = gfc::model::addLibrary(first,
                                             parse(R"({"format": "gfc.library/1", "library": {"id": "b", "version": "1"},
        "index_sets": {"phases": ["L1", "L2", "L3"]}})"),
                                             "b.json");
    EXPECT_TRUE(same.has_value());
    const auto other = gfc::model::addLibrary(first,
                                              parse(R"({"format": "gfc.library/1", "library": {"id": "c", "version": "1"},
        "index_sets": {"phases": ["A", "B"]}})"),
                                              "c.json");
    ASSERT_FALSE(other.has_value());
    EXPECT_EQ(other.error().front().message, "index set 'phases' is already defined with other labels");
}

TEST(Edit, ListsTheLibraryOfAnAddedNodeOnce)
{
    const auto second = gfc::model::addLibrary(catalog(),
                                               parse(R"({"format": "gfc.library/1", "library": {"id": "second", "version": "1"},
        "node_types": [{"id": "extra"}]})"),
                                               "second.json");
    ASSERT_TRUE(second.has_value());
    gfc::model::Flow flow;
    flow.libraries = { "test" };

    for (const char * id : { "a", "b" })
    {
        gfc::model::Node node;
        node.id = id;
        node.type = "extra";
        flow = gfc::model::addNode(*second, flow, node).value();
    }

    EXPECT_EQ(flow.libraries, (std::vector<std::string>{ "test", "second" }));
    // The document that leaves the library out gives the complete flow, too.
    const auto decoded = gfc::model::decodeFlow(
        *second,
        parse(R"({"format": "gfc.flow/1", "libraries": ["test"], "nodes": [{"id": "a", "type": "extra"}, {"id": "b", "type": "extra"}]})"),
        "flow.json");
    EXPECT_EQ(decoded, flow);
}

TEST(Library, RejectsDuplicateOutputsFromAnyFormat)
{
    // JSON parsers merge duplicate keys, but other formats may deliver them; data::Object keeps both.
    gfc::data::Value document = parse(LIBRARY);
    auto & node_types = std::get<gfc::data::Object>(document.content);
    auto & types =
        std::get<gfc::data::Array>(std::ranges::find(node_types, std::string{ "node_types" }, &gfc::data::Member::key)->value.content);
    auto & outputs = std::get<gfc::data::Object>(
        std::ranges::find(std::get<gfc::data::Object>(types.front().content), std::string{ "outputs" }, &gfc::data::Member::key)
            ->value.content);
    outputs.push_back(outputs.front());
    const auto loaded = gfc::model::addLibrary(Catalog{}, document, "dup");
    ASSERT_FALSE(loaded.has_value());
    EXPECT_EQ(loaded.error().front().message, "'out.P' is defined twice");
}

TEST(Flow, CoversDecoderCorners)
{
    EXPECT_EQ(flowError(R"(, "to": "h.in[0]")", ""), "missing member 'to'");
    EXPECT_EQ(flowError(R"("from": "a.out")", R"("from": "a")"), "pins are written as 'node.pin' or 'node.pin[index]'");
    EXPECT_EQ(flowError(R"({ "id": "b", "type": "load" })", "5"), "expected an object, got number");
    EXPECT_EQ(flowError(R"("libraries": ["test"],)", R"("libraries": ["test"], "extra": 1,)"), "unknown member 'extra'");

    Flow dangling = *gfc::model::decodeFlow(catalog(), parse(FLOW), "flow.json");
    dangling.links.push_back({
        .from = { .node = "x", .pin = "y", .index = 0 },
        .to = { .node = "a", .pin = "b", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
    });
    dangling.layout = {};
    const gfc::data::Value encoded = gfc::model::encodeFlow(catalog(), dangling);
    EXPECT_EQ(*encoded.find("links")->asArray()->back().find("from")->asString(), "x.y");
    EXPECT_FALSE((encoded.find("layout")).has_value());
}

TEST(Edit, CoversRuleCorners)
{
    const Catalog loaded = catalog();
    Flow flow;
    for (const auto & [id, type] : {
             std::pair{ "a", "load" },
             { "h", "hub" },
             { "g", "hub" },
             { "k", "hub" },
         })
    {
        flow = *gfc::model::addNode(loaded, flow, Node{ .id = id, .type = type, .label = {}, .parameters = {} });
    }
    EXPECT_FALSE(gfc::model::addNode(loaded, flow, Node{ .id = "x[", .type = "load", .label = {}, .parameters = {} }).has_value());
    EXPECT_FALSE(gfc::model::addNode(loaded, flow, Node{ .id = "x]", .type = "load", .label = {}, .parameters = {} }).has_value());

    const auto link = [](std::string_view from, std::string_view to)
    {
        return Link{
            .from = *gfc::model::parsePinRef(from),
            .to = *gfc::model::parsePinRef(to),
            .type = {},
            .label = {},
            .parameters = {},
        };
    };
    // A diamond: h and g both feed k; the cycle search visits k twice.
    flow = *gfc::model::connect(loaded, flow, link("h.out", "k.in[0]"));
    flow = *gfc::model::connect(loaded, flow, link("g.out", "k.in[1]"));
    flow = *gfc::model::connect(loaded, flow, link("a.out", "h.in[0]"));
    EXPECT_FALSE(gfc::model::reaches(flow, { .start = "k", .target = "a" }));
    EXPECT_TRUE(gfc::model::reaches(flow, { .start = "a", .target = "k" }));
    EXPECT_EQ(gfc::model::connect(loaded, flow, link("k.out", "g.in[0]")).error(), "linking 'k' to 'g' would create a cycle");
    EXPECT_EQ(gfc::model::connect(loaded, flow, link("k.out", "a.out")).error(), "'a.out' is not an input pin");

    flow = *gfc::model::removeNode(flow, "k");
    EXPECT_EQ(flow.links.size(), 1U);
    flow = *gfc::model::removeNode(flow, "h");
    EXPECT_TRUE(flow.links.empty());

    Flow broken = flow;
    broken.links.push_back({
        .from = { .node = "a", .pin = "out", .index = 0 },
        .to = { .node = "zz", .pin = "in", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
    });
    EXPECT_EQ(gfc::model::evaluationOrder(broken).error(), "link a.out -> zz.in refers to an unknown node");
}

TEST(Flow, RequiresAllTopLevelMembers)
{
    const auto messages = [](std::string_view text)
    {
        std::vector<std::string> result;
        for (const auto & diagnostic : gfc::model::decodeFlow(catalog(), parse(text), "x").error())
        {
            result.push_back(diagnostic.message);
        }
        return result;
    };
    EXPECT_EQ(messages("{}"),
              (std::vector<std::string>{ "missing member 'format'", "missing member 'libraries'", "missing member 'nodes'" }));
    EXPECT_EQ(
        messages(R"({"format": "gfc.flow/1", "libraries": 1, "nodes": 1, "links": 1})"),
        (std::vector<std::string>{ "expected an array, got number", "expected an array, got number", "expected an array, got number" }));
}

TEST(Library, ReportsEveryMissingMember)
{
    EXPECT_TRUE(hasError(R"({ "name": "resistance_per_length", "unit": "ohm/m" })",
                         R"({ "name": "resistance_per_length" })",
                         "missing member 'unit'"));
    EXPECT_TRUE(hasError(R"({ "symbol": "hp", )", "{ ", "missing member 'symbol'"));
    EXPECT_TRUE(hasError(R"({ "name": "limit", "kind": "power", )", R"({ "kind": "power", )", "missing member 'name'"));
    EXPECT_TRUE(hasError(R"({ "name": "limit", "kind": "power", )", R"({ "name": "limit", )", "missing member 'kind'"));
    EXPECT_TRUE(hasError(R"({ "name": "out", "direction": "output", "type": "dc" })",
                         R"({ "direction": "output", "type": "dc" })",
                         "missing member 'name'"));
    EXPECT_TRUE(hasError(R"({ "name": "out", "direction": "output", "type": "dc" })",
                         R"({ "name": "out", "type": "dc" })",
                         "missing member 'direction'"));
    EXPECT_TRUE(hasError(R"({ "name": "total", "kind": "power", )", R"({ "kind": "power", )", "missing member 'name'"));
    EXPECT_TRUE(hasError(R"({ "name": "P", "kind": "power" })", R"({ "kind": "power" })", "missing member 'name'"));
}

TEST(Model, SizesFieldsOfUnknownIndexSetsAsScalars)
{
    const gfc::model::Field field{ .name = "P", .kind = *Catalog{}.registry.findKind("power"), .index_set = "nowhere" };
    EXPECT_EQ(gfc::model::fieldType(Catalog{}, field).size, 1U);
}

TEST(Edit, ReachesVisitsEveryNodeOnce)
{
    // a feeds b and c, both feed d: the search reaches d twice.
    Flow flow;
    const auto add = [&](std::string_view from, std::string_view to)
    {
        flow.links.push_back({
            .from = { .node = std::string{ from }, .pin = "out", .index = 0 },
            .to = { .node = std::string{ to }, .pin = "in", .index = 0 },
            .type = {},
            .label = {},
            .parameters = {},
        });
    };
    add("a", "b");
    add("a", "c");
    add("b", "d");
    add("c", "d");
    EXPECT_FALSE(gfc::model::reaches(flow, { .start = "a", .target = "zz" }));
    EXPECT_TRUE(gfc::model::reaches(flow, { .start = "a", .target = "d" }));
}

TEST(Edit, AcceptsTaggedOutputsIntoUntaggedInputs)
{
    std::string text{ LIBRARY };
    const std::string tagged = R"("type": "ac3", "connector": "C16", "count": 3)";
    text.replace(text.find(tagged), tagged.size(), R"("type": "ac3", "count": 3)");
    const Catalog loaded = *gfc::model::addLibrary(Catalog{}, parse(text), "test.json");
    Flow flow = *gfc::model::addNode(loaded, Flow{}, Node{ .id = "c", .type = "big", .label = {}, .parameters = {} });
    flow = *gfc::model::addNode(loaded, flow, Node{ .id = "h", .type = "hub", .label = {}, .parameters = {} });
    const Link link{
        .from = *gfc::model::parsePinRef("c.out"),
        .to = *gfc::model::parsePinRef("h.in[0]"),
        .type = {},
        .label = {},
        .parameters = {},
    };
    EXPECT_TRUE(gfc::model::connect(loaded, flow, link).has_value());
}

TEST(Library, RequiresFormatAndUniqueValueNames)
{
    EXPECT_TRUE(hasError(R"("format": "gfc.library/1",)", "", "missing member 'format'"));
    EXPECT_TRUE(
        hasError(R"({ "name": "total", "kind": "power", )", R"({ "name": "limit", "kind": "power", )", "name 'limit' is used twice"));
}

} // namespace
