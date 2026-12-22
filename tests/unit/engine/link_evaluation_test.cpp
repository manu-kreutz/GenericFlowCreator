#include <gtest/gtest.h>

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.io.json;
import gfc.model;

namespace {

/// A library whose link type computes a current from what travels over the link and checks it.
constexpr std::string_view LIBRARY = R"~({
  "format": "gfc.library/1",
  "library": { "id": "test", "version": "1" },
  "pin_types": [ { "id": "dc", "fields": [ { "name": "P", "kind": "power" } ] } ],
  "node_types": [
    { "id": "load",
      "parameters": [ { "name": "P", "kind": "power", "default": "1 kW" }, { "name": "U", "kind": "voltage", "default": "230 V" } ],
      "pins": [ { "name": "out", "direction": "output", "type": "dc" } ],
      "outputs": { "out.P": "P * (U / U)" } },
    { "id": "sink", "pins": [ { "name": "in", "direction": "input", "type": "dc", "count": 2 } ] }
  ],
  "link_types": [
    { "id": "wire", "title": "Wire", "carries": "dc",
      "parameters": [ { "name": "U", "kind": "voltage", "default": "100 V" }, { "name": "I_max", "kind": "current", "default": "16 A" } ],
      "values": [ { "name": "I", "kind": "current", "formula": "P / U" } ],
      "checks": [ { "condition": "I <= I_max", "message": "{I} exceeds {I_max}" },
                  { "condition": "I > 0 A", "severity": "warning", "message": "no current" } ],
      "caption": "{U}, {I}" },
    { "id": "fuse", "carries": "dc",
      "parameters": [ { "name": "U", "kind": "voltage", "default": "0 V" } ],
      "checks": [ { "condition": "P / U < 1 A", "message": "blown" } ] }
  ]
})~";

/// @brief Loads the test library and a flow of two loads that feed a sink over wires.
/// @param[in] links  the "links" member of the flow.
/// @return the catalog and the flow; errors fail the test.
[[nodiscard]] std::pair<gfc::model::Catalog, gfc::model::Flow> load(std::string_view links)
{
    const auto parse = [](std::string_view text)
    {
        return gfc::io::json::Json::parse(text, "test").value();
    };
    auto catalog = gfc::model::addLibrary({}, parse(LIBRARY), "test.json");
    EXPECT_TRUE(catalog.has_value());
    const std::string flow_text = std::format(R"({{
      "format": "gfc.flow/1", "libraries": ["test"],
      "nodes": [ {{ "id": "a", "type": "load", "parameters": {{ "P": "2 kW" }} }}, {{ "id": "b", "type": "load" }},
                 {{ "id": "s", "type": "sink" }} ],
      "links": {} }})",
                                              links);
    auto flow = gfc::model::decodeFlow(catalog.value_or(gfc::model::Catalog{}), parse(flow_text), "flow.json");
    EXPECT_TRUE(flow.has_value());
    return { catalog.value_or(gfc::model::Catalog{}), flow.value_or(gfc::model::Flow{}) };
}

/// @brief Parses a pin reference written as in flow files.
/// @param[in] text  e.g. "s.in[0]".
/// @return the reference.
[[nodiscard]] gfc::model::PinRef pin(std::string_view text)
{
    return gfc::model::parsePinRef(text).value();
}

TEST(LinkEvaluation, ComputesValuesAndChecksOfTypedLinks)
{
    const auto [catalog, flow] = load(R"([ { "from": "a.out", "to": "s.in[0]", "type": "wire" },
                                           { "from": "b.out", "to": "s.in[1]" } ])");
    const auto evaluation = gfc::engine::evaluate(catalog, flow);
    ASSERT_TRUE(evaluation.has_value());
    // Only the link with a type has a result.
    ASSERT_EQ(evaluation->links.size(), 1U);
    const gfc::engine::LinkResult wire = evaluation->findLink(pin("s.in[0]")).value();
    EXPECT_TRUE(wire.complete());
    EXPECT_EQ(wire.link, "a.out -> s.in[0]");
    EXPECT_EQ(wire.type, "wire");
    EXPECT_EQ(wire.caption, "100 V, 20 A");
    ASSERT_EQ(wire.values.size(), 1U);
    EXPECT_DOUBLE_EQ(wire.values.front().value.elements.front(), 20.0);
    ASSERT_EQ(wire.checks.size(), 2U);
    EXPECT_FALSE(wire.checks.front().passed);
    EXPECT_EQ(wire.checks.front().message, "20 A exceeds 16 A");
    EXPECT_TRUE(wire.checks.back().passed);
    EXPECT_FALSE((evaluation->findLink(pin("s.in[1]"))).has_value());
}

TEST(LinkEvaluation, UsesTheLinksOwnParameters)
{
    const auto [catalog, flow] = load(R"([ { "from": "a.out", "to": "s.in[0]", "type": "wire", "parameters": { "U": "400 V" } } ])");
    const auto evaluation = gfc::engine::evaluate(catalog, flow);
    ASSERT_TRUE(evaluation.has_value());
    const gfc::engine::LinkResult & wire = evaluation->links.front();
    EXPECT_DOUBLE_EQ(wire.values.front().value.elements.front(), 5.0);
    EXPECT_TRUE(wire.checks.front().passed);
}

TEST(LinkEvaluation, ReportsACheckWhoseConditionFails)
{
    const auto [catalog, flow] = load(R"([ { "from": "a.out", "to": "s.in[0]", "type": "fuse" } ])");
    const auto evaluation = gfc::engine::evaluate(catalog, flow);
    ASSERT_TRUE(evaluation.has_value());
    const gfc::engine::LinkResult & fuse = evaluation->links.front();
    EXPECT_FALSE(fuse.complete());
    EXPECT_TRUE(fuse.checks.empty());
    ASSERT_EQ(fuse.diagnostics.size(), 1U);
    EXPECT_EQ(fuse.diagnostics.front().location.pointer, "/checks");
    EXPECT_TRUE(fuse.diagnostics.front().message.starts_with("check 'P / U < 1 A': ")) << fuse.diagnostics.front().message;
}

TEST(LinkEvaluation, ReportsWhatCannotBeComputed)
{
    // Node a fails (0 V / 0 V), so nothing arrives over its link.
    auto [catalog, flow] = load(R"([ { "from": "a.out", "to": "s.in[0]", "type": "wire" },
                                     { "from": "b.out", "to": "s.in[1]", "type": "wire", "parameters": { "U": "0 V" } } ])");
    flow = gfc::model::setParameter(catalog, flow, "a", { .name = "U", .text = "0 V" }).value();
    const auto evaluation = gfc::engine::evaluate(catalog, flow);
    ASSERT_TRUE(evaluation.has_value());
    const gfc::engine::LinkResult starved = evaluation->findLink(pin("s.in[0]")).value();
    EXPECT_FALSE(starved.complete());
    EXPECT_EQ(starved.diagnostics.front().message, "nothing arrives over the link: node 'a' could not be evaluated");
    EXPECT_EQ(starved.diagnostics.front().location.source, "a.out -> s.in[0]");

    // A value of the link fails (division by zero): no checks are evaluated.
    const gfc::engine::LinkResult failed = evaluation->findLink(pin("s.in[1]")).value();
    EXPECT_FALSE(failed.complete());
    EXPECT_EQ(failed.diagnostics.front().location.pointer, "/values/I");
    EXPECT_TRUE(failed.checks.empty());
    // The caption shows what could be computed.
    EXPECT_EQ(failed.caption, "0 V, ?");

    // A type that is no longer loaded.
    const auto unloaded =
        gfc::engine::evaluate(gfc::model::Catalog{ .registry = catalog.registry, .index_sets = {}, .libraries = {} }, flow);
    ASSERT_TRUE(unloaded.has_value());
    EXPECT_EQ(unloaded->links.front().diagnostics.front().message, "unknown link type 'wire'");
    // Without the library the pins cannot be resolved, so the group index is not written.
    EXPECT_EQ(unloaded->links.front().link, "a.out -> s.in");
}

TEST(LinkEvaluation, ChecksTheCablesOfTheFestival)
{
    const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
    const std::vector<std::filesystem::path> paths{ GFC_EXAMPLES_DIR "/power" };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    ASSERT_TRUE(workspace.diagnostics.empty());
    const auto & [path, flow] = workspace.flows.front();
    const auto evaluation = gfc::engine::evaluate(workspace.catalog, flow);
    ASSERT_TRUE(evaluation.has_value());
    EXPECT_EQ(evaluation->links.size(), 8U);

    // The food court feed: 75 m of 5G4 for up to 28 A drops too much voltage, but carries the current.
    const gfc::engine::LinkResult feed = evaluation->findLink(pin("main.outlets[1]")).value();
    EXPECT_TRUE(feed.complete());
    const auto is_failed = [](const gfc::engine::CheckOutcome & check)
    {
        return !check.passed;
    };
    const auto failed = feed.checks | std::views::filter(is_failed) | std::ranges::to<std::vector>();
    ASSERT_EQ(failed.size(), 1U);
    EXPECT_EQ(failed.front().severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(failed.front().message, "voltage drop of 7.831 % exceeds 3 %");

    // A balanced load has no neutral current; the stage feed passes every check.
    const gfc::engine::LinkResult stage = evaluation->findLink(pin("main.outlets[0]")).value();
    const auto neutral = std::ranges::find(stage.values, std::string_view{ "I_N" }, &gfc::engine::NamedValue::name);
    ASSERT_NE(neutral, stage.values.end());
    EXPECT_NEAR(neutral->value.elements.front(), 0.0, 1e-6);
    EXPECT_TRUE(std::ranges::all_of(stage.checks, &gfc::engine::CheckOutcome::passed));
}

} // namespace
