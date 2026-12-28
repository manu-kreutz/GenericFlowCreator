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
using gfc::model::PinRef;

/// A library with a link type that has two variants: a generic cable and two sizes with connectors.
constexpr std::string_view LIBRARY = R"~({
  "format": "gfc.library/1",
  "library": { "id": "test", "version": "1.0.0" },
  "index_sets": { "phases": ["L1", "L2", "L3"] },
  "pin_types": [
    { "id": "ac3", "fields": [ { "name": "S", "kind": "apparent_power", "over": "phases" } ] },
    { "id": "dc", "fields": [ { "name": "P", "kind": "power" } ] }
  ],
  "node_types": [
    { "id": "load",
      "pins": [ { "name": "out", "direction": "output", "type": "ac3" } ],
      "outputs": { "out.S": "1 kVA" } },
    { "id": "big",
      "pins": [ { "name": "out", "direction": "output", "type": "ac3", "connector": "C32" } ],
      "outputs": { "out.S": "1 kVA" } },
    { "id": "dc_load",
      "pins": [ { "name": "out", "direction": "output", "type": "dc" } ],
      "outputs": { "out.P": "1 W" } },
    { "id": "hub",
      "pins": [ { "name": "out", "direction": "output", "type": "ac3" },
                { "name": "in", "direction": "input", "type": "ac3", "connector": "C16", "count": 3 },
                { "name": "dc_in", "direction": "input", "type": "dc" } ],
      "outputs": { "out.S": "sum(in[*].S)" } }
  ],
  "link_types": [
    { "id": "cable", "title": "Cable", "description": "any cable", "carries": "ac3",
      "parameters": [ { "name": "length", "kind": "length", "default": "10 m" },
                      { "name": "I_z", "kind": "current", "default": "16 A" },
                      { "name": "U", "kind": "voltage", "default": "230 V" } ],
      "values": [ { "name": "I", "kind": "current", "formula": "S / U" } ],
      "checks": [ { "condition": "max(I) <= I_z", "message": "{max(I)} > {I_z}" } ],
      "caption": "{length} {{max}}",
      "variants": [
        { "id": "cable.c16", "title": "Cable C16", "connectors": { "from": "C16", "to": "C16" }, "defaults": { "I_z": "20 A" } },
        { "id": "cable.c32", "description": "thick", "connectors": { "from": "C32", "to": "C32" } },
        { "id": "cable.adapter", "connectors": { "from": "C32", "to": "C16" } }
      ] },
    { "id": "wire", "carries": "dc", "parameters": [ { "name": "gauge", "kind": "area", "default": "1 mm2" } ] }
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
/// @return the first error message, or "<no error>".
[[nodiscard]] std::string libraryError(std::string_view from, std::string_view to)
{
    std::string text{ LIBRARY };
    const std::size_t position = text.find(from);
    EXPECT_NE(position, std::string::npos) << from;
    text.replace(position, from.size(), to);
    const auto loaded = gfc::model::addLibrary(Catalog{}, parse(text), "test.json");
    return loaded.has_value() ? std::string{ "<no error>" } : loaded.error().front().message;
}

TEST(LinkTypes, LoadWithTheirVariants)
{
    const Catalog loaded = catalog();
    const auto cable = loaded.findLinkType("cable");
    ASSERT_TRUE(cable.has_value());
    EXPECT_EQ(cable->title, "Cable");
    EXPECT_EQ(cable->library, "test");
    EXPECT_EQ(cable->carries, "ac3");
    EXPECT_FALSE(cable->connectors.has_value());
    EXPECT_EQ(cable->values.size(), 1U);
    EXPECT_EQ(cable->checks.size(), 1U);
    EXPECT_EQ(cable->caption.size(), 2U); // the formula and the text " {max}"
    EXPECT_TRUE(loaded.findLinkType("wire")->caption.empty());
    EXPECT_EQ(cable->findParameter("I_z")->default_text, "16 A");
    EXPECT_FALSE((cable->findParameter("nope")).has_value());

    // A variant shares the formulas of its base and changes title, connectors and defaults.
    const auto c16 = loaded.findLinkType("cable.c16");
    ASSERT_TRUE(c16.has_value());
    EXPECT_EQ(c16->title, "Cable C16");
    EXPECT_EQ(c16->description, "any cable");
    EXPECT_EQ(c16->connectors, (gfc::model::LinkConnectors{ .from = "C16", .to = "C16" }));
    EXPECT_EQ(c16->findParameter("I_z")->default_text, "20 A");
    EXPECT_DOUBLE_EQ(c16->findParameter("I_z")->default_value.value, 20.0);
    EXPECT_EQ(c16->findParameter("length")->default_text, "10 m");
    EXPECT_EQ(c16->values, cable->values);

    // Without a title a variant is called by its id.
    EXPECT_EQ(loaded.findLinkType("cable.c32")->title, "cable.c32");
    EXPECT_EQ(loaded.findLinkType("cable.c32")->description, "thick");
    EXPECT_EQ(loaded.findLinkType("wire")->title, "wire");
    EXPECT_FALSE((loaded.findLinkType("nope")).has_value());
}

TEST(LinkTypes, RejectInvalidDefinitions)
{
    EXPECT_EQ(libraryError(R"("carries": "ac3")", R"("carries": "nope")"), "unknown pin type 'nope'");
    EXPECT_EQ(libraryError(R"("carries": "ac3",)", ""), "missing member 'carries'");
    EXPECT_EQ(libraryError(R"({ "id": "wire")", R"({ "id": "cable")"), "link type 'cable' is already defined");
    EXPECT_EQ(libraryError(R"({ "id": "cable.c32")", R"({ "id": "cable.c16")"), "link type 'cable.c16' is already defined");
    EXPECT_EQ(libraryError(R"({ "id": "cable.c32", )", "{ "), "missing member 'id'");
    EXPECT_EQ(libraryError(R"("name": "length")", R"("name": "S")"), "name 'S' is used twice");
    EXPECT_EQ(libraryError(R"("S / U")", R"("S / V")"), "unknown name 'V'");
    EXPECT_EQ(libraryError(R"("{length} {{max}}")", R"("{width}")"), "unknown name 'width'");
    EXPECT_EQ(libraryError(R"("{length} {{max}}")", R"("{length")"), "unmatched '{' (write '{{' for a literal brace)");
    EXPECT_EQ(libraryError(R"("defaults": { "I_z": "20 A" })", R"("defaults": { "I_y": "20 A" })"),
              "link type 'cable.c16' has no parameter 'I_y'");
    EXPECT_EQ(libraryError(R"("defaults": { "I_z": "20 A" })", R"("defaults": { "I_z": "20 V" })"), "default needs current, got voltage");
    EXPECT_EQ(libraryError(R"("defaults": { "I_z": "20 A" })", R"("defaults": { "I_z": "A" })"), "number expected");
    EXPECT_EQ(libraryError(R"("defaults": { "I_z": "20 A" })", R"("defaults": { "I_z": 20 })"), "expected a string, got number");
    EXPECT_EQ(libraryError(R"({ "from": "C16", "to": "C16" })", R"({ "from": "C16" })"), "missing member 'to'");
    EXPECT_EQ(libraryError(R"({ "from": "C16", "to": "C16" })", R"({ "to": "C16" })"), "missing member 'from'");
    EXPECT_EQ(libraryError(R"("description": "thick",)", R"("colour": "red",)"), "unknown member 'colour'");
    EXPECT_EQ(libraryError(R"("title": "Cable",)", R"("pins": [],)"), "unknown member 'pins'");
}

TEST(LinkTypes, AreUniqueAcrossLibraries)
{
    const auto twice = gfc::model::addLibrary(catalog(),
                                              parse(R"({
      "format": "gfc.library/1",
      "library": { "id": "other", "version": "1.0.0" },
      "link_types": [ { "id": "wire", "carries": "dc" } ]
    })"),
                                              "other.json");
    ASSERT_FALSE(twice.has_value());
    EXPECT_EQ(twice.error().front().message, "link type 'wire' is already defined");
}

constexpr std::string_view FLOW = R"({
  "format": "gfc.flow/1",
  "libraries": ["test"],
  "nodes": [ { "id": "a", "type": "load" }, { "id": "b", "type": "load" }, { "id": "c", "type": "big" },
             { "id": "d", "type": "dc_load" }, { "id": "h", "type": "hub" } ],
  "links": [
    { "from": "a.out", "to": "h.in[0]", "type": "cable.c16", "label": "Feed A", "parameters": { "length": "25 m" } },
    { "from": "b.out", "to": "h.in[1]" },
    { "from": "c.out", "to": "h.in[2]", "type": "cable.adapter" }
  ]
})";

/// @brief Decodes a modified copy of the test flow.
/// @param[in] from  text of FLOW to replace; it must occur.
/// @param[in] to    the replacement.
/// @return the first error message, or "<no error>".
[[nodiscard]] std::string flowError(std::string_view from, std::string_view to)
{
    std::string text{ FLOW };
    const std::size_t position = text.find(from);
    EXPECT_NE(position, std::string::npos) << from;
    text.replace(position, from.size(), to);
    const auto flow = gfc::model::decodeFlow(catalog(), parse(text), "flow.json");
    return flow.has_value() ? std::string{ "<no error>" } : flow.error().front().message;
}

/// @brief Decodes the test flow; errors fail the test.
/// @param[in] loaded  the catalog with the test library.
/// @return the flow; empty after a failure.
[[nodiscard]] Flow flow(const Catalog & loaded)
{
    auto decoded = gfc::model::decodeFlow(loaded, parse(FLOW), "flow.json");
    EXPECT_TRUE(decoded.has_value());
    return decoded.value_or(Flow{});
}

/// @brief Parses a pin reference written as in flow files.
/// @param[in] text  e.g. "h.in[0]".
/// @return the reference.
[[nodiscard]] PinRef pin(std::string_view text)
{
    return gfc::model::parsePinRef(text).value();
}

TEST(LinkTypes, AreDecodedAndEncodedLosslessly)
{
    const Catalog loaded = catalog();
    const Flow decoded = flow(loaded);
    const auto feed = decoded.findLink(pin("h.in[0]"));
    ASSERT_TRUE(feed.has_value());
    EXPECT_TRUE(feed->typed());
    EXPECT_EQ(feed->type, "cable.c16");
    EXPECT_EQ(feed->label, "Feed A");
    EXPECT_DOUBLE_EQ(feed->parameters.at("length").value.value, 25.0);
    EXPECT_FALSE(decoded.findLink(pin("h.in[1]"))->typed());
    EXPECT_FALSE((decoded.findLink(pin("h.dc_in"))).has_value());

    const gfc::data::Value encoded = gfc::model::encodeFlow(loaded, decoded);
    const auto again = gfc::model::decodeFlow(loaded, encoded, "again");
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*again, decoded);
    // A link without a type is written as before: only its pins.
    EXPECT_EQ(encoded.find("links")->asArray()->at(1).asObject()->size(), 2U);
}

TEST(LinkTypes, AreCheckedWhenAFlowIsDecoded)
{
    EXPECT_EQ(flowError(R"("type": "cable.c16")", R"("type": "nope")"), "unknown link type 'nope'");
    EXPECT_EQ(flowError(R"("type": "cable.c16")", R"("type": "wire")"), "link type 'wire' carries dc, the pins carry ac3");
    EXPECT_EQ(flowError(R"("type": "cable.adapter")", R"("type": "cable.c16")"), "connectors do not fit: C16 into C32");
    EXPECT_EQ(flowError(R"("type": "cable.adapter")", R"("type": "cable.c32")"), "connectors do not fit: C32 into C16");
    EXPECT_EQ(flowError(R"(, "type": "cable.adapter")", ""), "connectors do not fit: C32 into C16");
    EXPECT_EQ(flowError(R"("length": "25 m")", R"("length": "25 V")"), "parameter 'length' needs length, got voltage");
    EXPECT_EQ(flowError(R"("length": "25 m")", R"("width": "25 m")"), "link type 'cable.c16' has no parameter 'width'");
    EXPECT_EQ(
        flowError(R"({ "from": "b.out", "to": "h.in[1]" })", R"({ "from": "b.out", "to": "h.in[1]", "parameters": { "length": "1 m" } })"),
        "a link without a type has no parameters");
    EXPECT_EQ(flowError(R"("label": "Feed A")", R"("label": 5)"), "expected a string, got number");
    EXPECT_EQ(flowError(R"(, "type": "cable.c16")", ""), "a link without a type has no parameters");
}

TEST(LinkTypes, AddTheirLibraryToTheFlow)
{
    const auto both = gfc::model::addLibrary(catalog(),
                                             parse(R"({"format": "gfc.library/1", "library": {"id": "cables", "version": "1.0.0"},
        "link_types": [{"id": "other_cable", "carries": "ac3"}]})"),
                                             "cables.json");
    ASSERT_TRUE(both.has_value());
    const Flow plain = flow(*both);
    ASSERT_EQ(plain.libraries, std::vector<std::string>{ "test" });
    const std::vector<std::string> expected{ "test", "cables" };

    EXPECT_EQ(gfc::model::setLinkType(*both, plain, pin("h.in[0]"), "other_cable")->libraries, expected);

    Link link = *plain.findLink(pin("h.in[1]"));
    link.type = "other_cable";
    const Flow unlinked = gfc::model::disconnect(plain, link.to).value();
    EXPECT_EQ(gfc::model::connect(*both, unlinked, link)->libraries, expected);
}

TEST(LinkTypes, CanBeSetChangedAndRemoved)
{
    const Catalog loaded = catalog();
    Flow edited = flow(loaded);

    // Changing the type keeps the parameters the new type has (the length) and the label.
    edited = gfc::model::setLinkType(loaded, edited, pin("h.in[0]"), "cable").value();
    EXPECT_EQ(edited.findLink(pin("h.in[0]"))->type, "cable");
    EXPECT_EQ(edited.findLink(pin("h.in[0]"))->label, "Feed A");
    EXPECT_EQ(edited.findLink(pin("h.in[0]"))->parameters.at("length").text, "25 m");

    // Removing the type removes the parameters.
    edited = gfc::model::setLinkType(loaded, edited, pin("h.in[0]"), "").value();
    EXPECT_FALSE(edited.findLink(pin("h.in[0]"))->typed());
    EXPECT_TRUE(edited.findLink(pin("h.in[0]"))->parameters.empty());

    // A plain link gets a type.
    edited = gfc::model::setLinkType(loaded, edited, pin("h.in[1]"), "cable.c16").value();
    EXPECT_EQ(edited.findLink(pin("h.in[1]"))->type, "cable.c16");

    EXPECT_EQ(gfc::model::setLinkType(loaded, edited, pin("h.in[1]"), "nope").error(), "unknown link type 'nope'");
    EXPECT_EQ(gfc::model::setLinkType(loaded, edited, pin("h.in[1]"), "wire").error(), "link type 'wire' carries dc, the pins carry ac3");
    EXPECT_EQ(gfc::model::setLinkType(loaded, edited, pin("h.in[2]"), "cable.c32").error(), "connectors do not fit: C32 into C16");
    // Without the adapter, the pins' own connectors would not fit.
    EXPECT_EQ(gfc::model::setLinkType(loaded, edited, pin("h.in[2]"), "").error(), "connectors do not fit: C32 into C16");
    EXPECT_EQ(gfc::model::setLinkType(loaded, edited, pin("h.dc_in"), "wire").error(), "no link ends at 'h.dc_in[0]'");

    // A link whose node is gone cannot be retyped.
    Flow broken = edited;
    std::erase_if(broken.nodes,
                  [](const gfc::model::Node & node)
                  {
                      return node.id == "b";
                  });
    EXPECT_EQ(gfc::model::setLinkType(loaded, broken, pin("h.in[1]"), "cable").error(), "unknown node 'b'");
}

TEST(LinkTypes, DropAParameterTheNewTypeRefuses)
{
    // Another link type for ac3 pins whose "length" is no length.
    std::string text{ LIBRARY };
    const std::string_view wire = R"("carries": "dc", "parameters": [ { "name": "gauge", "kind": "area", "default": "1 mm2" } ])";
    text.replace(text.find(wire),
                 wire.size(),
                 R"("carries": "ac3", "parameters": [ { "name": "length", "kind": "current", "default": "1 A" } ])");
    const Catalog loaded = gfc::model::addLibrary(Catalog{}, parse(text), "test.json").value();

    const Flow edited = gfc::model::setLinkType(loaded, flow(loaded), pin("h.in[0]"), "wire").value();

    EXPECT_EQ(edited.findLink(pin("h.in[0]"))->type, "wire");
    EXPECT_TRUE(edited.findLink(pin("h.in[0]"))->parameters.empty()); // "25 m" is no current
}

TEST(LinkTypes, ParametersCanBeSet)
{
    const Catalog loaded = catalog();
    Flow edited = flow(loaded);
    edited = gfc::model::setLinkParameter(loaded, edited, pin("h.in[0]"), { .name = "length", .text = "50 m" }).value();
    EXPECT_DOUBLE_EQ(edited.findLink(pin("h.in[0]"))->parameters.at("length").value.value, 50.0);
    EXPECT_EQ(gfc::model::setLinkParameter(loaded, edited, pin("h.in[0]"), { .name = "length", .text = "5 A" }).error(),
              "parameter 'length' needs length, got current");
    EXPECT_EQ(gfc::model::setLinkParameter(loaded, edited, pin("h.in[0]"), { .name = "x", .text = "5 m" }).error(),
              "link type 'cable.c16' has no parameter 'x'");
    EXPECT_EQ(gfc::model::setLinkParameter(loaded, edited, pin("h.in[1]"), { .name = "length", .text = "5 m" }).error(),
              "a link without a type has no parameters");
    EXPECT_EQ(gfc::model::setLinkParameter(loaded, edited, pin("h.dc_in"), { .name = "length", .text = "5 m" }).error(),
              "no link ends at 'h.dc_in[0]'");
    // A type that is no longer loaded cannot take parameters.
    EXPECT_EQ(gfc::model::setLinkParameter(Catalog{}, edited, pin("h.in[0]"), { .name = "length", .text = "5 m" }).error(),
              "unknown link type 'cable.c16'");
}

TEST(LinkTypes, ThatFitALinkAreListed)
{
    const Catalog loaded = catalog();
    const Flow decoded = flow(loaded);
    // An untagged output into a C16 input: every ac3 type whose input end fits (an untagged pin takes any connector).
    EXPECT_EQ(gfc::model::fittingLinkTypes(loaded, decoded, pin("h.in[0]")),
              (std::vector<std::string>{ "cable", "cable.c16", "cable.adapter" }));
    // A C32 output into a C16 input: only the adapter.
    EXPECT_EQ(gfc::model::fittingLinkTypes(loaded, decoded, pin("h.in[2]")), (std::vector<std::string>{ "cable.adapter" }));
    EXPECT_TRUE(gfc::model::fittingLinkTypes(loaded, decoded, pin("h.dc_in")).empty());
    EXPECT_TRUE(gfc::model::fittingLinkTypes(Catalog{}, decoded, pin("h.in[0]")).empty());
}

TEST(LinkTypes, TravelWithConnectedLinks)
{
    const Catalog loaded = catalog();
    Flow edited = flow(loaded);
    edited = gfc::model::disconnect(edited, pin("h.in[0]")).value();
    const Link typed{ .from = pin("a.out"), .to = pin("h.in[0]"), .type = "cable", .label = {}, .parameters = {} };
    edited = gfc::model::connect(loaded, edited, typed).value();
    EXPECT_EQ(edited.findLink(pin("h.in[0]"))->type, "cable");
    // The type is checked before the pins are found taken.
    const Link wrong{ .from = pin("a.out"), .to = pin("h.in[0]"), .type = "wire", .label = {}, .parameters = {} };
    EXPECT_EQ(gfc::model::connect(loaded, edited, wrong).error(), "link type 'wire' carries dc, the pins carry ac3");
}

TEST(LinkTypes, MoveWithTheirEnds)
{
    const Catalog loaded = catalog();
    Flow edited = gfc::model::disconnect(flow(loaded), pin("h.in[1]")).value();
    Link moved = *edited.findLink(pin("h.in[0]"));
    moved.to = pin("h.in[1]");

    edited = gfc::model::reconnect(loaded, edited, pin("h.in[0]"), moved).value();

    EXPECT_FALSE(edited.findLink(pin("h.in[0]")).has_value());
    const Link & first = edited.links.front(); // keeps its place
    EXPECT_EQ(first.to, pin("h.in[1]"));
    EXPECT_EQ(first.type, "cable.c16");
    EXPECT_EQ(first.label, "Feed A");
    EXPECT_EQ(first.parameters.at("length").text, "25 m");

    // The same rules as for a new link; a refused move leaves the flow as it was.
    Link into_itself = first;
    into_itself.from = pin("h.out");
    EXPECT_EQ(gfc::model::reconnect(loaded, edited, pin("h.in[1]"), into_itself).error(), "linking 'h' to 'h' would create a cycle");
    Link taken = first;
    taken.to = pin("h.in[2]");
    EXPECT_TRUE(gfc::model::reconnect(loaded, edited, pin("h.in[1]"), taken).error().contains("already"));
    EXPECT_EQ(gfc::model::reconnect(loaded, edited, pin("h.dc_in"), first).error(), "no link ends at 'h.dc_in[0]'");
}

} // namespace
