#include <gtest/gtest.h>

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.expr;
import gfc.io.json;
import gfc.model;

namespace {

/// @brief Loads the festival example and expects it to load without diagnostics.
/// @return the workspace with the power library and the festival flow.
[[nodiscard]] gfc::app::Workspace festival()
{
    const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
    const std::vector<std::filesystem::path> paths{ GFC_EXAMPLES_DIR };
    gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    EXPECT_TRUE(workspace.diagnostics.empty());
    EXPECT_EQ(workspace.flows.size(), 1U);
    return workspace;
}

/// @brief Finds a computed value of a node.
/// @param[in] result  the evaluation result of the node.
/// @param[in] name    the value name.
/// @pre The value exists.
/// @return the value called @p name.
[[nodiscard]] const gfc::engine::NamedValue & value(const gfc::engine::NodeResult & result, std::string_view name)
{
    return *std::ranges::find(result.values, name, &gfc::engine::NamedValue::name);
}

TEST(Engine, EvaluatesTheFestival)
{
    const auto workspace = festival();
    const auto & [path, flow] = workspace.flows.front();
    const auto evaluation = gfc::engine::evaluate(workspace.catalog, flow);
    ASSERT_TRUE(evaluation.has_value());

    const gfc::engine::NodeResult food = evaluation->find("food").value();
    EXPECT_TRUE(food.complete());
    EXPECT_EQ(value(food, "P").value.elements, (std::vector<double>{ 6000.0, 5000.0, 2000.0 }));
    EXPECT_NEAR(value(food, "I").value.elements.at(0), ((2000.0 / 0.95) + 2500.0 + (1500.0 / 0.8)) / 230.0, 1e-9);
    ASSERT_EQ(food.checks.size(), 3U);
    EXPECT_TRUE(food.checks.at(0).passed);
    EXPECT_FALSE(food.checks.at(1).passed);
    EXPECT_EQ(food.checks.at(1).severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(food.checks.at(1).message, "phase imbalance of 4 kW exceeds 3 kW");

    const gfc::engine::NodeResult generator = evaluation->find("gen").value();
    EXPECT_NEAR(value(generator, "S_total").value.elements.front(),
                (3.0 * ((3000.0 / 0.9) + (2000.0 / 0.95))) + ((6000.0 / 0.95) + 2500.0 + 3000.0 + (1500.0 / 0.8)),
                1e-6);
    EXPECT_EQ(gfc::engine::formatValue(value(food, "P").type, value(food, "P").value, workspace.catalog), "[L1 6 kW, L2 5 kW, L3 2 kW]");
    EXPECT_FALSE((evaluation->find("nope")).has_value());
}

/// @brief Evaluates the festival after changing the simultaneity factor of its food court distributor.
/// @param[in] factor  the factor, e.g. "0.5".
/// @return the results of all nodes and links.
[[nodiscard]] gfc::engine::Evaluation festivalWithFactor(std::string_view factor)
{
    const auto workspace = festival();
    const gfc::model::ParameterInput simultaneity{ .name = "f_simultaneity", .text = std::string{ factor } };
    const auto edited = gfc::model::setParameter(workspace.catalog, workspace.flows.front().second, "food", simultaneity);
    return gfc::engine::evaluate(workspace.catalog, edited.value()).value();
}

TEST(Engine, SimultaneityFactorLowersTheDemandButNotBelowTheLargestLoad)
{
    const auto evaluation = festivalWithFactor("0.5");
    const gfc::engine::NodeResult food = evaluation.find("food").value();
    EXPECT_EQ(value(food, "P_connected").value.elements, (std::vector<double>{ 6000.0, 5000.0, 2000.0 }));
    // L1: half of 6 kW. L2: food stand B alone draws 3 kW. L3: food stand A alone draws 2 kW.
    EXPECT_EQ(value(food, "P").value.elements, (std::vector<double>{ 3000.0, 3000.0, 2000.0 }));
    // The main distributor plans with the lowered demand; the stage adds 5 kW per phase.
    EXPECT_EQ(value(evaluation.find("main").value(), "P").value.elements, (std::vector<double>{ 8000.0, 8000.0, 7000.0 }));
    // The factor does not hide that the connected loads are spread unevenly.
    EXPECT_EQ(food.checks.at(1).message, "phase imbalance of 4 kW exceeds 3 kW");
}

TEST(Engine, RejectsASimultaneityFactorOutOfRange)
{
    EXPECT_TRUE(festivalWithFactor("100 %").find("food")->checks.back().passed);
    EXPECT_EQ(festivalWithFactor("0").find("food")->checks.back().message, "simultaneity factor 0 must be in (0, 1]");
    EXPECT_FALSE(festivalWithFactor("1.1").find("food")->checks.back().passed);
}

TEST(Engine, EvaluatesADistributorWithoutLoads)
{
    const auto workspace = festival();
    const std::string text = R"({"format": "gfc.flow/1", "libraries": ["power.events"], "nodes": [
        {"id": "d", "type": "distributor.sub_32a"}], "links": []})";
    const auto document = gfc::io::json::format().parse(text, "empty.json");
    const auto flow = gfc::model::decodeFlow(workspace.catalog, document.value(), "empty.json");
    const gfc::engine::NodeResult result = gfc::engine::evaluate(workspace.catalog, flow.value())->find("d").value();
    EXPECT_TRUE(result.complete());
    EXPECT_EQ(value(result, "P").value.elements, (std::vector<double>{ 0.0, 0.0, 0.0 }));
}

/// @brief Checks the phase current of a 32 A distributor with three consumers.
/// @param[in] third_load  the load of the third consumer per phase; 4576 W give exactly 32 A.
/// @return true if the current does not exceed the rating.
[[nodiscard]] bool withinRating(std::string_view third_load)
{
    const auto workspace = festival();
    const std::string text = std::format(R"({{"format": "gfc.flow/1", "libraries": ["power.events"], "nodes": [
        {{"id": "d", "type": "distributor.sub_32a"}},
        {{"id": "a", "type": "consumer.three_phase", "parameters": {{"P_phase": "664 W"}}}},
        {{"id": "b", "type": "consumer.three_phase", "parameters": {{"P_phase": "1752 W"}}}},
        {{"id": "c", "type": "consumer.three_phase", "parameters": {{"P_phase": "{}"}}}}],
      "links": [{{"from": "a.supply", "to": "d.outlets[0]"}}, {{"from": "b.supply", "to": "d.outlets[1]"}},
        {{"from": "c.supply", "to": "d.outlets[2]"}}]}})",
                                         third_load);
    const auto document = gfc::io::json::format().parse(text, "limit.json");
    const auto flow = gfc::model::decodeFlow(workspace.catalog, document.value(), "limit.json");
    const auto evaluation = gfc::engine::evaluate(workspace.catalog, flow.value());
    return evaluation->find("d")->checks.at(0).passed;
}

TEST(Engine, AcceptsALoadExactlyAtTheRating)
{
    EXPECT_TRUE(withinRating("4576 W")); // the rounded sum is a little above 32 A
    EXPECT_FALSE(withinRating("4577 W"));
}

TEST(Engine, ReportsFailedChecksAfterAnEdit)
{
    const auto workspace = festival();
    const auto overloaded =
        gfc::model::setParameter(workspace.catalog, workspace.flows.front().second, "coffee", { .name = "P", .text = "8 kW" });
    ASSERT_TRUE(overloaded.has_value());
    const auto evaluation = gfc::engine::evaluate(workspace.catalog, *overloaded);
    const gfc::engine::NodeResult food = evaluation->find("food").value();
    EXPECT_FALSE(food.checks.at(0).passed);
    EXPECT_EQ(food.checks.at(0).severity, gfc::core::Severity::ERROR);
    EXPECT_EQ(food.checks.at(0).message, "phase current 52.09 A exceeds the rating of 32 A");
}

// Found by the edit_session fuzz target: with cos_phi = 0 the sound system computes supply.P but not
// supply.S. Its outputs are published all or nothing, and every node downstream reports the missing
// input instead of a total without the sound system (an important note for the editor).
TEST(Engine, ReportsInputsOfNodesThatFailed)
{
    const auto workspace = festival();
    const auto edited =
        gfc::model::setParameter(workspace.catalog, workspace.flows.front().second, "sound", { .name = "cos_phi", .text = "0" });
    ASSERT_TRUE(edited.has_value());
    const auto evaluation = gfc::engine::evaluate(workspace.catalog, *edited);
    ASSERT_TRUE(evaluation.has_value());

    const gfc::engine::NodeResult sound = evaluation->find("sound").value();
    EXPECT_FALSE(sound.complete());
    EXPECT_FALSE(sound.diagnostics.empty());

    const gfc::engine::NodeResult stage = evaluation->find("stage").value();
    EXPECT_FALSE(stage.complete());
    ASSERT_EQ(stage.diagnostics.size(), 1U);
    EXPECT_EQ(stage.diagnostics.front().message, "input 'outlets[0]' is not available: node 'sound' could not be evaluated");
    EXPECT_EQ(stage.diagnostics.front().location.pointer, "/inputs/outlets[0]");

    EXPECT_EQ(evaluation->find("main").value().diagnostics.front().message,
              "input 'outlets[0]' is not available: node 'stage' could not be evaluated");
    EXPECT_EQ(evaluation->find("gen").value().diagnostics.front().message,
              "input 'outlets[0]' is not available: node 'main' could not be evaluated");
    EXPECT_TRUE(evaluation->find("food").value().complete());
    EXPECT_TRUE(evaluation->find("light").value().complete());
}

/// @brief Evaluates the checks of the festival after changing it.
/// @param[in] checks     the checks, instead of those of the example.
/// @param[in] parameter  a parameter of the sound system.
/// @return the results of the checks.
[[nodiscard]] gfc::engine::FlowResult festivalChecks(std::vector<gfc::model::FlowCheck> checks,
                                                     const gfc::model::ParameterInput & parameter)
{
    const auto workspace = festival();
    gfc::model::Flow flow = gfc::model::setParameter(workspace.catalog, workspace.flows.front().second, "sound", parameter).value();
    flow.checks = std::move(checks);
    return gfc::engine::evaluate(workspace.catalog, flow).value().flow;
}

/// @brief A parameter of the sound system with its value in the example.
/// @return the parameter.
[[nodiscard]] gfc::model::ParameterInput unchanged()
{
    return { .name = "cos_phi", .text = "0.9" };
}

TEST(FlowChecks, PassInTheExample)
{
    const auto workspace = festival();
    const auto evaluation = gfc::engine::evaluate(workspace.catalog, workspace.flows.front().second);
    ASSERT_TRUE(evaluation.has_value());
    ASSERT_EQ(evaluation->flow.checks.size(), 2U);
    EXPECT_TRUE(std::ranges::all_of(evaluation->flow.checks, &gfc::engine::CheckOutcome::passed));
    EXPECT_TRUE(evaluation->flow.diagnostics.empty());
}

TEST(FlowChecks, SeeParametersValuesAndOutputFieldsOfAllNodes)
{
    const std::string message = "{sum(food.P) + sum(stage.P)}, {main.I_rated}, {sound.supply.P[L2]}, {sound.cos_phi}";
    const auto result = festivalChecks(
        {
            { .condition = "sum(main.P) != sum(food.P) + sum(stage.P)", .message = message },
            { .condition = "food.supply.P[L2] == 5 kW and sum(positions(phases)) == 6", .message = "x" },
        },
        unchanged());
    EXPECT_TRUE(result.diagnostics.empty());
    ASSERT_EQ(result.checks.size(), 2U);
    EXPECT_FALSE(result.checks.front().passed);
    EXPECT_EQ(result.checks.front().message, "28 kW, 125 A, 3 kW, 0.9");
    EXPECT_TRUE(result.checks.back().passed);
}

TEST(FlowChecks, ReportNodesThatCouldNotBeEvaluated)
{
    const auto result = festivalChecks(
        {
            { .condition = "sum(main.P) <= 40 kW", .message = "x" },
            { .condition = "sound.cos_phi > 0", .message = "{sum(main.P)} is not known, {sum(food.P)} is" },
        },
        { .name = "cos_phi", .text = "0" });
    ASSERT_EQ(result.diagnostics.size(), 1U);
    EXPECT_EQ(gfc::core::format(result.diagnostics.front()),
              "/checks/0/condition:5: error: check 'sum(main.P) <= 40 kW': node 'main' could not be evaluated");
    ASSERT_EQ(result.checks.size(), 1U); // a parameter has a value also if the node could not be evaluated
    EXPECT_EQ(result.checks.front().message, "? is not known, 13 kW is");
}

TEST(FlowChecks, ReportFormulasThatDoNotFitAndFailedArithmetic)
{
    const auto result = festivalChecks(
        {
            { .condition = "sum(bar.P) <= 1 kW", .message = "x" },
            { .condition = "1 / (main.I_rated / 1 A - 125) > 0", .message = "x" },
        },
        unchanged());
    EXPECT_TRUE(result.checks.empty());
    ASSERT_EQ(result.diagnostics.size(), 2U);
    EXPECT_EQ(result.diagnostics.front().message, "check 'sum(bar.P) <= 1 kW': node 'bar' does not exist");
    EXPECT_EQ(result.diagnostics.back().message, "check '1 / (main.I_rated / 1 A - 125) > 0': division by zero");
}

constexpr std::string_view LIBRARY = R"({
  "format": "gfc.library/1",
  "library": { "id": "t", "version": "1.0.0" },
  "pin_types": [ { "id": "num", "fields": [ { "name": "v", "kind": "power" } ] } ],
  "node_types": [
    { "id": "src", "parameters": [ { "name": "P", "kind": "power", "default": "1 W" } ],
      "pins": [ { "name": "out", "direction": "output", "type": "num" } ], "outputs": { "out.v": "P" } },
    { "id": "bad_out", "pins": [ { "name": "out", "direction": "output", "type": "num" } ], "outputs": { "out.v": "1 W / 0" } },
    { "id": "sink",
      "pins": [ { "name": "in", "direction": "input", "type": "num" } ],
      "values": [ { "name": "ratio", "formula": "in.v / 1 W" } ],
      "checks": [ { "condition": "ratio < 0", "severity": "info", "message": "{ratio} {1 / 0} {ratio < 0}" },
                  { "condition": "1 / 0 > 1", "message": "never" } ] }
  ]
})";

TEST(Engine, ReportsEvaluationErrorsPerNode)
{
    const auto document = gfc::io::json::Json::parse(LIBRARY, "t");
    const auto catalog = gfc::model::addLibrary(gfc::model::Catalog{}, *document, "t");
    ASSERT_TRUE(catalog.has_value());

    gfc::model::Flow flow;
    for (const auto & [id, type] : {
             std::pair{ "s", "src" },
             { "b", "bad_out" },
             { "k", "sink" },
             { "k2", "sink" },
             { "lonely", "sink" },
         })
    {
        flow = *gfc::model::addNode(*catalog, flow, { .id = id, .type = type, .label = {}, .parameters = {} });
    }
    flow = *gfc::model::connect(*catalog,
                                flow,
                                {
                                    .from = { .node = "s", .pin = "out", .index = 0 },
                                    .to = { .node = "k", .pin = "in", .index = 0 },
                                    .type = {},
                                    .label = {},
                                    .parameters = {},
                                });
    flow = *gfc::model::connect(*catalog,
                                flow,
                                {
                                    .from = { .node = "b", .pin = "out", .index = 0 },
                                    .to = { .node = "k2", .pin = "in", .index = 0 },
                                    .type = {},
                                    .label = {},
                                    .parameters = {},
                                });
    flow.nodes.push_back({ .id = "ghost", .type = "vanished", .label = {}, .parameters = {} });

    const auto evaluation = gfc::engine::evaluate(*catalog, flow);
    ASSERT_TRUE(evaluation.has_value());

    const gfc::engine::NodeResult sink = evaluation->find("k").value();
    EXPECT_FALSE(sink.complete());
    ASSERT_EQ(sink.checks.size(), 1U);
    EXPECT_FALSE(sink.checks.front().passed);
    EXPECT_EQ(sink.checks.front().message, "1 ? false");
    EXPECT_EQ(sink.diagnostics.front().message, "check '1 / 0 > 1': division by zero");

    EXPECT_EQ(evaluation->find("b")->diagnostics.front().message, "out.v: division by zero");
    // Linked to a node that failed: names the cause. Not linked at all ("lonely"): the formula reports it.
    EXPECT_EQ(evaluation->find("k2")->diagnostics.front().message, "input 'in[0]' is not available: node 'b' could not be evaluated");
    EXPECT_EQ(evaluation->find("lonely")->diagnostics.front().message, "ratio: 'in.v' has no value");
    EXPECT_EQ(evaluation->find("ghost")->diagnostics.front().message, "unknown node type 'vanished'");

    flow.links.push_back({
        .from = { .node = "k", .pin = "in", .index = 0 },
        .to = { .node = "s", .pin = "out", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
    });
    EXPECT_EQ(gfc::engine::evaluate(*catalog, flow).error(), "the links contain a cycle");
}

TEST(Engine, FormatsValues)
{
    const gfc::model::Catalog catalog;
    EXPECT_EQ(gfc::engine::formatValue(gfc::expr::booleanType(), { { 1.0 } }, catalog), "true");
    EXPECT_EQ(gfc::engine::formatValue(gfc::expr::booleanType(), { {} }, catalog), "?");
    gfc::expr::Type vector = gfc::expr::booleanType();
    vector.index_set = "unknown";
    vector.size = 2;
    EXPECT_EQ(gfc::engine::formatValue(vector, { { 0.0, 1.0 } }, catalog), "[false, true]");
}

TEST(Engine, FormatsVectorCorners)
{
    gfc::model::Catalog catalog;
    catalog.index_sets.emplace("two", std::vector<std::string>{ "A" });
    gfc::expr::Type vector = gfc::expr::quantityType(catalog.registry, *catalog.registry.findKind("power"));
    vector.index_set = "two";
    vector.size = 2;
    EXPECT_EQ(gfc::engine::formatValue(vector, { { 1.0, 2.0 } }, catalog), "[A 1 W, 2 W]");
    EXPECT_EQ(gfc::engine::formatValue(vector, { { 1.0 } }, catalog), "1 W");
    EXPECT_EQ(gfc::engine::formatValue(vector, { {} }, catalog), "[]");
}

} // namespace
