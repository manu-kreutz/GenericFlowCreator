#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.engine;
import gfc.io.json;
import gfc.model;
import gfc.ui;

namespace {

using gfc::editor::Button;
using gfc::editor::Canvas;
using gfc::editor::Document;
using gfc::editor::EditorState;
using gfc::editor::History;
using gfc::editor::Interaction;
using gfc::editor::InteractionResult;
using gfc::editor::NodeStatus;
using gfc::editor::NodeView;
using gfc::editor::PinView;
using gfc::editor::PointerInput;
using gfc::editor::Positions;
using gfc::editor::Scene;
using gfc::editor::Session;
using gfc::ui::CommandId;
using gfc::ui::Rect;
using gfc::ui::Vec2;

// --- Test data ------------------------------------------------------------------------------------

/// @brief The shipped examples: one library and the festival flow.
/// @return its folder.
[[nodiscard]] std::filesystem::path example()
{
    return std::filesystem::path{ GFC_EXAMPLES_DIR };
}

/// @brief The supported file formats, as in the GUI's main.cpp.
/// @return JSON only.
[[nodiscard]] gfc::data::FormatSet formats()
{
    return gfc::data::FormatSet{ { gfc::io::json::format() } };
}

/// @brief Measures text as a fixed-width font would: every character is half the font size wide.
/// @param[in] font  the font (all fonts measure alike).
/// @param[in] size  the font size.
/// @param[in] text  the text.
/// @return width and height of @p text.
[[nodiscard]] Vec2 fixedWidth([[maybe_unused]] gfc::ui::FontRole font, float size, std::string_view text)
{
    return { .x = size * 0.5F * static_cast<float>(text.size()), .y = size };
}

/// @brief Expects two points to be equal up to float rounding.
/// @param[in] actual    the computed point.
/// @param[in] expected  the expected point.
void expectNear(Vec2 actual, Vec2 expected)
{
    constexpr float TOLERANCE = 1.0e-3F;
    EXPECT_NEAR(actual.x, expected.x, TOLERANCE);
    EXPECT_NEAR(actual.y, expected.y, TOLERANCE);
}

/// @brief A node without parameters.
/// @param[in] id  the node id.
/// @return the node of type "test.node".
[[nodiscard]] gfc::model::Node node(std::string id)
{
    gfc::model::Node result;
    result.id = std::move(id);
    result.type = "test.node";
    return result;
}

/// @brief A link from the pin "out" of one node to the pin "in" of another.
/// @param[in] from  the id of the feeding node.
/// @param[in] to    the id of the fed node.
/// @return the link.
[[nodiscard]] gfc::model::Link link(std::string from, std::string to)
{
    return {
        .from = { .node = std::move(from), .pin = "out", .index = 0 },
        .to = { .node = std::move(to), .pin = "in", .index = 0 },
        .type = {},
        .label = {},
        .parameters = {},
    };
}

/// @brief A flow of nodes and links, without libraries or layout.
/// @param[in] ids    the node ids.
/// @param[in] links  the links.
/// @return the flow.
[[nodiscard]] gfc::model::Flow flowOf(std::initializer_list<std::string> ids, std::vector<gfc::model::Link> links = {})
{
    gfc::model::Flow flow;
    for (const std::string & id : ids)
    {
        flow.nodes.push_back(node(id));
    }
    flow.links = std::move(links);
    return flow;
}

/// Size of the nodes of the hand-made scenes.
constexpr Vec2 NODE_SIZE{ .x = 100.0F, .y = 50.0F };

/// @brief A node view of NODE_SIZE with an input pin "in" on the left and an output pin "out" on the
/// right edge, both at mid-height.
/// @param[in] id  the node id.
/// @return the view.
[[nodiscard]] NodeView view(std::string id)
{
    NodeView result;
    result.id = std::move(id);
    result.title = result.id;
    result.size = NODE_SIZE;
    const auto pin = [&](std::string name, gfc::model::Direction direction, float x)
    {
        PinView pin_view;
        pin_view.ref = { .node = result.id, .pin = std::move(name), .index = 0 };
        pin_view.direction = direction;
        pin_view.offset = { .x = x, .y = NODE_SIZE.y * 0.5F };
        return pin_view;
    };
    result.pins.push_back(pin("in", gfc::model::Direction::INPUT, 0.0F));
    result.pins.push_back(pin("out", gfc::model::Direction::OUTPUT, NODE_SIZE.x));
    return result;
}

/// Two nodes side by side, "a" at (0, 0) and "b" at (200, 0), linked a.out → b.in. The canvas is not
/// zoomed or panned, so view and canvas coordinates are the same.
class TwoNodes : public ::testing::Test
{
protected:
    std::vector<NodeView> views{ view("a"), view("b") };
    std::vector<gfc::model::Link> links{ link("a", "b") };
    std::vector<gfc::editor::LinkView> link_views;
    EditorState state{
        .canvas = {},
        .positions = { { "a", { .x = 0.0F, .y = 0.0F } }, { "b", { .x = 200.0F, .y = 0.0F } } },
        .selection = {},
        .selected_link = std::nullopt,
    };
    Interaction interaction;

    gfc::editor::AllLinkEnds link_ends;

    /// @brief The scene over the fixture's views, positions and links.
    /// @return the scene; valid until the next call.
    [[nodiscard]] Scene scene()
    {
        link_ends = gfc::editor::linkEnds(views, links);
        return {
            .views = views,
            .corners = gfc::editor::cornersOf(views, state.positions),
            .links = links,
            .link_ends = link_ends,
            .link_views = link_views,
        };
    }

    /// @brief Runs one frame of interaction.
    /// @param[in] input  the pointer state.
    /// @return what the frame changed.
    InteractionResult frame(const PointerInput & input)
    {
        return interaction.update(input, scene(), state);
    }
};

/// @brief The pointer over the view, without buttons.
/// @param[in] position  the pointer position in view coordinates.
/// @return the input.
[[nodiscard]] PointerInput at(Vec2 position)
{
    PointerInput input;
    input.position = position;
    input.hovered = true;
    return input;
}

/// @brief The pointer with a button pressed this frame (and therefore held).
/// @param[in] position  the pointer position in view coordinates.
/// @param[in] button    the pressed button.
/// @return the input.
[[nodiscard]] PointerInput press(Vec2 position, Button button = Button::LEFT)
{
    PointerInput input = at(position);
    input.pressed.at(static_cast<std::size_t>(button)) = true;
    input.down.at(static_cast<std::size_t>(button)) = true;
    return input;
}

/// @brief The pointer with a button held since an earlier frame.
/// @param[in] position  the pointer position in view coordinates.
/// @param[in] button    the held button.
/// @return the input.
[[nodiscard]] PointerInput hold(Vec2 position, Button button = Button::LEFT)
{
    PointerInput input = at(position);
    input.down.at(static_cast<std::size_t>(button)) = true;
    return input;
}

/// A copy of the example library and flow in one fresh temporary folder, removed again at the end of the test, so tests
/// can save and change files.
class ExampleCopy
{
public:
    /// @brief Copies the example into a folder named after the running test.
    ExampleCopy() :
        _root(std::filesystem::temp_directory_path()
              / std::format("gfc_editor_test_{}", ::testing::UnitTest::GetInstance()->current_test_info()->name()))
    {
        std::filesystem::remove_all(_root);
        std::filesystem::create_directories(_root);
        std::filesystem::copy(example() / "libraries", _root);
        std::filesystem::copy(example() / "flows", _root);
    }

    ExampleCopy(const ExampleCopy &) = delete ("owns the folder");
    ExampleCopy(ExampleCopy &&) = delete ("owns the folder");
    ExampleCopy & operator=(const ExampleCopy &) = delete ("owns the folder");
    ExampleCopy & operator=(ExampleCopy &&) = delete ("owns the folder");

    /// @brief Removes the folder.
    ~ExampleCopy()
    {
        std::error_code ignored;
        std::filesystem::remove_all(_root, ignored);
    }

    /// @brief The folder with the copied files.
    /// @return its path.
    [[nodiscard]] const std::filesystem::path & root() const noexcept
    {
        return _root;
    }

private:
    std::filesystem::path _root; ///< The temporary folder.
};

/// @brief Opens a document and builds its node views.
/// @param[in] paths  the files and folders to open.
/// @return the document with fresh views.
[[nodiscard]] Document openWithViews(std::vector<std::filesystem::path> paths)
{
    Document document = Document::open(paths, formats());
    if (document.hasFlow())
    {
        document.refreshViews(fixedWidth, {});
    }
    return document;
}

/// @brief Rounds positions to whole canvas units, as the flow's layout stores them.
/// @param[in] positions  the positions.
/// @return the rounded positions.
[[nodiscard]] Positions rounded(Positions positions)
{
    for (Vec2 & position : positions | std::views::values)
    {
        position = { .x = std::round(position.x), .y = std::round(position.y) };
    }
    return positions;
}

/// @brief Moves a node of the active flow and records the move as an undo step.
/// @param[in,out] document  the document.
/// @param[in]     id        the node id.
/// @param[in]     delta     the movement in canvas units.
void moveNode(Document & document, const std::string & id, Vec2 delta)
{
    Vec2 & position = document.state().positions.at(id);
    position = position + delta;
    ASSERT_TRUE(document.commitPositions());
}

// --- Flow changes ---------------------------------------------------------------------------------

TEST(ListChange, TurnsEitherVersionIntoTheOther)
{
    using Numbers = std::vector<int>;
    const Numbers original{ 1, 2, 3, 4, 5 };
    // Nothing, one and scattered elements added, removed and replaced, everything else, and nothing in common.
    const std::vector<Numbers> versions{
        original, { 1, 2, 9, 3, 4, 5 }, { 9, 1, 2, 3, 9, 4, 5, 9 }, { 2, 4 }, { 1, 8, 3, 8, 5 }, { 5, 4, 3, 2, 1 },
        {},       { 2, 3, 9, 9, 9, 5 }, { 7, 7, 7, 7, 7, 7, 7 },
    };
    for (const Numbers & version : versions)
    {
        const auto change = gfc::editor::ListChange<int>::between(original, version);
        Numbers list = original;
        change.apply(list);
        EXPECT_EQ(list, version);
        change.revert(list);
        EXPECT_EQ(list, original);
    }
}

TEST(LayoutChange, KeepsLayoutsOfEveryShape)
{
    const auto layout = [](std::string_view text)
    {
        return gfc::io::json::Json::parse(text, "layout").value();
    };
    const std::vector<gfc::data::Value> versions{
        layout("null"),
        layout("5"),
        layout("{}"),
        layout(R"({"nodes": 5})"),
        layout(R"({"nodes": {}})"),
        layout(R"({"nodes": {"a": {"x": 1, "y": 2}}})"),
        layout(R"({"zoom": 2, "nodes": {"a": {"x": 1, "y": 3}, "b": {"x": 0, "y": 0}}, "note": "x"})"),
        layout(R"({"nodes": {"b": {"x": 0, "y": 0}}, "zoom": 1})"),
    };
    for (const auto & [before, after] : std::views::cartesian_product(versions, versions))
    {
        const auto change = gfc::editor::LayoutChange::between(before, after);
        gfc::data::Value value = before;
        change.apply(value);
        EXPECT_EQ(value, after);
        change.revert(value);
        EXPECT_EQ(value, before);
    }
}

TEST(FlowChange, LeadsFromEveryVersionOfAFlowToTheNextAndBack)
{
    gfc::model::Flow flow = flowOf({ "a", "b", "c" }, { link("a", "b") });
    std::vector<gfc::model::Flow> versions{ flow };
    flow.nodes.push_back(node("d"));
    flow.libraries.emplace_back("power");
    versions.push_back(flow);
    flow.links = { link("b", "c"), link("c", "d") };
    versions.push_back(flow);
    flow.layout = gfc::editor::writePositions({}, { { "a", { .x = 1.0F, .y = 2.0F } } });
    versions.push_back(flow);
    flow.schema = "flow.schema.json";
    versions.push_back(flow);
    flow.checks.push_back({ .condition = "a.P > 0 W", .message = "no power" });
    versions.push_back(flow);
    versions.emplace_back();

    for (const auto & [before, after] : versions | std::views::pairwise)
    {
        const auto change = gfc::editor::FlowChange::between(before, after);
        gfc::model::Flow changed = before;
        change.apply(changed);
        EXPECT_EQ(changed, after);
        change.revert(changed);
        EXPECT_EQ(changed, before);
    }
}

// --- Canvas ---------------------------------------------------------------------------------------

TEST(Canvas, MapsBetweenCanvasAndViewBothWays)
{
    Canvas canvas;
    canvas.pan({ .x = 30.0F, .y = -10.0F });
    canvas.zoomAt({ .x = 0.0F, .y = 0.0F }, 2.0F);

    const Vec2 point{ .x = 5.0F, .y = 7.0F };

    expectNear(canvas.toView(point), { .x = 70.0F, .y = -6.0F }); // view = canvas · 2 + (60, −20)
    expectNear(canvas.toCanvas(canvas.toView(point)), point);
    EXPECT_EQ(canvas.toView(Rect::fromSize(point, { .x = 1.0F, .y = 1.0F })).size(), (Vec2{ .x = 2.0F, .y = 2.0F }));
}

TEST(Canvas, KeepsTheAnchorFixedWhenZooming)
{
    Canvas canvas;
    const Vec2 anchor{ .x = 120.0F, .y = 80.0F };
    const Vec2 under_anchor = canvas.toCanvas(anchor);

    canvas.zoomAt(anchor, Interaction::ZOOM_STEP);

    EXPECT_FLOAT_EQ(canvas.zoom(), Interaction::ZOOM_STEP);
    expectNear(canvas.toCanvas(anchor), under_anchor);
}

TEST(Canvas, ClampsTheZoom)
{
    Canvas canvas;

    canvas.zoomAt({}, 100.0F);
    EXPECT_FLOAT_EQ(canvas.zoom(), Canvas::MAX_ZOOM);

    canvas.zoomAt({}, 0.001F);
    EXPECT_FLOAT_EQ(canvas.zoom(), Canvas::MIN_ZOOM);
    EXPECT_TRUE(canvas.valid());
}

TEST(Canvas, FitsLargeBoundsCentredAndSmallOnesAtFullSize)
{
    Canvas canvas;
    const Vec2 view_size{ .x = 800.0F, .y = 600.0F };

    canvas.fit(Rect::fromSize({ .x = 1000.0F, .y = 0.0F }, { .x = 1520.0F, .y = 100.0F }), view_size, 40.0F);
    EXPECT_FLOAT_EQ(canvas.zoom(), 720.0F / 1520.0F); // the wider side decides: (800 − 2 · 40) / 1520
    expectNear(canvas.toView({ .x = 1760.0F, .y = 50.0F }), view_size * 0.5F);

    canvas.fit(Rect::fromSize({}, { .x = 10.0F, .y = 10.0F }), view_size, 40.0F);
    EXPECT_FLOAT_EQ(canvas.zoom(), 1.0F);
    expectNear(canvas.toView({ .x = 5.0F, .y = 5.0F }), view_size * 0.5F);
}

TEST(Canvas, ShowsTheVisibleCanvasAreaAndResets)
{
    Canvas canvas;
    canvas.pan({ .x = -100.0F, .y = -50.0F });

    EXPECT_EQ(canvas.visible({ .x = 200.0F, .y = 100.0F }), Rect::fromCorners({ .x = 100.0F, .y = 50.0F }, { .x = 300.0F, .y = 150.0F }));

    canvas.reset();
    EXPECT_EQ(canvas.offset(), Vec2{});
    EXPECT_FLOAT_EQ(canvas.zoom(), 1.0F);
}

TEST(Canvas, RejectsNonFiniteInput)
{
    Canvas canvas;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE = std::numeric_limits<float>::infinity();
    const Vec2 bad{ .x = 0.0F, .y = NOT_A_NUMBER };
    const Rect unit = Rect::fromSize({}, { .x = 1.0F, .y = 1.0F });

    EXPECT_CONTRACT_VIOLATION(canvas.pan({ .x = NOT_A_NUMBER, .y = 0.0F }));
    EXPECT_CONTRACT_VIOLATION(canvas.zoomAt(bad, 2.0F));
    EXPECT_CONTRACT_VIOLATION(canvas.zoomAt({}, INFINITE));
    EXPECT_CONTRACT_VIOLATION(canvas.zoomAt({}, 0.0F));
    EXPECT_CONTRACT_VIOLATION(canvas.fit(Rect::fromCorners({}, { .x = INFINITE, .y = 0.0F }), { .x = 1.0F, .y = 1.0F }, 0.0F));
    EXPECT_CONTRACT_VIOLATION(canvas.fit(unit, bad, 0.0F));
    EXPECT_CONTRACT_VIOLATION(canvas.fit(unit, {}, -1.0F));
    EXPECT_CONTRACT_VIOLATION(canvas.centerOn(bad, {}));
    EXPECT_CONTRACT_VIOLATION(canvas.centerOn({}, bad));
    EXPECT_TRUE(canvas.valid());
}

TEST(Canvas, RejectsPanningBeyondTheFloatRange)
{
    Canvas canvas;
    const Vec2 huge{ .x = std::numeric_limits<float>::max(), .y = 0.0F };
    canvas.pan(huge);

    EXPECT_CONTRACT_VIOLATION(canvas.pan(huge)); // the offset would become infinite
}

// --- History --------------------------------------------------------------------------------------

TEST(History, UndoesAndRedoes)
{
    History<int> history{ 0 };

    EXPECT_TRUE(history.push(1));
    EXPECT_TRUE(history.push(2));
    EXPECT_EQ(history.undoCount(), 2U);

    EXPECT_EQ(history.undo(), 1);
    EXPECT_TRUE(history.canRedo());
    EXPECT_EQ(history.redo(), 2);
    EXPECT_FALSE(history.canRedo());
}

TEST(History, IgnoresAValueEqualToTheCurrentOne)
{
    History<int> history{ 0 };

    EXPECT_FALSE(history.push(0));
    EXPECT_FALSE(history.canUndo());
}

TEST(History, DiscardsTheRedoStepsOnANewValue)
{
    History<int> history{ 0 };
    history.push(1);
    history.push(2);
    history.undo();

    history.push(3);

    EXPECT_FALSE(history.canRedo());
    EXPECT_EQ(history.current(), 3);
    EXPECT_EQ(history.undo(), 1);
}

TEST(History, DropsTheOldestStepsBeyondTheLimit)
{
    History<int> history{ 0, 2 };
    history.push(1);
    history.push(2);
    history.push(3);

    EXPECT_EQ(history.undoCount(), 2U);
    history.undo();
    EXPECT_EQ(history.undo(), 1);
    EXPECT_FALSE(history.canUndo());
}

TEST(History, RejectsUndoAndRedoWithoutSteps)
{
    History<int> history{ 0 };

    EXPECT_CONTRACT_VIOLATION(history.undo());
    EXPECT_CONTRACT_VIOLATION(history.redo());
    EXPECT_CONTRACT_VIOLATION(History<int>(0, 0));
}

// --- Hit testing ----------------------------------------------------------------------------------

TEST(HitTest, LinkCurvesLeaveAndEnterHorizontally)
{
    const gfc::ui::Bezier wide = gfc::editor::linkCurve({ .x = 0.0F, .y = 0.0F }, { .x = 200.0F, .y = 50.0F });
    EXPECT_EQ(wide.at(1), (Vec2{ .x = 100.0F, .y = 0.0F }));
    EXPECT_EQ(wide.at(2), (Vec2{ .x = 100.0F, .y = 50.0F }));

    const gfc::ui::Bezier narrow = gfc::editor::linkCurve({ .x = 0.0F, .y = 0.0F }, { .x = 10.0F, .y = 50.0F });
    EXPECT_EQ(narrow.at(1), (Vec2{ .x = 40.0F, .y = 0.0F })); // never shorter than the minimal handle
}

TEST(HitTest, EvaluatesBezierCurves)
{
    const gfc::ui::Bezier curve{
        Vec2{ .x = 0.0F, .y = 0.0F },
        Vec2{ .x = 0.0F, .y = 10.0F },
        Vec2{ .x = 10.0F, .y = 10.0F },
        Vec2{ .x = 10.0F, .y = 0.0F },
    };

    EXPECT_EQ(gfc::editor::bezierPoint(curve, 0.0F), curve.front());
    EXPECT_EQ(gfc::editor::bezierPoint(curve, 1.0F), curve.back());
    expectNear(gfc::editor::bezierPoint(curve, 0.5F), { .x = 5.0F, .y = 7.5F });
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::editor::bezierPoint(curve, 1.5F)));
}

TEST(HitTest, MeasuresDistancesToSegmentsAndCurves)
{
    const Vec2 a{ .x = 0.0F, .y = 0.0F };
    const Vec2 b{ .x = 10.0F, .y = 0.0F };

    EXPECT_FLOAT_EQ(gfc::editor::segmentDistance({ .x = 5.0F, .y = 3.0F }, a, b), 3.0F);
    EXPECT_FLOAT_EQ(gfc::editor::segmentDistance({ .x = 13.0F, .y = 4.0F }, a, b), 5.0F);
    EXPECT_FLOAT_EQ(gfc::editor::segmentDistance({ .x = 3.0F, .y = 4.0F }, a, a), 5.0F);

    const gfc::ui::Bezier straight{ a, Vec2{ .x = 3.0F, .y = 0.0F }, Vec2{ .x = 7.0F, .y = 0.0F }, b };
    EXPECT_NEAR(gfc::editor::curveDistance(straight, { .x = 5.0F, .y = 2.0F }), 2.0F, 1.0e-4F);
}

TEST_F(TwoNodes, FindsNodeRectanglesPinsAndCurves)
{
    EXPECT_EQ(scene().find("b"), 1U);
    EXPECT_EQ(scene().find("missing"), std::nullopt);
    EXPECT_EQ(scene().rect(1), Rect::fromSize({ .x = 200.0F, .y = 0.0F }, NODE_SIZE));
    EXPECT_EQ(scene().pinCenter({ .node = "a", .pin = "out", .index = 0 }), (Vec2{ .x = 100.0F, .y = 25.0F }));
    EXPECT_EQ(scene().pinCenter({ .node = "a", .pin = "missing", .index = 0 }), std::nullopt);
    EXPECT_EQ(scene().curve(link("a", "missing")), std::nullopt);
    EXPECT_EQ(scene().curve(0), scene().curve(links.front()));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(scene().curve(1)));

    gfc::model::Link wrong_pin = link("a", "b");
    wrong_pin.to.pin = "nope";
    links = { link("a", "missing"), link("missing", "b"), wrong_pin };
    EXPECT_EQ(scene().curve(0), std::nullopt);
    EXPECT_EQ(scene().curve(1), std::nullopt);
    EXPECT_EQ(scene().curve(2), std::nullopt);
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(scene().rect(2)));

    state.positions.erase("b");
    EXPECT_EQ(scene().rect(1), Rect::fromSize({}, NODE_SIZE)); // a node without position is at the origin
}

TEST_F(TwoNodes, FindsTheTopmostNodeSelectedNodesFirst)
{
    state.positions.at("b") = { .x = 50.0F, .y = 0.0F }; // b overlaps the right half of a
    const Vec2 overlap{ .x = 75.0F, .y = 25.0F };

    EXPECT_EQ(gfc::editor::nodeAt(scene(), gfc::editor::drawOrder(views, {}), overlap), 1U);
    EXPECT_EQ(gfc::editor::nodeAt(scene(), gfc::editor::drawOrder(views, { "a" }), overlap), 0U);
    EXPECT_EQ(gfc::editor::nodeAt(scene(), gfc::editor::drawOrder(views, {}), { .x = 500.0F, .y = 0.0F }), std::nullopt);
    EXPECT_EQ(gfc::editor::drawOrder(views, { "a" }), (std::vector<std::size_t>{ 1, 0 }));
}

TEST_F(TwoNodes, FindsPinsLinksAndNodesInAnArea)
{
    const gfc::model::PinRef a_out{ .node = "a", .pin = "out", .index = 0 };
    EXPECT_EQ(gfc::editor::pinAt(scene(), { .x = 103.0F, .y = 24.0F }, 8.0F), a_out);
    EXPECT_EQ(gfc::editor::pinAt(scene(), { .x = 150.0F, .y = 25.0F }, 8.0F), std::nullopt);

    EXPECT_EQ(gfc::editor::linkAt(scene(), { .x = 150.0F, .y = 27.0F }, 5.0F), 0U);
    EXPECT_EQ(gfc::editor::linkAt(scene(), { .x = 150.0F, .y = 40.0F }, 5.0F), std::nullopt);

    EXPECT_EQ(gfc::editor::nodesIn(scene(), Rect::fromCorners({ .x = 90.0F, .y = 10.0F }, { .x = 210.0F, .y = 20.0F })),
              (std::vector<std::string>{ "a", "b" }));
    EXPECT_TRUE(gfc::editor::nodesIn(scene(), Rect::fromCorners({ .x = 110.0F, .y = 0.0F }, { .x = 190.0F, .y = 50.0F })).empty());
}

// --- Interaction ----------------------------------------------------------------------------------

TEST_F(TwoNodes, AClickSelectsOnlyTheClickedNode)
{
    state.selection = { "b" };

    const InteractionResult pressed = frame(press({ .x = 50.0F, .y = 25.0F }));
    const InteractionResult released = frame(at({ .x = 50.0F, .y = 25.0F }));

    EXPECT_TRUE(pressed.selection_changed);
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "a" }));
    EXPECT_FALSE(released.positions_committed);
    EXPECT_FALSE(interaction.active());
}

TEST_F(TwoNodes, ShiftOrCtrlClickTogglesANode)
{
    state.selection = { "a" };

    PointerInput shift_on_b = press({ .x = 250.0F, .y = 25.0F });
    shift_on_b.shift = true;
    frame(shift_on_b);
    frame(at({ .x = 250.0F, .y = 25.0F }));
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "a", "b" }));

    PointerInput ctrl_on_a = press({ .x = 50.0F, .y = 25.0F });
    ctrl_on_a.ctrl = true;
    frame(ctrl_on_a);
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "b" }));
    EXPECT_FALSE(interaction.active()); // removing a node from the selection starts no drag
}

TEST_F(TwoNodes, DraggingMovesTheSelectionAndCommitsOnRelease)
{
    state.selection = { "a", "b" };

    frame(press({ .x = 50.0F, .y = 25.0F }));
    const InteractionResult moving = frame(hold({ .x = 60.0F, .y = 45.0F }));
    EXPECT_TRUE(moving.positions_changed);
    EXPECT_FALSE(moving.positions_committed);
    EXPECT_TRUE(interaction.active());

    const InteractionResult released = frame(at({ .x = 60.0F, .y = 45.0F }));

    EXPECT_TRUE(released.positions_committed);
    EXPECT_EQ(state.positions.at("a"), (Vec2{ .x = 10.0F, .y = 20.0F }));
    EXPECT_EQ(state.positions.at("b"), (Vec2{ .x = 210.0F, .y = 20.0F }));
}

TEST_F(TwoNodes, ASmallJitterIsNoDrag)
{
    frame(press({ .x = 50.0F, .y = 25.0F }));
    frame(hold({ .x = 52.0F, .y = 26.0F }));
    const InteractionResult released = frame(at({ .x = 52.0F, .y = 26.0F }));

    EXPECT_FALSE(released.positions_committed);
    EXPECT_EQ(state.positions.at("a"), (Vec2{ .x = 0.0F, .y = 0.0F }));
}

TEST_F(TwoNodes, DraggingMovesNodesInCanvasUnits)
{
    state.canvas.zoomAt({}, 2.0F); // node a now covers (0, 0) … (200, 100) in the view

    frame(press({ .x = 50.0F, .y = 25.0F }));
    frame(hold({ .x = 70.0F, .y = 25.0F }));
    frame(at({ .x = 70.0F, .y = 25.0F }));

    EXPECT_EQ(state.positions.at("a"), (Vec2{ .x = 10.0F, .y = 0.0F }));
}

TEST_F(TwoNodes, ACtrlBoxSelectsTheNodesItTouches)
{
    PointerInput ctrl_press = press({ .x = 150.0F, .y = 100.0F }); // on the background
    ctrl_press.ctrl = true;
    frame(ctrl_press);

    const InteractionResult boxing = frame(hold({ .x = 250.0F, .y = 10.0F }));
    EXPECT_TRUE(boxing.selection_changed);
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "b" }));
    EXPECT_EQ(interaction.selectionBox(), Rect::fromCorners({ .x = 150.0F, .y = 100.0F }, { .x = 250.0F, .y = 10.0F }));
    EXPECT_EQ(state.canvas.offset(), (Vec2{})); // a box selection does not pan

    frame(at({ .x = 250.0F, .y = 10.0F }));
    EXPECT_EQ(interaction.selectionBox(), std::nullopt);
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "b" }));
}

TEST_F(TwoNodes, AShiftBoxAddsToTheSelection)
{
    state.selection = { "a" };

    PointerInput shift_press = press({ .x = 150.0F, .y = 100.0F });
    shift_press.shift = true;
    frame(shift_press);
    frame(hold({ .x = 250.0F, .y = 10.0F }));

    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "a", "b" }));
}

TEST_F(TwoNodes, ALeftDragOnTheBackgroundPansAndKeepsTheSelection)
{
    state.selection = { "a" };

    frame(press({ .x = 150.0F, .y = 100.0F }));
    frame(hold({ .x = 170.0F, .y = 130.0F }));
    EXPECT_TRUE(interaction.active());
    EXPECT_EQ(interaction.selectionBox(), std::nullopt);
    const InteractionResult released = frame(at({ .x = 170.0F, .y = 130.0F }));

    EXPECT_EQ(state.canvas.offset(), (Vec2{ .x = 20.0F, .y = 30.0F }));
    EXPECT_FALSE(released.selection_changed);
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "a" }));
    EXPECT_FALSE(interaction.active());
}

TEST_F(TwoNodes, ALeftClickOnTheBackgroundClearsTheSelection)
{
    state.selection = { "a" };

    const InteractionResult pressed = frame(press({ .x = 150.0F, .y = 100.0F }));
    EXPECT_FALSE(pressed.selection_changed);                                    // a drag may follow, which pans and keeps the selection
    const InteractionResult released = frame(at({ .x = 151.0F, .y = 101.0F })); // a jitter is still a click

    EXPECT_TRUE(released.selection_changed);
    EXPECT_TRUE(state.selection.empty());
    EXPECT_EQ(state.canvas.offset(), (Vec2{}));

    frame(press({ .x = 150.0F, .y = 100.0F }));
    EXPECT_FALSE(frame(at({ .x = 150.0F, .y = 100.0F })).selection_changed); // nothing was selected
}

TEST_F(TwoNodes, TheArrowKeysPanTowardsTheArrow)
{
    PointerInput right_and_up = at({ .x = 10.0F, .y = 10.0F });
    right_and_up.hovered = false; // the keys pan wherever the pointer is
    right_and_up.arrows = { .x = 1.0F, .y = -1.0F };
    right_and_up.delta_time = 0.05F;

    frame(right_and_up);

    // The view moves right and up, so the canvas moves left and down by speed · time in view pixels.
    constexpr float DISTANCE = Interaction::KEY_PAN_SPEED * 0.05F;
    EXPECT_EQ(state.canvas.offset(), (Vec2{ .x = -DISTANCE, .y = DISTANCE }));

    right_and_up.delta_time = std::numeric_limits<float>::infinity(); // a broken clock does not pan
    frame(right_and_up);
    EXPECT_EQ(state.canvas.offset(), (Vec2{ .x = -DISTANCE, .y = DISTANCE }));
}

TEST_F(TwoNodes, TheArrowKeysPanAtMostOneStepAfterAPause)
{
    PointerInput right = at({ .x = 10.0F, .y = 10.0F });
    right.arrows = { .x = 1.0F, .y = 0.0F };
    right.delta_time = 5.0F; // the first frame after five seconds without frames (GUI-009)

    frame(right);

    constexpr float DISTANCE = Interaction::KEY_PAN_SPEED * Interaction::MAX_KEY_PAN_STEP;
    EXPECT_EQ(state.canvas.offset(), (Vec2{ .x = -DISTANCE, .y = 0.0F }));
}

TEST_F(TwoNodes, TheArrowKeysWaitForAGestureToEnd)
{
    frame(press({ .x = 50.0F, .y = 25.0F })); // starts dragging node a
    PointerInput dragging = hold({ .x = 50.0F, .y = 25.0F });
    dragging.arrows = { .x = 1.0F, .y = 0.0F };
    dragging.delta_time = 0.1F;

    frame(dragging);

    EXPECT_EQ(state.canvas.offset(), (Vec2{}));
}

TEST_F(TwoNodes, TheMiddleButtonPans)
{
    frame(press({ .x = 10.0F, .y = 10.0F }, Button::MIDDLE));
    frame(hold({ .x = 30.0F, .y = 40.0F }, Button::MIDDLE));
    EXPECT_TRUE(interaction.active());
    frame(at({ .x = 30.0F, .y = 40.0F }));

    EXPECT_EQ(state.canvas.offset(), (Vec2{ .x = 20.0F, .y = 30.0F }));
    EXPECT_FALSE(interaction.active());
}

TEST_F(TwoNodes, ARightClickWithoutMovementOpensTheContextMenu)
{
    frame(press({ .x = 50.0F, .y = 25.0F }, Button::RIGHT));
    const InteractionResult on_node = frame(at({ .x = 50.0F, .y = 25.0F }));
    EXPECT_TRUE(on_node.open_context_menu);
    EXPECT_EQ(on_node.context_node, "a");

    frame(press({ .x = 150.0F, .y = 100.0F }, Button::RIGHT));
    const InteractionResult on_background = frame(at({ .x = 150.0F, .y = 100.0F }));
    EXPECT_TRUE(on_background.open_context_menu);
    EXPECT_EQ(on_background.context_node, std::nullopt);

    frame(press({ .x = 50.0F, .y = 25.0F }, Button::RIGHT));
    frame(hold({ .x = 80.0F, .y = 25.0F }, Button::RIGHT));
    const InteractionResult dragged = frame(at({ .x = 80.0F, .y = 25.0F }));
    EXPECT_FALSE(dragged.open_context_menu); // a right drag pans instead
}

TEST_F(TwoNodes, TheWheelZoomsAroundThePointer)
{
    PointerInput wheel = at({ .x = 100.0F, .y = 100.0F });
    wheel.wheel = 1.0F;

    frame(wheel);
    EXPECT_FLOAT_EQ(state.canvas.zoom(), Interaction::ZOOM_STEP);
    expectNear(state.canvas.toCanvas({ .x = 100.0F, .y = 100.0F }), { .x = 100.0F, .y = 100.0F });

    wheel.wheel = -1.0F;
    frame(wheel);
    EXPECT_FLOAT_EQ(state.canvas.zoom(), 1.0F);
}

TEST_F(TwoNodes, ReportsWhatIsUnderThePointer)
{
    const InteractionResult on_pin = frame(at({ .x = 99.0F, .y = 25.0F }));
    EXPECT_EQ(on_pin.hovered_node, 0U);
    EXPECT_EQ(on_pin.hovered_pin, (gfc::model::PinRef{ .node = "a", .pin = "out", .index = 0 }));
    EXPECT_EQ(on_pin.hovered_link, std::nullopt); // nodes hide the links below them

    const InteractionResult on_link = frame(at({ .x = 150.0F, .y = 25.0F }));
    EXPECT_EQ(on_link.hovered_node, std::nullopt);
    EXPECT_EQ(on_link.hovered_link, 0U);
}

TEST_F(TwoNodes, ADoubleClickActivatesTheNode)
{
    PointerInput double_click = press({ .x = 250.0F, .y = 25.0F });
    double_click.double_clicked = true;

    EXPECT_EQ(frame(double_click).activated_node, "b");
}

TEST_F(TwoNodes, IgnoresThePointerOutsideTheView)
{
    PointerInput outside = press({ .x = 50.0F, .y = 25.0F });
    outside.hovered = false;
    outside.wheel = 1.0F;

    const InteractionResult result = frame(outside);

    EXPECT_FALSE(interaction.active());
    EXPECT_TRUE(state.selection.empty());
    EXPECT_FLOAT_EQ(state.canvas.zoom(), 1.0F);
    EXPECT_EQ(result.hovered_node, std::nullopt);
}

TEST_F(TwoNodes, CancelEndsTheGesture)
{
    frame(press({ .x = 50.0F, .y = 25.0F }));
    ASSERT_TRUE(interaction.active());

    interaction.cancel();

    EXPECT_FALSE(interaction.active());
}

TEST_F(TwoNodes, DraggingFromAnOutputPinAsksToLinkItToTheTargetPin)
{
    const gfc::model::PinRef a_out{ .node = "a", .pin = "out", .index = 0 };
    const gfc::model::PinRef b_in{ .node = "b", .pin = "in", .index = 0 };

    frame(press({ .x = 100.0F, .y = 25.0F }));
    frame(hold({ .x = 150.0F, .y = 60.0F }));
    ASSERT_TRUE(interaction.draggedLink().has_value());
    EXPECT_EQ(interaction.draggedLink()->from, a_out);
    EXPECT_EQ(interaction.draggedLink()->pointer, (Vec2{ .x = 150.0F, .y = 60.0F }));
    EXPECT_EQ(interaction.draggedLink()->target, std::nullopt);
    EXPECT_TRUE(state.selection.empty()); // pressing a pin selects nothing

    frame(hold({ .x = 202.0F, .y = 27.0F }));
    EXPECT_EQ(interaction.draggedLink()->target, b_in);

    const InteractionResult released = frame(at({ .x = 202.0F, .y = 27.0F }));
    EXPECT_EQ(released.link_request, (gfc::model::Link{ .from = a_out, .to = b_in, .type = {}, .label = {}, .parameters = {} }));
    EXPECT_FALSE(interaction.active());
    EXPECT_EQ(interaction.draggedLink(), std::nullopt);
}

TEST_F(TwoNodes, DraggingFromAnInputPinLinksFromTheOutput)
{
    frame(press({ .x = 200.0F, .y = 25.0F }));
    frame(hold({ .x = 100.0F, .y = 25.0F }));
    const InteractionResult released = frame(at({ .x = 100.0F, .y = 25.0F }));

    const gfc::model::Link expected = link("a", "b");
    EXPECT_EQ(released.link_request, expected);
}

TEST_F(TwoNodes, ReleasingAwayFromAnotherPinLinksNothing)
{
    frame(press({ .x = 100.0F, .y = 25.0F }));
    frame(hold({ .x = 101.0F, .y = 25.0F })); // still over the start pin, which is no target
    EXPECT_EQ(interaction.draggedLink()->target, std::nullopt);

    frame(hold({ .x = 150.0F, .y = 120.0F }));
    const InteractionResult released = frame(at({ .x = 150.0F, .y = 120.0F }));

    EXPECT_EQ(released.link_request, std::nullopt);
}

TEST_F(TwoNodes, ARightClickOnALinkOffersItsInputPin)
{
    frame(press({ .x = 150.0F, .y = 25.0F }, Button::RIGHT));
    const InteractionResult on_link = frame(at({ .x = 150.0F, .y = 25.0F }));

    EXPECT_TRUE(on_link.open_context_menu);
    EXPECT_EQ(on_link.context_node, std::nullopt);
    EXPECT_EQ(on_link.context_link, (gfc::model::PinRef{ .node = "b", .pin = "in", .index = 0 }));
    EXPECT_EQ(on_link.context_position, (Vec2{ .x = 150.0F, .y = 25.0F }));
}

TEST_F(TwoNodes, AClickOnALinkSelectsItInsteadOfTheNodes)
{
    state.selection = { "a" };

    frame(press({ .x = 150.0F, .y = 25.0F }));
    const InteractionResult released = frame(at({ .x = 150.0F, .y = 25.0F }));

    EXPECT_TRUE(released.selection_changed);
    EXPECT_TRUE(state.selection.empty());
    EXPECT_EQ(state.selected_link, (gfc::model::PinRef{ .node = "b", .pin = "in", .index = 0 }));
    EXPECT_TRUE(state.hasSelection());

    frame(press({ .x = 150.0F, .y = 25.0F }));
    EXPECT_FALSE(frame(at({ .x = 150.0F, .y = 25.0F })).selection_changed); // already selected
}

TEST_F(TwoNodes, SelectingNodesOrClickingTheBackgroundDeselectsTheLink)
{
    const gfc::model::PinRef b_in{ .node = "b", .pin = "in", .index = 0 };
    state.selected_link = b_in;
    frame(press({ .x = 50.0F, .y = 25.0F }));
    frame(at({ .x = 50.0F, .y = 25.0F }));
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "a" }));
    EXPECT_EQ(state.selected_link, std::nullopt);

    state.selection.clear();
    state.selected_link = b_in;
    frame(press({ .x = 150.0F, .y = 120.0F }));
    EXPECT_TRUE(frame(at({ .x = 150.0F, .y = 120.0F })).selection_changed);
    EXPECT_EQ(state.selected_link, std::nullopt);
    EXPECT_FALSE(state.hasSelection());

    state.selected_link = b_in;
    PointerInput box = press({ .x = -10.0F, .y = -10.0F });
    box.shift = true;
    frame(box);
    frame(hold({ .x = 120.0F, .y = 60.0F }));
    frame(at({ .x = 120.0F, .y = 60.0F }));
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "a" }));
    EXPECT_EQ(state.selected_link, std::nullopt);
}

/// @brief A link view with a label of 40 × 18 canvas units.
/// @param[in] to  the input pin of the link.
/// @return the view.
[[nodiscard]] gfc::editor::LinkView labelled(const gfc::model::PinRef & to)
{
    return {
        .to = to,
        .label = "cable",
        .status = gfc::editor::NodeStatus::OK,
        .label_size = { .x = 40.0F, .y = 18.0F },
        .badges = {},
    };
}

TEST_F(TwoNodes, AClickOnALinkLabelSelectsTheLink)
{
    const gfc::model::PinRef b_in{ .node = "b", .pin = "in", .index = 0 };
    const Vec2 on_label{ .x = 165.0F, .y = 40.0F }; // inside the label around (150, 25), 15 below the curve

    EXPECT_EQ(frame(at(on_label)).hovered_link, std::nullopt);

    link_views = { labelled(b_in) };
    link_views.front().label_size = { .x = 40.0F, .y = 40.0F };
    EXPECT_EQ(scene().labelRect(0), Rect::fromCorners({ .x = 130.0F, .y = 5.0F }, { .x = 170.0F, .y = 45.0F }));
    EXPECT_EQ(frame(at(on_label)).hovered_link, 0U);
    frame(press(on_label));
    frame(at(on_label));
    EXPECT_EQ(state.selected_link, b_in);

    state.canvas.zoomAt({}, 0.4F); // labels are not drawn, so they are not hit (the curve's tolerance is 12.5)
    EXPECT_EQ(frame(at(state.canvas.toView(on_label))).hovered_link, std::nullopt);
}

TEST_F(TwoNodes, ADoubleClickOnALinkActivatesIt)
{
    PointerInput double_click = press({ .x = 150.0F, .y = 25.0F });
    double_click.double_clicked = true;

    const InteractionResult result = frame(double_click);

    EXPECT_EQ(result.activated_link, (gfc::model::PinRef{ .node = "b", .pin = "in", .index = 0 }));
    EXPECT_EQ(state.selected_link, result.activated_link);
    EXPECT_TRUE(result.selection_changed);

    frame(at({ .x = 150.0F, .y = 25.0F }));               // release without panning
    double_click.position = { .x = 150.0F, .y = 120.0F }; // the background
    EXPECT_EQ(frame(double_click).activated_link, std::nullopt);
}

TEST_F(TwoNodes, DraggingAnEndOfTheSelectedLinkMovesIt)
{
    views.push_back(view("c"));
    state.positions.insert_or_assign("c", Vec2{ .x = 200.0F, .y = 100.0F });
    const gfc::model::PinRef a_out{ .node = "a", .pin = "out", .index = 0 };
    const gfc::model::PinRef b_in{ .node = "b", .pin = "in", .index = 0 };
    const gfc::model::PinRef c_in{ .node = "c", .pin = "in", .index = 0 };
    state.selected_link = b_in;

    frame(press({ .x = 200.0F, .y = 25.0F })); // the input end
    frame(hold({ .x = 200.0F, .y = 125.0F }));
    const auto dragged = interaction.draggedLink();
    ASSERT_TRUE(dragged.has_value());
    EXPECT_EQ(dragged->from, a_out); // the end that stays
    EXPECT_EQ(dragged->target, c_in);
    EXPECT_EQ(dragged->rewiring, links.front());
    const InteractionResult released = frame(at({ .x = 200.0F, .y = 125.0F }));

    ASSERT_TRUE(released.rewire_request.has_value());
    EXPECT_EQ(released.rewire_request->to, b_in);
    EXPECT_EQ(released.rewire_request->link.from, a_out);
    EXPECT_EQ(released.rewire_request->link.to, c_in);
    EXPECT_EQ(released.link_request, std::nullopt);

    // The output end; dropped back where it was, nothing changes.
    frame(press({ .x = 100.0F, .y = 25.0F }));
    EXPECT_EQ(interaction.draggedLink()->from, b_in);
    EXPECT_EQ(frame(at({ .x = 100.0F, .y = 25.0F })).rewire_request, std::nullopt);
    EXPECT_EQ(gfc::editor::rewiredLink(links.front(), { .fixed = b_in, .target = a_out }), links.front());
}

TEST_F(TwoNodes, DraggingFromAPinOfALinkThatIsNotSelectedStartsANewLink)
{
    frame(press({ .x = 200.0F, .y = 25.0F }));

    const auto dragged = interaction.draggedLink();
    ASSERT_TRUE(dragged.has_value());
    EXPECT_EQ(dragged->rewiring, std::nullopt);
    frame(at({ .x = 200.0F, .y = 25.0F }));
}

TEST_F(TwoNodes, DroppingAnEndOfTheSelectedLinkAwayFromAnotherPinKeepsIt)
{
    state.selected_link = links.front().to;

    frame(press({ .x = 200.0F, .y = 25.0F }));
    frame(hold({ .x = 150.0F, .y = 120.0F })); // the background
    EXPECT_EQ(interaction.draggedLink()->target, std::nullopt);
    EXPECT_EQ(frame(at({ .x = 150.0F, .y = 120.0F })).rewire_request, std::nullopt);

    frame(press({ .x = 200.0F, .y = 25.0F }));
    frame(hold({ .x = 100.0F, .y = 25.0F })); // the end that stays is no target
    EXPECT_EQ(interaction.draggedLink()->target, std::nullopt);
    EXPECT_EQ(frame(at({ .x = 100.0F, .y = 25.0F })).rewire_request, std::nullopt);
    EXPECT_EQ(interaction.draggedLink(), std::nullopt);
}

TEST_F(TwoNodes, OnlyTheEndsOfTheSelectedLinkAreMoved)
{
    const auto starts_new_link = [this](Vec2 position)
    {
        frame(press(position));
        const auto dragged = interaction.draggedLink();
        frame(at(position));
        return dragged.has_value() && !dragged->rewiring.has_value();
    };

    state.selected_link = links.front().to;
    EXPECT_TRUE(starts_new_link({ .x = 300.0F, .y = 25.0F })); // b.out is no end of the link

    links.clear(); // the selected link is no longer drawn
    EXPECT_TRUE(starts_new_link({ .x = 200.0F, .y = 25.0F }));
}

TEST_F(TwoNodes, PaintsOnlyWhatIsInTheView)
{
    link_views = { labelled(links.front().to) };
    // The numbers of painted curves and texts.
    using Painted = std::pair<std::ptrdiff_t, std::ptrdiff_t>;
    const auto paint = [this](Vec2 offset, Vec2 view_size) -> Painted
    {
        state.canvas = {};
        state.canvas.pan(offset);
        gfc::editor::Painter painter{ gfc::ui::DARK_PALETTE, {} };
        const gfc::ui::DrawList list = std::move(painter).paint(scene(), state, {}, view_size);
        const auto is_curve = [](const gfc::ui::DrawCommand & command)
        {
            return std::holds_alternative<gfc::ui::BezierCommand>(command);
        };
        const auto is_text = [](const gfc::ui::DrawCommand & command)
        {
            return std::holds_alternative<gfc::ui::TextCommand>(command);
        };
        return { std::ranges::count_if(list.commands(), is_curve), std::ranges::count_if(list.commands(), is_text) };
    };

    EXPECT_EQ(paint({}, { .x = 400.0F, .y = 100.0F }).first, 1);
    // Both nodes lie outside the view, but their link runs through it, with its label.
    EXPECT_EQ(paint({ .x = -125.0F, .y = 0.0F }, { .x = 50.0F, .y = 50.0F }), (Painted{ 1, 1 }));
    EXPECT_EQ(paint({ .x = 0.0F, .y = 500.0F }, { .x = 400.0F, .y = 100.0F }), (Painted{ 0, 0 }));
}

TEST_F(TwoNodes, FindsTheViewOfALink)
{
    const gfc::model::PinRef b_in{ .node = "b", .pin = "in", .index = 0 };
    EXPECT_EQ(scene().findLink(b_in), 0U);
    EXPECT_EQ(scene().findLink({ .node = "a", .pin = "in", .index = 0 }), std::nullopt);
    EXPECT_FALSE(scene().linkView(0).has_value());

    link_views = { labelled(b_in) };

    ASSERT_TRUE(scene().linkView(0).has_value());
    EXPECT_EQ(scene().linkView(0)->label, "cable");
}

TEST_F(TwoNodes, OrientsLinksFromTheOutputAndFindsPins)
{
    const gfc::model::PinRef a_out{ .node = "a", .pin = "out", .index = 0 };
    const gfc::model::PinRef b_in{ .node = "b", .pin = "in", .index = 0 };
    const gfc::model::PinRef missing{ .node = "a", .pin = "nope", .index = 0 };

    EXPECT_EQ(gfc::editor::orientedLink(scene(), b_in, a_out),
              (gfc::model::Link{ .from = a_out, .to = b_in, .type = {}, .label = {}, .parameters = {} }));
    EXPECT_EQ(gfc::editor::orientedLink(scene(), a_out, b_in),
              (gfc::model::Link{ .from = a_out, .to = b_in, .type = {}, .label = {}, .parameters = {} }));
    ASSERT_TRUE(scene().pin(b_in).has_value());
    EXPECT_EQ(scene().pin(b_in)->direction, gfc::model::Direction::INPUT);
    EXPECT_FALSE(scene().pin(missing).has_value());
    EXPECT_FALSE(scene().pin({ .node = "zz", .pin = "in", .index = 0 }).has_value());
}

// --- Layout ---------------------------------------------------------------------------------------

TEST(Layout, PutsEveryNodeRightOfItsFeeders)
{
    const gfc::model::Flow chain = flowOf({ "c", "b", "a", "lonely" }, { link("a", "b"), link("b", "c"), link("a", "c") });

    EXPECT_EQ(gfc::editor::layoutColumns(chain), (std::vector<std::size_t>{ 2, 1, 0, 0 }));
}

TEST(Layout, EndsOnCyclesSelfLinksAndUnknownNodes)
{
    const gfc::model::Flow odd = flowOf({ "a", "b" }, { link("a", "b"), link("b", "a"), link("a", "a"), link("ghost", "a") });

    const std::vector<std::size_t> columns = gfc::editor::layoutColumns(odd);

    ASSERT_EQ(columns.size(), 2U);
    EXPECT_TRUE(std::ranges::all_of(columns,
                                    [](std::size_t column)
                                    {
                                        return column < 2;
                                    }));
    EXPECT_EQ(gfc::editor::autoLayout(odd, {}).size(), 2U);
}

TEST(Layout, PlacesColumnsLeftToRightWithoutOverlap)
{
    const gfc::model::Flow flow = flowOf({ "a", "b", "c" }, { link("a", "c"), link("b", "c") });
    const std::vector<NodeView> views{ view("a"), view("b"), view("c") };
    const gfc::editor::LayoutStyle style{};

    const Positions positions = gfc::editor::autoLayout(flow, views, style);

    EXPECT_FLOAT_EQ(positions.at("a").x, 0.0F);
    EXPECT_FLOAT_EQ(positions.at("c").x, NODE_SIZE.x + style.column_gap);
    EXPECT_GE(std::abs(positions.at("a").y - positions.at("b").y), NODE_SIZE.y + style.row_gap);
    // c is centred on its two feeders.
    const float feeders_centre = ((positions.at("a").y + positions.at("b").y) * 0.5F) + (NODE_SIZE.y * 0.5F);
    EXPECT_FLOAT_EQ(positions.at("c").y + (NODE_SIZE.y * 0.5F), feeders_centre);
}

TEST(Layout, ReadsOnlyValidPositions)
{
    using gfc::data::Value;
    const auto point = [](Value x, Value y)
    {
        return gfc::data::object({ { .key = "x", .value = std::move(x) }, { .key = "y", .value = std::move(y) } });
    };
    const Value layout = gfc::data::object({
        {
            .key = "nodes",
            .value = gfc::data::object({
                { .key = "good", .value = point(Value{ 1.0 }, Value{ -2.0 }) },
                { .key = "text", .value = point(Value{ std::string{ "1" } }, Value{ 2.0 }) },
                { .key = "missing", .value = gfc::data::object({ { .key = "x", .value = Value{ 1.0 } } }) },
                { .key = "huge", .value = point(Value{ 2.0e6 }, Value{ 0.0 }) },
                { .key = "infinite", .value = point(Value{ std::numeric_limits<double>::infinity() }, Value{ 0.0 }) },
                { .key = "scalar", .value = Value{ 3.0 } },
            }),
        },
    });

    EXPECT_EQ(gfc::editor::readPositions(layout), (Positions{ { "good", { .x = 1.0F, .y = -2.0F } } }));
    EXPECT_TRUE(gfc::editor::readPositions(Value{ 1.0 }).empty());
    EXPECT_TRUE(gfc::editor::readPositions(gfc::data::object({ { .key = "nodes", .value = Value{ true } } })).empty());
}

TEST(Layout, WritesRoundedPositionsAndKeepsOtherMembers)
{
    const gfc::data::Value layout = gfc::data::object({
        { .key = "zoom", .value = gfc::data::Value{ 2.0 } },
        { .key = "nodes", .value = gfc::data::Value{ std::string{ "old" } } },
    });
    const Positions positions{ { "a", { .x = 1.4F, .y = 2.6F } } };

    const gfc::data::Value written = gfc::editor::writePositions(layout, positions);

    EXPECT_EQ(written.find("zoom"), gfc::data::Value{ 2.0 });
    EXPECT_EQ(gfc::editor::readPositions(written), (Positions{ { "a", { .x = 1.0F, .y = 3.0F } } }));
    EXPECT_EQ(gfc::editor::readPositions(gfc::editor::writePositions(gfc::data::Value{}, positions)).size(), 1U);
}

TEST(Layout, CompletesStoredPositionsWithTheAutomaticLayout)
{
    const gfc::model::Flow flow = flowOf({ "a", "b" }, { link("a", "b") });

    const Positions all_stored{ { "a", { .x = 5.0F, .y = 5.0F } }, { "b", { .x = 7.0F, .y = 7.0F } }, { "gone", {} } };
    EXPECT_EQ(gfc::editor::completePositions(flow, {}, all_stored),
              (Positions{ { "a", { .x = 5.0F, .y = 5.0F } }, { "b", { .x = 7.0F, .y = 7.0F } } }));

    const Positions partly_stored{ { "a", { .x = 5.0F, .y = 5.0F } } };
    const Positions completed = gfc::editor::completePositions(flow, {}, partly_stored);
    EXPECT_EQ(completed.at("a"), (Vec2{ .x = 5.0F, .y = 5.0F }));
    EXPECT_EQ(completed.at("b"), gfc::editor::autoLayout(flow, {}).at("b"));
}

TEST(Layout, BoundsCoverAllPlacedNodes)
{
    const std::vector<NodeView> views{ view("a"), view("b"), view("unplaced") };
    const Positions positions{ { "a", { .x = -10.0F, .y = 0.0F } }, { "b", { .x = 100.0F, .y = 100.0F } } };

    EXPECT_EQ(gfc::editor::bounds(views, positions), Rect::fromCorners({ .x = -10.0F, .y = 0.0F }, { .x = 200.0F, .y = 150.0F }));
    EXPECT_EQ(gfc::editor::bounds(views, {}), std::nullopt);
}

// --- Node views -----------------------------------------------------------------------------------

TEST(NodeViews, ShowEveryNodeOfTheExampleWithPinsValuesAndChecks)
{
    const Document document = openWithViews({ example() });
    const gfc::editor::NodeStyle style{};

    ASSERT_EQ(document.views().size(), document.flow().nodes.size());
    for (const NodeView & node_view : document.views())
    {
        EXPECT_GE(node_view.size.x, style.min_width) << node_view.id;
        EXPECT_LE(node_view.size.x, style.max_width) << node_view.id;
        EXPECT_FALSE(node_view.pins.empty()) << node_view.id;
        EXPECT_FALSE(node_view.rows.empty()) << node_view.id;
        for (const PinView & pin : node_view.pins)
        {
            EXPECT_TRUE(Rect::fromSize({}, node_view.size).contains(pin.offset)) << node_view.id << " " << pin.label;
        }
    }
    const NodeView & food = document.views().at(*document.scene().find("food"));
    EXPECT_EQ(food.status, NodeStatus::WARNING);
    ASSERT_EQ(food.badges.size(), 1U);
    EXPECT_EQ(food.badges.front().severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(document.views().at(*document.scene().find("gen")).status, NodeStatus::OK);
}

TEST(NodeViews, MarkLinkedPins)
{
    const Document document = openWithViews({ example() });
    const NodeView & stage = document.views().at(*document.scene().find("stage"));

    const auto supply = gfc::editor::findPin(stage, { .node = "stage", .pin = "supply", .index = 0 });

    ASSERT_TRUE(supply.has_value());
    EXPECT_TRUE(supply->linked);
    EXPECT_EQ(supply->direction, gfc::model::Direction::OUTPUT);
}

TEST(NodeViews, ShowAnUnknownNodeTypeAsAnError)
{
    const Document document = openWithViews({ example() });
    const gfc::editor::NodeViewBuilder builder{ document.workspace().catalog, fixedWidth, {} };
    gfc::model::Flow flow = flowOf({ "mystery" });

    const NodeView mystery = builder.build(document.workspace().catalog, {}, flow.nodes.front(), std::nullopt);

    EXPECT_EQ(mystery.status, NodeStatus::ERROR);
    EXPECT_TRUE(mystery.pins.empty());
    ASSERT_EQ(mystery.badges.size(), 1U);
    EXPECT_EQ(mystery.badges.front().severity, gfc::core::Severity::ERROR);
    EXPECT_EQ(mystery.badges.front().message, "unknown node type 'test.node'");
}

TEST(NodeViews, ShowOnlyParametersBeforeEvaluation)
{
    const Document document = openWithViews({ example() });
    const gfc::editor::NodeViewBuilder builder{ document.workspace().catalog, fixedWidth, {} };
    const gfc::core::OptionalRef<gfc::model::Node> found = document.flow().findNode("food");
    ASSERT_TRUE(found.has_value());
    const gfc::model::Node & food = *found;

    const NodeView unevaluated = builder.build(document.workspace().catalog, gfc::editor::linkedPins(document.flow()), food, std::nullopt);
    const NodeView evaluated = document.views().at(*document.scene().find("food"));

    EXPECT_EQ(unevaluated.status, NodeStatus::UNEVALUATED);
    EXPECT_TRUE(unevaluated.badges.empty());
    EXPECT_TRUE(std::ranges::all_of(unevaluated.rows,
                                    [](const gfc::editor::RowView & row)
                                    {
                                        return row.kind == gfc::editor::RowKind::PARAMETER;
                                    }));
    EXPECT_LT(unevaluated.rows.size(), evaluated.rows.size());
    const auto refs = [](const NodeView & node_view)
    {
        return node_view.pins | std::views::transform(&PinView::ref) | std::ranges::to<std::vector>();
    };
    EXPECT_EQ(refs(unevaluated), refs(evaluated)); // the same pins; outputs move with the narrower node
    EXPECT_FLOAT_EQ(unevaluated.pins.back().offset.x, unevaluated.size.x);
}

TEST(NodeViews, LeaveRoomForTheStatusDotNextToTheTitle)
{
    const Document document = openWithViews({ example() });
    const gfc::editor::NodeStyle style{};
    const gfc::editor::NodeViewBuilder builder{ document.workspace().catalog, fixedWidth, style };
    gfc::model::Node named = node("mystery"); // an unknown type: nothing but the title sets the width
    const auto width_of = [&](std::size_t length)
    {
        named.label = std::string(length, 'x');
        return builder.build(document.workspace().catalog, {}, named, std::nullopt).size.x;
    };
    constexpr std::size_t MEDIUM = 30;
    constexpr std::size_t VERY_LONG = 5000;
    const float title = fixedWidth(gfc::ui::FontRole::SEMIBOLD, style.title_size, std::string(MEDIUM, 'x')).x;

    EXPECT_GE(width_of(MEDIUM), title + (2.0F * style.padding) + style.status_gap + style.status_radius);
    EXPECT_FLOAT_EQ(width_of(VERY_LONG), style.max_width);
}

TEST(NodeViews, AreUnevaluatedWithoutAResult)
{
    EXPECT_EQ(gfc::editor::nodeStatus(std::nullopt), NodeStatus::UNEVALUATED);
    EXPECT_EQ(gfc::editor::categoryIndex(std::vector<std::string>{ "supply", "consumer" }, "consumer.three_phase"), 1U);
}

// --- Document -------------------------------------------------------------------------------------

/// @brief Counts the problems of a document that belong to a node (not to a file or a link).
/// @param[in] document  the document.
/// @return the number of node problems.
[[nodiscard]] std::size_t nodeProblems(const Document & document)
{
    const auto of_node = [](const gfc::editor::Problem & problem)
    {
        return problem.node.has_value();
    };
    return static_cast<std::size_t>(std::ranges::count_if(document.problems(), of_node));
}

TEST(Document, OpensTheExampleAndListsItsWarning)
{
    const Document document = openWithViews({ example() });

    ASSERT_TRUE(document.hasFlow());
    EXPECT_EQ(document.path().filename(), "festival.json");
    EXPECT_TRUE(document.evaluation().has_value());
    EXPECT_FALSE(document.dirty());
    EXPECT_FALSE(document.viewsStale());
    EXPECT_EQ(document.state().positions.size(), document.flow().nodes.size());
    EXPECT_TRUE(document.result("food").has_value());
    EXPECT_FALSE(document.result("missing").has_value());

    const std::vector<gfc::editor::Problem> problems = document.problems();
    ASSERT_EQ(problems.size(), 2U);
    EXPECT_EQ(problems.front().severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(problems.front().node, "food");
    EXPECT_EQ(problems.front().link, std::nullopt);
    // the voltage drop on the 75 m cable to the food court
    EXPECT_EQ(problems.back().severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(problems.back().source, "food.supply -> main.outlets[1]");
    EXPECT_EQ(problems.back().node, std::nullopt);
    EXPECT_EQ(problems.back().link, (gfc::model::PinRef{ .node = "main", .pin = "outlets", .index = 1 }));
    EXPECT_TRUE(problems.back().message.contains("voltage drop"));
}

/// @brief The input pin of the cable to the food court in the example.
/// @return the pin.
[[nodiscard]] gfc::model::PinRef foodFeed()
{
    return { .node = "main", .pin = "outlets", .index = 1 };
}

/// @brief The view of one link of a document.
/// @param[in] document  the document.
/// @param[in] to        the input pin of the link.
/// @return a copy of the view; the test fails if there is none.
[[nodiscard]] gfc::editor::LinkView linkViewOf(const Document & document, const gfc::model::PinRef & to)
{
    const auto found = std::ranges::find(document.linkViews(), to, &gfc::editor::LinkView::to);
    EXPECT_NE(found, document.linkViews().end());
    return found == document.linkViews().end() ? gfc::editor::LinkView{} : *found;
}

TEST(LinkViews, NameTheTypeAndShowNoCaptionUntilTheLinkIsEvaluated)
{
    gfc::model::Link cable = link("a", "b");
    cable.type = "cable";
    const gfc::model::Catalog no_libraries;

    const gfc::editor::LinkView unevaluated = gfc::editor::linkView(no_libraries, cable, std::nullopt);
    EXPECT_EQ(unevaluated.label, "cable"); // the type is not loaded, so its id stands for its title
    EXPECT_EQ(unevaluated.status, gfc::editor::NodeStatus::UNEVALUATED);
    EXPECT_TRUE(unevaluated.badges.empty());

    gfc::engine::LinkResult result;
    result.to = cable.to;
    result.diagnostics.push_back(gfc::core::error({}, "unknown link type 'cable'"));
    const gfc::editor::LinkView failed = gfc::editor::linkView(no_libraries, cable, result);
    EXPECT_EQ(failed.label, "cable"); // an empty caption adds nothing
    EXPECT_EQ(failed.status, gfc::editor::NodeStatus::ERROR);
    ASSERT_EQ(failed.badges.size(), 1U);
}

TEST(Document, ShowsTheLabelCaptionAndStateOfEveryLink)
{
    const Document document = openWithViews({ example() });

    ASSERT_EQ(document.linkViews().size(), document.flow().links.size());
    const gfc::editor::LinkView food = linkViewOf(document, foodFeed());
    EXPECT_EQ(food.label, "Food court feed · 75 m");
    EXPECT_EQ(food.status, gfc::editor::NodeStatus::WARNING);
    EXPECT_GT(food.label_size.x, 0.0F);
    ASSERT_TRUE(document.linkResult(foodFeed()).has_value());
    EXPECT_FALSE(gfc::editor::linkRows(document.workspace().catalog, *document.linkResult(foodFeed())).empty());
    ASSERT_EQ(food.badges.size(), 1U);
    EXPECT_EQ(food.badges.front().severity, gfc::core::Severity::WARNING);

    const gfc::editor::LinkView generator = linkViewOf(document, { .node = "gen", .pin = "outlets", .index = 0 });
    EXPECT_EQ(generator.label, "H07RN-F 5G35 · 10 m"); // no label of its own: the type's title
    EXPECT_EQ(generator.status, gfc::editor::NodeStatus::OK);

    const gfc::model::PinRef fridge{ .node = "food", .pin = "outlets", .index = 3 };
    const gfc::editor::LinkView plain = linkViewOf(document, fridge);
    EXPECT_EQ(plain.label, "");
    EXPECT_EQ(plain.status, gfc::editor::NodeStatus::OK);
    EXPECT_FALSE(document.linkResult(fridge).has_value());
}

TEST(Document, ChangesTheTypeAndTheParametersOfALink)
{
    Document document = openWithViews({ example() });

    ASSERT_TRUE(
        document.apply(gfc::editor::SetLinkParameter{ .to = foodFeed(), .values = { .name = "length", .text = "10 m" } }).has_value());
    document.refreshViews(fixedWidth, {});
    EXPECT_EQ(linkViewOf(document, foodFeed()).label, "Food court feed · 10 m");
    EXPECT_EQ(linkViewOf(document, foodFeed()).status, gfc::editor::NodeStatus::OK); // a short cable drops little

    ASSERT_TRUE(document.apply(gfc::editor::SetLinkType{ .to = foodFeed(), .type = "" }).has_value());
    document.refreshViews(fixedWidth, {});
    EXPECT_EQ(linkViewOf(document, foodFeed()).label, "Food court feed");
    EXPECT_FALSE(document.linkResult(foodFeed()).has_value());

    const auto refused = document.apply(gfc::editor::SetLinkType{ .to = foodFeed(), .type = "cable.unknown" });
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error(), "unknown link type 'cable.unknown'");

    document.undo();
    document.undo();
    document.refreshViews(fixedWidth, {});
    EXPECT_EQ(linkViewOf(document, foodFeed()).label, "Food court feed · 75 m");
}

TEST(Document, ForgetsTheSelectedLinkWhenItIsRemovedOrAnotherFlowIsActivated)
{
    Document document = openWithViews({ example() });
    document.state().selected_link = foodFeed();

    ASSERT_TRUE(
        document.apply(gfc::editor::SetLinkParameter{ .to = foodFeed(), .values = { .name = "length", .text = "20 m" } }).has_value());
    EXPECT_EQ(document.state().selected_link, foodFeed()); // the link still exists

    ASSERT_TRUE(document.apply(gfc::editor::DisconnectPin{ .to = foodFeed() }).has_value());
    EXPECT_EQ(document.state().selected_link, std::nullopt);

    document.state().selected_link = { .node = "gen", .pin = "outlets", .index = 0 };
    document.activate(0);
    EXPECT_EQ(document.state().selected_link, std::nullopt);
}

TEST(Document, ReportsUnreadablePathsAsProblems)
{
    const Document document = Document::open(std::vector<std::filesystem::path>{ "/nonexistent/gfc/path.json" }, formats());

    EXPECT_FALSE(document.hasFlow());
    EXPECT_FALSE(document.canUndo());
    EXPECT_FALSE(document.dirty());
    EXPECT_FALSE(document.linkResult(foodFeed()).has_value());
    ASSERT_FALSE(document.problems().empty());
    EXPECT_EQ(document.problems().front().severity, gfc::core::Severity::ERROR);
}

TEST(Document, ListsErrorsBeforeWarnings)
{
    const Document document =
        openWithViews({ example() / "libraries" / "power.events.json", std::filesystem::path{ GFC_TEST_DATA_DIR } / "overloaded.json" });

    const std::vector<gfc::editor::Problem> problems = document.problems();

    ASSERT_FALSE(problems.empty());
    EXPECT_EQ(problems.front().severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(std::ranges::is_sorted(problems, std::ranges::greater{}, &gfc::editor::Problem::severity));
}

TEST(Document, ReportsAFlowCheckWhoseNodeWasDeletedUntilItIsBack)
{
    Document document = openWithViews({ example() });
    const std::size_t before = document.problems().size();

    ASSERT_TRUE(document.apply(gfc::editor::RemoveNodes{ .ids = { "gen" } }).has_value());

    const gfc::editor::Problem problem = document.problems().front(); // errors come first
    EXPECT_EQ(problem.severity, gfc::core::Severity::ERROR);
    EXPECT_EQ(problem.source, "festival.json");
    EXPECT_EQ(problem.message, "check 'gen.load <= 0.7': node 'gen' does not exist");
    EXPECT_EQ(problem.node, std::nullopt);
    EXPECT_EQ(problem.link, std::nullopt);
    document.undo();
    EXPECT_EQ(document.problems().size(), before);
}

TEST(Document, ListsAFailedCheckOfTheFlow)
{
    Document document = openWithViews({ example() });

    ASSERT_TRUE(document.apply(gfc::editor::SetParameter{ .node = "light", .values = { .name = "P_phase", .text = "10 kW" } }).has_value());

    const std::vector<gfc::editor::Problem> problems = document.problems();
    EXPECT_TRUE(std::ranges::contains(problems,
                                      std::string{ "the plan needs 52 kW, but the grid connection allows only 40 kW" },
                                      &gfc::editor::Problem::message));
}

TEST(Document, SavesAndOpensAFlowWithACheckThatDoesNotFit)
{
    const ExampleCopy copy;
    Document document = openWithViews({ copy.root() });
    ASSERT_TRUE(document.apply(gfc::editor::RemoveNodes{ .ids = { "gen" } }).has_value());
    ASSERT_TRUE(document.save(formats()).has_value());

    const Document reopened = openWithViews({ copy.root() });

    ASSERT_TRUE(reopened.hasFlow());
    EXPECT_EQ(reopened.flow().checks.size(), 2U);
    EXPECT_EQ(reopened.problems(), document.problems());
}

TEST(Document, UndoesAndRedoesMoves)
{
    Document document = openWithViews({ example() });
    const Vec2 original = document.state().positions.at("gen");

    moveNode(document, "gen", { .x = 40.0F, .y = 0.0F });
    const Vec2 moved = document.state().positions.at("gen");
    EXPECT_EQ(moved, (Vec2{ .x = std::round(original.x + 40.0F), .y = std::round(original.y) })); // stored in whole units
    EXPECT_TRUE(document.dirty());
    EXPECT_TRUE(document.canUndo());

    document.undo();
    EXPECT_TRUE(document.viewsStale());
    EXPECT_FALSE(document.dirty());
    document.refreshViews(fixedWidth, {}); // completes the positions, as the session does every frame
    EXPECT_EQ(document.state().positions.at("gen"), original);

    document.redo();
    document.refreshViews(fixedWidth, {});
    EXPECT_EQ(document.state().positions.at("gen"), moved);
    EXPECT_FALSE(document.canRedo());
}

TEST(Document, RecordsNoStepWithoutAChange)
{
    Document document = openWithViews({ example() });
    moveNode(document, "gen", { .x = 10.0F, .y = 0.0F });

    EXPECT_FALSE(document.commitPositions());
    document.undo();
    EXPECT_FALSE(document.canUndo());
}

TEST(Document, ArrangesAutomaticallyAsOneStep)
{
    Document document = openWithViews({ example() });
    moveNode(document, "gen", { .x = 1000.0F, .y = 1000.0F });

    EXPECT_TRUE(document.autoArrange());

    EXPECT_EQ(document.state().positions, rounded(gfc::editor::autoLayout(document.flow(), document.views())));
    document.undo();
    EXPECT_TRUE(document.canUndo()); // only the arrangement was undone, the move is still there
}

TEST(Document, SavesTheLayoutAndReadsItBack)
{
    const ExampleCopy copy;
    Document document = openWithViews({ copy.root() });
    moveNode(document, "gen", { .x = 33.0F, .y = 0.0F });
    const Vec2 moved = document.state().positions.at("gen");

    ASSERT_TRUE(document.save(formats()).has_value());
    EXPECT_FALSE(document.dirty());

    const Document reopened = openWithViews({ copy.root() });
    EXPECT_EQ(reopened.state().positions.at("gen"), (Vec2{ .x = std::round(moved.x), .y = std::round(moved.y) })); // saved in whole units
    EXPECT_FALSE(reopened.dirty());
}

TEST(Document, ReportsAFlowThatCannotBeEvaluatedAtAll)
{
    const ExampleCopy copy;
    const std::filesystem::path file = copy.root() / "festival.json";
    std::string text{ std::istreambuf_iterator<char>{ std::ifstream{ file }.rdbuf() }, std::istreambuf_iterator<char>{} };
    const std::string fed_by_main = R"("from": "stage.supply", "to": "main.outlets[0]")";
    ASSERT_TRUE(text.contains(fed_by_main));
    text.replace(text.find(fed_by_main),
                 fed_by_main.size(),
                 R"("from": "stage.supply", "to": "food.outlets[4]")"); // food feeds stage feeds food
    std::ofstream{ file } << text;

    const Document document = openWithViews({ copy.root() });

    const std::vector<gfc::editor::Problem> problems = document.problems();
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems.front().severity, gfc::core::Severity::ERROR);
    EXPECT_EQ(problems.front().source, file.string());
    EXPECT_EQ(problems.front().node, std::nullopt);
}

TEST(Document, KeepsAtMostTheDefaultNumberOfUndoSteps)
{
    Document document = openWithViews({ example() });
    constexpr std::size_t STEPS = gfc::editor::FlowHistory::DEFAULT_LIMIT + 1;
    for (std::size_t step = 0; step < STEPS; ++step)
    {
        moveNode(document, "gen", { .x = 1.0F, .y = 0.0F });
    }

    std::size_t undone = 0;
    while (document.canUndo())
    {
        document.undo();
        ++undone;
    }
    EXPECT_EQ(undone, STEPS - 1); // the oldest step is forgotten
}

TEST(Document, KeepsUnsavedChangesWhenSwitchingFlows)
{
    const ExampleCopy copy;
    std::filesystem::copy_file(copy.root() / "festival.json", copy.root() / "second.json");
    Document document = openWithViews({ copy.root() });
    ASSERT_EQ(document.workspace().flows.size(), 2U);
    const std::size_t first = document.activeIndex();
    moveNode(document, "gen", { .x = 50.0F, .y = 0.0F });
    ASSERT_TRUE(document.dirty());

    document.activate(1 - first);
    document.activate(first);
    document.refreshViews(fixedWidth, {});

    const Document unmoved = openWithViews({ copy.root() / "festival.json", copy.root() / "power.events.json" });
    const float expected = std::round(unmoved.state().positions.at("gen").x + 50.0F); // a flow stores whole numbers
    EXPECT_EQ(document.state().positions.at("gen").x, expected);
    EXPECT_TRUE(document.dirty()) << "the moved node is not in the file, so the flow must still count as unsaved";
}

TEST(Document, KeepsTheUndoHistoryOfEveryFlow)
{
    const ExampleCopy copy;
    std::filesystem::copy_file(copy.root() / "festival.json", copy.root() / "second.json");
    Document document = openWithViews({ copy.root() });
    const std::size_t first = document.activeIndex();
    const gfc::model::Flow original = document.flow();
    moveNode(document, "gen", { .x = 50.0F, .y = 0.0F });
    const gfc::model::Flow moved = document.flow();

    document.activate(1 - first);
    EXPECT_FALSE(document.canUndo()); // nothing changed in this flow
    document.newFlow();
    EXPECT_FALSE(document.canUndo());
    document.activate(first);

    ASSERT_TRUE(document.canUndo());
    document.undo();
    EXPECT_EQ(document.flow(), original);
    EXPECT_FALSE(document.hasUnsavedChanges());

    document.activate(1 - first);
    document.activate(first);
    ASSERT_TRUE(document.canRedo());
    document.redo();
    EXPECT_EQ(document.flow(), moved);
}

TEST(Document, CountsAndSavesTheChangesOfEveryFlow)
{
    const ExampleCopy copy;
    std::filesystem::copy_file(copy.root() / "festival.json", copy.root() / "second.json");
    Document document = openWithViews({ copy.root() });
    EXPECT_FALSE(document.hasUnsavedChanges());
    moveNode(document, "gen", { .x = 50.0F, .y = 0.0F });
    document.activate(1 - document.activeIndex());
    document.refreshViews(fixedWidth, {});
    EXPECT_FALSE(document.dirty());
    EXPECT_TRUE(document.hasUnsavedChanges()); // the flow edited before is still unsaved
    moveNode(document, "gen", { .x = 0.0F, .y = 50.0F });

    const auto written = document.saveAll(formats());

    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(*written, 2U);
    EXPECT_FALSE(document.hasUnsavedChanges());
    EXPECT_EQ(document.saveAll(formats()), 0U); // nothing left to write
}

TEST(Document, ReportsTheFirstFlowThatCannotBeSaved)
{
    std::optional<ExampleCopy> copy{ std::in_place };
    Document document = openWithViews({ copy->root() });
    moveNode(document, "gen", { .x = 50.0F, .y = 0.0F });
    copy.reset(); // the folder is gone

    EXPECT_FALSE(document.saveAll(formats()).has_value());
    EXPECT_TRUE(document.hasUnsavedChanges());
}

TEST(Document, RejectsAnInvalidFlowIndex)
{
    Document document = openWithViews({ example() });

    EXPECT_CONTRACT_VIOLATION(document.activate(1));
    EXPECT_CONTRACT_VIOLATION(document.undo());
}

// --- Edits ----------------------------------------------------------------------------------------

/// @brief A node of a type with parameter texts.
/// @param[in] id          the node id.
/// @param[in] type        the node type id.
/// @param[in] parameters  parameter names and value texts.
/// @return the node.
[[nodiscard]] gfc::model::Node
    typedNode(std::string id, std::string type, std::initializer_list<std::pair<std::string, std::string>> parameters = {})
{
    gfc::model::Node result = node(std::move(id));
    result.type = std::move(type);
    for (const auto & [name, text] : parameters)
    {
        result.parameters.insert_or_assign(name, gfc::model::ParameterValue{ .value = {}, .text = text });
    }
    return result;
}

/// @brief A pin reference.
/// @param[in] node   the node id.
/// @param[in] pin    the pin name.
/// @param[in] index  the index within a pin group.
/// @return the reference.
[[nodiscard]] gfc::model::PinRef pin(std::string node, std::string pin, std::size_t index = 0)
{
    return { .node = std::move(node), .pin = std::move(pin), .index = index };
}

/// @brief A coffee machine on phase 3 for the free fifth outlet of the food court: it balances the phases,
/// so the imbalance warning of the example disappears when it is connected.
/// @return the edit that places it.
[[nodiscard]] gfc::editor::PlaceNode balancingConsumer()
{
    return {
        .node = typedNode("kettle", "consumer.single_phase", { { "P", "4 kW" }, { "phase", "3" } }),
        .position = { .x = 900.0F, .y = 700.0F },
    };
}

/// @brief The link from the balancing consumer into the food court.
/// @return the link.
[[nodiscard]] gfc::model::Link balancingLink()
{
    return { .from = pin("kettle", "supply"), .to = pin("food", "outlets", 4), .type = {}, .label = {}, .parameters = {} };
}

TEST(Edits, FindFreeIdsForNewNodes)
{
    gfc::model::Flow flow = flowOf({ "three_phase_1", "three_phase_3" });

    EXPECT_EQ(gfc::editor::newNodeId(flow, "consumer.three_phase"), "three_phase_2");
    EXPECT_EQ(gfc::editor::newNodeId(flow, "plain"), "plain_1");
    EXPECT_EQ(gfc::editor::newNodeId(flow, "trailing."), "node_1");
}

TEST(Edits, ApplyTheModelRules)
{
    const Document document = openWithViews({ example() });
    const gfc::model::Catalog & catalog = document.workspace().catalog;
    const gfc::model::Flow & flow = document.flow();
    const gfc::editor::PlaceNode known_type{ .node = typedNode("x", "consumer.three_phase"), .position = {} };
    const gfc::editor::PlaceNode unknown_type{ .node = typedNode("x", "no.such_type"), .position = {} };
    const gfc::editor::RemoveNodes with_unknown{ .ids = { "gen", "missing" } };
    const gfc::editor::DisconnectPin linked{ .to = pin("food", "outlets", 0) };
    const gfc::editor::DisconnectPin free{ .to = pin("food", "outlets", 5) };

    EXPECT_TRUE(known_type.apply(catalog, flow).has_value());
    EXPECT_FALSE(unknown_type.apply(catalog, flow).has_value());
    EXPECT_FALSE(with_unknown.apply(catalog, flow).has_value());
    EXPECT_TRUE(linked.apply(catalog, flow).has_value());
    EXPECT_FALSE(free.apply(catalog, flow).has_value());
}

TEST(Document, PlacesANodeAsOneUndoStep)
{
    Document document = openWithViews({ example() });
    const Positions before = document.state().positions;

    ASSERT_TRUE(document.apply(balancingConsumer()).has_value());

    EXPECT_TRUE(document.flow().findNode("kettle").has_value());
    EXPECT_TRUE(document.result("kettle").has_value()); // evaluated again
    EXPECT_TRUE(document.viewsStale());
    document.refreshViews(fixedWidth, {});
    EXPECT_EQ(document.state().positions.at("kettle"), (Vec2{ .x = 900.0F, .y = 700.0F }));
    EXPECT_EQ(document.state().positions.at("gen"), rounded(before).at("gen")); // the others stay where they were

    document.undo();
    EXPECT_FALSE(document.flow().findNode("kettle").has_value());
    EXPECT_FALSE(document.result("kettle").has_value());
    EXPECT_FALSE(document.canUndo());
}

TEST(Document, LeavesTheFlowUnchangedWhenAnEditIsRefused)
{
    Document document = openWithViews({ example() });

    const auto refused = document.apply(gfc::editor::PlaceNode{ .node = typedNode("gen", "consumer.three_phase"), .position = {} });

    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error(), "node 'gen' already exists");
    EXPECT_FALSE(document.canUndo());
    EXPECT_FALSE(document.dirty());
}

TEST(Document, EvaluatesAgainAfterConnectingDisconnectingAndUndoing)
{
    Document document = openWithViews({ example() });
    ASSERT_EQ(nodeProblems(document), 1U); // the imbalance of the food court
    ASSERT_TRUE(document.apply(balancingConsumer()).has_value());

    ASSERT_TRUE(document.apply(gfc::editor::ConnectPins{ .link = balancingLink() }).has_value());
    EXPECT_EQ(nodeProblems(document), 0U);

    ASSERT_TRUE(document.apply(gfc::editor::DisconnectPin{ .to = balancingLink().to }).has_value());
    EXPECT_EQ(nodeProblems(document), 1U);

    document.undo();
    EXPECT_EQ(nodeProblems(document), 0U);
}

TEST(Document, RefusesPinsThatDoNotFit)
{
    Document document = openWithViews({ example() });

    const auto refused = document.apply(gfc::editor::ConnectPins{
        .link = { .from = pin("food", "supply"), .to = pin("stage", "outlets", 2), .type = {}, .label = {}, .parameters = {} },
    });

    ASSERT_FALSE(refused.has_value());
    EXPECT_TRUE(refused.error().contains("connectors do not fit")) << refused.error();
}

TEST(Document, SetsParametersTheUserTyped)
{
    Document document = openWithViews({ example() });

    ASSERT_TRUE(document.apply(gfc::editor::SetParameter{ .node = "coffee", .values = { .name = "P", .text = "1 kW" } }).has_value());
    EXPECT_EQ(document.flow().findNode("coffee")->parameters.at("P").text, "1 kW");

    EXPECT_FALSE(document.apply(gfc::editor::SetParameter{ .node = "coffee", .values = { .name = "P", .text = "2 apples" } }).has_value());
    EXPECT_FALSE(document.apply(gfc::editor::SetParameter{ .node = "coffee", .values = { .name = "colour", .text = "1" } }).has_value());
}

TEST(Document, RemovesNodesWithTheirLinksPositionsAndSelection)
{
    Document document = openWithViews({ example() });
    document.state().selection = { "food", "coffee" };

    ASSERT_TRUE(document.apply(gfc::editor::RemoveNodes{ .ids = { "food", "coffee" } }).has_value());

    const auto touches_food = [](const gfc::model::Link & any_link)
    {
        return any_link.from.node == "food" || any_link.to.node == "food";
    };
    EXPECT_FALSE(std::ranges::any_of(document.flow().links, touches_food));
    EXPECT_FALSE(document.state().positions.contains("food"));
    EXPECT_TRUE(document.state().selection.empty());

    document.undo();
    document.refreshViews(fixedWidth, {});
    EXPECT_TRUE(document.state().positions.contains("food"));
    EXPECT_EQ(document.flow().links.size(), 9U);
}

// --- Session --------------------------------------------------------------------------------------

/// Owns a session, as a front-end's workbench does, so the editor's commands can run on it.
class Bench
{
public:
    /// @brief Starts a session without documents.
    /// @param[in] formats  the supported file formats.
    explicit Bench(gfc::data::FormatSet formats) :
        _session(std::move(formats))
    {}

    /// @brief The session.
    /// @return the session.
    [[nodiscard]] Session & session() noexcept
    {
        return _session;
    }

    /// @brief The session.
    /// @return the session.
    [[nodiscard]] const Session & session() const noexcept
    {
        return _session;
    }

private:
    Session _session; ///< The session.
};

static_assert(gfc::editor::SessionOwner<Bench>);

/// @brief The editor's commands, registered for a Bench.
/// @return the registry.
[[nodiscard]] const gfc::ui::CommandRegistry<Bench> & editorCommands()
{
    static const gfc::ui::CommandRegistry<Bench> s_REGISTRY = []
    {
        gfc::ui::CommandRegistry<Bench> commands;
        const auto added = gfc::editor::addEditorCommands(commands);
        EXPECT_TRUE(added.has_value());
        return commands;
    }();
    return s_REGISTRY;
}

/// @brief Tells whether an editor command can run.
/// @param[in] bench  the owner of the session.
/// @param[in] id     the command id.
/// @return true if it is enabled.
[[nodiscard]] bool enabled(const Bench & bench, std::string_view id)
{
    const auto command = editorCommands().find(CommandId{ std::string{ id } });
    return command.has_value() && command->enabled(bench);
}

/// @brief Runs an editor command.
/// @param[in,out] bench  the owner of the session.
/// @param[in]     id     the command id.
/// @return true if it ran (it exists and was enabled).
bool run(Bench & bench, std::string_view id)
{
    return editorCommands().run(CommandId{ std::string{ id } }, bench);
}

/// Size of the editor view in the session tests, in pixels.
constexpr Vec2 VIEW_SIZE{ .x = 1000.0F, .y = 700.0F };

/// A session with the example opened in a temporary folder and one frame processed, so the views are built
/// and the view is fitted.
class OpenSession : public ::testing::Test
{
protected:
    ExampleCopy copy;
    Bench bench{ formats() };

    /// @brief Opens the copy of the example and processes the first frame.
    void SetUp() override
    {
        const std::vector<std::filesystem::path> paths{ copy.root() };
        session().open(paths);
        frame(at({ .x = -1.0F, .y = -1.0F }));
    }

    /// @brief The session under test.
    /// @return the session.
    [[nodiscard]] Session & session() noexcept
    {
        return bench.session();
    }

    /// @brief Processes one frame.
    /// @param[in] input  the pointer state.
    /// @return what the frame changed.
    InteractionResult frame(const PointerInput & input)
    {
        return session().update(input, VIEW_SIZE, fixedWidth);
    }

    /// @brief Tells whether an editor command can run.
    /// @param[in] id  the command id.
    /// @return true if it is enabled.
    [[nodiscard]] bool enabled(std::string_view id) const
    {
        return ::enabled(bench, id);
    }

    /// @brief Runs an editor command, expecting it to be enabled.
    /// @param[in] id  the command id.
    void run(std::string_view id)
    {
        EXPECT_TRUE(::run(bench, id)) << id;
    }

    /// @brief Drags the node "gen" 40 pixels down, which records one undo step.
    void dragGen()
    {
        const Vec2 start = centreOf("gen");
        frame(press(start));
        frame(hold(start + Vec2{ .x = 0.0F, .y = 40.0F }));
        frame(at({}));
        ASSERT_TRUE(session().document().dirty());
    }

    /// @brief The view position of the centre of a node.
    /// @param[in] id  the node id.
    /// @return the centre in view coordinates.
    [[nodiscard]] Vec2 centreOf(std::string_view id)
    {
        const Scene scene = session().document().scene();
        return session().document().state().canvas.toView(scene.rect(*scene.find(id)).center());
    }

    /// @brief The view position of a pin.
    /// @param[in] ref  the pin.
    /// @return its centre in view coordinates.
    [[nodiscard]] Vec2 pinOf(const gfc::model::PinRef & ref)
    {
        const Scene scene = session().document().scene();
        return session().document().state().canvas.toView(scene.pinCenter(ref).value());
    }

    /// @brief Drags the pointer from one pin to another and holds it there.
    /// @param[in] from  the start pin.
    /// @param[in] to    the target pin.
    void dragLink(const gfc::model::PinRef & from, const gfc::model::PinRef & to)
    {
        frame(press(pinOf(from)));
        frame(hold(pinOf(to)));
    }
};

TEST(EditorCommands, AreRegisteredWithMenusAndShortcuts)
{
    const gfc::ui::CommandRegistry<Bench> & registry = editorCommands();

    EXPECT_EQ(std::ranges::distance(registry.commands()), 10);
    EXPECT_EQ(registry.menus(), (std::vector<std::string>{ "File", "Edit", "View" }));
    EXPECT_EQ(registry.shortcut(CommandId{ std::string{ gfc::editor::command_id::UNDO } }), gfc::editor::ctrl(gfc::ui::Key::Z));
    const auto delete_command = registry.boundTo(gfc::editor::plain(gfc::ui::Key::DEL));
    ASSERT_TRUE(delete_command.has_value());
    EXPECT_EQ(delete_command->info().label, "Delete");

    gfc::ui::CommandRegistry<Bench> twice = registry;
    EXPECT_FALSE(gfc::editor::addEditorCommands(twice).has_value()); // the ids are taken
}

TEST(Session, OffersNoCommandWithoutADocument)
{
    Bench bench{ formats() };
    Session & session = bench.session();

    for (const auto & command : editorCommands().commands())
    {
        EXPECT_FALSE(command.enabled(bench)) << command.info().label;
    }
    EXPECT_EQ(session.update(at({}), VIEW_SIZE, fixedWidth).hovered_node, std::nullopt);
    EXPECT_TRUE(session.paint(gfc::ui::DARK_PALETTE).commands().empty());
    EXPECT_CONTRACT_VIOLATION(session.undo());
    EXPECT_CONTRACT_VIOLATION(session.placeNode("consumer.three_phase", {}));
    EXPECT_CONTRACT_VIOLATION(session.deleteSelection());
    session.focus("gen"); // ignored without a flow
    session.selectLink(foodFeed());
    session.focusLink(foodFeed());
    EXPECT_FALSE(session.document().state().hasSelection());
}

TEST(Session, ReportsLoadErrors)
{
    Bench bench{ formats() };
    Session & session = bench.session();
    const std::vector<std::filesystem::path> paths{ "/nonexistent/gfc/path.json" };

    session.open(paths);

    ASSERT_TRUE(session.notice().has_value());
    EXPECT_EQ(session.notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(enabled(bench, gfc::editor::command_id::RELOAD));
}

TEST_F(OpenSession, ConfirmsTheLoadAndFitsAllNodesIntoTheView)
{
    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->text, "Loaded 1 library file(s) and 1 flow file(s)");

    const auto area = gfc::editor::bounds(session().document().views(), session().document().state().positions);
    ASSERT_TRUE(area.has_value());
    const Rect shown = session().document().state().canvas.toView(*area);
    EXPECT_GE(shown.min.x, 0.0F);
    EXPECT_GE(shown.min.y, 0.0F);
    EXPECT_LE(shown.max.x, VIEW_SIZE.x);
    EXPECT_LE(shown.max.y, VIEW_SIZE.y);
}

TEST_F(OpenSession, PaintsABalancedClippedDrawList)
{
    const gfc::ui::DrawList list = session().paint(gfc::ui::LIGHT_PALETTE);

    ASSERT_GT(list.commands().size(), 2U);
    EXPECT_TRUE(std::holds_alternative<gfc::ui::PushClipCommand>(list.commands().front()));
    EXPECT_TRUE(std::holds_alternative<gfc::ui::PopClipCommand>(list.commands().back()));
    EXPECT_EQ(list.clipDepth(), 0U);
    const auto is_text = [](const gfc::ui::DrawCommand & command)
    {
        return std::holds_alternative<gfc::ui::TextCommand>(command);
    };
    EXPECT_TRUE(std::ranges::any_of(list.commands(), is_text));
}

TEST_F(OpenSession, PaintsAtEveryZoomAndWithAnOverlay)
{
    constexpr std::array ZOOMS{ Canvas::MIN_ZOOM, 0.5F, 1.0F, Canvas::MAX_ZOOM };
    for (const float zoom : ZOOMS)
    {
        Canvas & canvas =
            const_cast<Document &>(session().document()).state().canvas; // NOLINT(cppcoreguidelines-pro-type-const-cast): test-only zoom
        canvas.zoomAt(VIEW_SIZE * 0.5F, zoom / canvas.zoom());
        run(gfc::editor::command_id::SELECT_ALL);
        frame(at(centreOf("food")));

        EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty()) << zoom;
    }
}

TEST_F(OpenSession, SelectsAllAndClears)
{
    EXPECT_FALSE(enabled(gfc::editor::command_id::CLEAR_SELECTION));

    run(gfc::editor::command_id::SELECT_ALL);
    EXPECT_EQ(session().document().state().selection.size(), session().document().flow().nodes.size());

    run(gfc::editor::command_id::CLEAR_SELECTION);
    EXPECT_TRUE(session().document().state().selection.empty());
}

TEST_F(OpenSession, SelectsFocusesAndDeletesALink)
{
    const gfc::model::PinRef food_feed = foodFeed();
    session().selectLink({ .node = "main", .pin = "outlets", .index = 7 }); // no link ends there
    EXPECT_FALSE(session().document().state().hasSelection());

    session().focusLink(food_feed);
    EXPECT_EQ(session().document().state().selected_link, food_feed);
    const auto link = session().document().flow().findLink(food_feed);
    ASSERT_TRUE(link.has_value());
    const Scene scene = session().document().scene();
    const Vec2 middle = gfc::editor::bezierPoint(scene.curve(*link).value(), 0.5F);
    expectNear(session().document().state().canvas.toView(middle), VIEW_SIZE * 0.5F);

    session().select("gen");
    EXPECT_EQ(session().document().state().selected_link, std::nullopt);
    session().selectLink(food_feed);
    EXPECT_TRUE(session().document().state().selection.empty());
    EXPECT_TRUE(enabled(gfc::editor::command_id::CLEAR_SELECTION));

    const std::size_t links = session().document().flow().links.size();
    run(gfc::editor::command_id::DELETE_SELECTION);
    EXPECT_EQ(session().document().flow().links.size(), links - 1);
    EXPECT_FALSE(session().document().state().hasSelection());

    session().focusLink(food_feed); // removed: ignored
    EXPECT_FALSE(session().document().state().hasSelection());
}

TEST_F(OpenSession, MovesTheEndOfTheSelectedCableToAnotherOutlet)
{
    run(gfc::editor::command_id::RESET_ZOOM);
    const gfc::model::PinRef free_outlet{ .node = "main", .pin = "outlets", .index = 2 };
    session().selectLink(foodFeed());
    frame(at({ .x = -1.0F, .y = -1.0F }));

    frame(press(pinOf(foodFeed())));
    frame(hold(pinOf(free_outlet)));
    ASSERT_TRUE(session().overlay().dragged_link.has_value());
    EXPECT_EQ(session().overlay().dragged_link->verdict, gfc::editor::LinkVerdict::FITS);
    EXPECT_EQ(session().overlay().rewired_link, foodFeed());
    EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty());
    frame(at(pinOf(free_outlet)));

    EXPECT_FALSE(session().document().flow().findLink(foodFeed()).has_value());
    const auto moved = session().document().flow().findLink(free_outlet);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(moved->type, "cable.h07rn_f.5g4");
    EXPECT_EQ(moved->label, "Food court feed");
    EXPECT_EQ(moved->parameters.at("length").text, "75 m");
    EXPECT_EQ(session().document().state().selected_link, free_outlet);
    EXPECT_EQ(session().overlay().rewired_link, std::nullopt);

    run(gfc::editor::command_id::UNDO);
    EXPECT_TRUE(session().document().flow().findLink(foodFeed()).has_value());
}

TEST_F(OpenSession, TellsWhyAnEndOfTheSelectedCableCannotMoveThere)
{
    run(gfc::editor::command_id::RESET_ZOOM);
    const gfc::model::PinRef stage_outlet{ .node = "stage", .pin = "outlets", .index = 2 };
    session().selectLink(foodFeed());
    frame(at({ .x = -1.0F, .y = -1.0F }));
    const gfc::model::Flow before = session().document().flow();

    frame(press(pinOf(foodFeed())));
    frame(hold(pinOf(stage_outlet)));
    ASSERT_TRUE(session().overlay().dragged_link.has_value());
    EXPECT_EQ(session().overlay().dragged_link->verdict, gfc::editor::LinkVerdict::REFUSED);
    ASSERT_TRUE(session().linkHint().has_value());
    frame(at(pinOf(stage_outlet)));

    EXPECT_EQ(session().document().flow(), before);
    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::WARNING);
}

TEST_F(OpenSession, PaintsTheLabelOfACableOnItsWire)
{
    run(gfc::editor::command_id::RESET_ZOOM);
    session().selectLink(foodFeed());
    frame(at({ .x = -1.0F, .y = -1.0F }));

    const gfc::ui::DrawList list = session().paint(gfc::ui::DARK_PALETTE);

    const auto is_label = [](const gfc::ui::DrawCommand & command)
    {
        const auto * text = std::get_if<gfc::ui::TextCommand>(&command);
        return text != nullptr && text->text == "Food court feed · 75 m";
    };
    EXPECT_TRUE(std::ranges::any_of(list.commands(), is_label));
}

TEST_F(OpenSession, PaintsALinkThatCannotBeEvaluatedInTheErrorColour)
{
    // The current of the cable divides by its voltage.
    ASSERT_TRUE(session().apply(gfc::editor::SetLinkParameter{ .to = foodFeed(), .values = { .name = "U_phase", .text = "0 V" } }));
    frame(at({ .x = -1.0F, .y = -1.0F }));

    EXPECT_EQ(linkViewOf(session().document(), foodFeed()).status, gfc::editor::NodeStatus::ERROR);
    const auto of_the_link = [](const gfc::editor::Problem & problem)
    {
        return problem.link == foodFeed() && problem.severity == gfc::core::Severity::ERROR;
    };
    EXPECT_TRUE(std::ranges::any_of(session().document().problems(), of_the_link));
    EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty());
}

TEST_F(OpenSession, ResetsTheZoomAroundTheViewCentre)
{
    const Vec2 centre = session().document().state().canvas.toCanvas(VIEW_SIZE * 0.5F);

    run(gfc::editor::command_id::RESET_ZOOM);

    EXPECT_FLOAT_EQ(session().document().state().canvas.zoom(), 1.0F);
    expectNear(session().document().state().canvas.toCanvas(VIEW_SIZE * 0.5F), centre);
}

TEST_F(OpenSession, RecordsADragAsOneUndoStep)
{
    const Vec2 start = centreOf("gen");
    const Vec2 before = session().document().state().positions.at("gen");

    frame(press(start));
    frame(hold(start + Vec2{ .x = 30.0F, .y = 0.0F }));
    EXPECT_FALSE(enabled(gfc::editor::command_id::SAVE)); // no command runs during a drag
    frame(at(start + Vec2{ .x = 30.0F, .y = 0.0F }));

    ASSERT_TRUE(enabled(gfc::editor::command_id::UNDO));
    EXPECT_TRUE(enabled(gfc::editor::command_id::SAVE));
    EXPECT_GT(session().document().state().positions.at("gen").x, before.x);

    run(gfc::editor::command_id::UNDO);
    EXPECT_TRUE(session().paint(gfc::ui::DARK_PALETTE).commands().empty()); // views are rebuilt in the next update
    frame(at({}));
    EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty());
    EXPECT_EQ(session().document().state().positions.at("gen"), before);

    run(gfc::editor::command_id::REDO);
    frame(at({}));
    EXPECT_GT(session().document().state().positions.at("gen").x, before.x);
}

TEST_F(OpenSession, SavesAndConfirms)
{
    run(gfc::editor::command_id::AUTO_ARRANGE);
    if (!enabled(gfc::editor::command_id::SAVE)) // the example may already be arranged automatically
    {
        frame(press(centreOf("gen")));
        frame(hold(centreOf("gen") + Vec2{ .x = 0.0F, .y = 40.0F }));
        frame(at({}));
    }

    run(gfc::editor::command_id::SAVE);

    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::INFO);
    EXPECT_TRUE(session().notice()->text.starts_with("Saved "));
    EXPECT_FALSE(enabled(gfc::editor::command_id::SAVE));
}

TEST_F(OpenSession, RestoresTheChangesOfEveryFlow)
{
    ASSERT_TRUE(session().placeNode("consumer.three_phase", {}));
    const gfc::model::Flow edited = session().document().flow();
    session().newFlow();
    ASSERT_TRUE(session().placeNode("consumer.three_phase", {}));
    const gfc::model::Flow added = session().document().flow();
    const gfc::editor::Recovery changes = session().document().unsavedChanges();
    ASSERT_EQ(changes.flows.size(), 2U);
    EXPECT_EQ(gfc::editor::decodeRecovery(gfc::editor::encodeRecovery(changes)), changes);

    Session next{ formats() };
    EXPECT_TRUE(next.restore(changes));

    EXPECT_EQ(next.document().workspace().flows.size(), session().document().workspace().flows.size());
    EXPECT_EQ(next.document().flow(), edited); // the first restored flow is shown
    EXPECT_TRUE(next.document().hasUnsavedChanges());
    next.activateFlow(next.document().workspace().flows.size() - 1);
    EXPECT_EQ(next.document().flow(), added);
    EXPECT_FALSE(next.document().hasFile());
    next.undo();
    EXPECT_TRUE(next.document().flow().nodes.empty());
}

TEST_F(OpenSession, WarnsIfTheLibraryIsAnotherOneThanBeforeTheCrash)
{
    ASSERT_TRUE(session().placeNode("consumer.three_phase", {}));
    gfc::editor::Recovery changes = session().document().unsavedChanges();
    std::string text = gfc::io::json::Json::write(changes.flows.front().content);
    const std::string_view loaded = R"("version": "0.2.0")";
    ASSERT_TRUE(text.contains(loaded));
    text.replace(text.find(loaded), loaded.size(), R"("version": "0.1.0")");
    changes.flows.front().content = gfc::io::json::Json::parse(text, "recovery").value();

    Session next{ formats() };
    ASSERT_TRUE(next.restore(changes));

    const std::string expected = "the flow was made with library 'power.events' 0.1.0, but 0.2.0 is loaded: check the results";
    EXPECT_TRUE(std::ranges::contains(next.document().problems(), expected, &gfc::editor::Problem::message));
}

TEST_F(OpenSession, RestoresAFlowWhoseFileIsGone)
{
    ASSERT_TRUE(session().placeNode("consumer.three_phase", {}));
    const gfc::model::Flow edited = session().document().flow();
    const gfc::editor::Recovery changes = session().document().unsavedChanges();
    const std::filesystem::path file = session().document().path();
    std::filesystem::remove(file);

    Session next{ formats() };
    ASSERT_TRUE(next.restore(changes));

    EXPECT_EQ(next.document().flow(), edited);
    next.save(); // writes the file again
    EXPECT_TRUE(std::filesystem::exists(file));
}

TEST(Recovery, RejectsIncompleteDocuments)
{
    const auto parse = [](std::string_view text)
    {
        const auto document = gfc::io::json::Json::parse(text, "recovery.json");
        return gfc::editor::decodeRecovery(document.value());
    };
    EXPECT_TRUE(parse(R"({"format": "gfc.recovery/1", "sources": ["a"], "flows": [{"path": "", "flow": null}]})").has_value());
    EXPECT_FALSE(parse(R"([])").has_value());
    EXPECT_FALSE(parse(R"({"format": "gfc.flow/1", "sources": [], "flows": []})").has_value());
    EXPECT_FALSE(parse(R"({"format": "gfc.recovery/1", "flows": []})").has_value());
    EXPECT_FALSE(parse(R"({"format": "gfc.recovery/1", "sources": []})").has_value());
    EXPECT_FALSE(parse(R"({"format": "gfc.recovery/1", "sources": [1], "flows": []})").has_value());
    EXPECT_FALSE(parse(R"({"format": "gfc.recovery/1", "sources": [], "flows": [{"flow": null}]})").has_value());
    EXPECT_FALSE(parse(R"({"format": "gfc.recovery/1", "sources": [], "flows": [{"path": ""}]})").has_value());
}

TEST_F(OpenSession, ReportsAFailedSave)
{
    frame(press(centreOf("gen")));
    frame(hold(centreOf("gen") + Vec2{ .x = 0.0F, .y = 40.0F }));
    frame(at({}));
    std::filesystem::remove_all(copy.root()); // the file's folder is gone

    run(gfc::editor::command_id::SAVE);

    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(enabled(gfc::editor::command_id::SAVE)); // still unsaved
}

TEST_F(OpenSession, ReloadAsksBeforeDiscardingChanges)
{
    const Vec2 before = session().document().state().positions.at("gen");
    dragGen();

    run(gfc::editor::command_id::RELOAD);
    ASSERT_EQ(session().pending(), gfc::editor::GuardedAction{ gfc::editor::OpenPaths{ .paths = { copy.root() } } });
    EXPECT_TRUE(session().document().hasUnsavedChanges()); // nothing reloaded yet
    for (const auto & command : editorCommands().commands())
    {
        EXPECT_FALSE(command.enabled(bench)) << command.info().label; // until answered
    }

    EXPECT_FALSE(session().answer(gfc::editor::Answer::DISCARD));
    frame(at({}));

    EXPECT_EQ(session().pending(), std::nullopt);
    EXPECT_EQ(session().document().state().positions.at("gen"), before);
    EXPECT_FALSE(enabled(gfc::editor::command_id::UNDO));
}

TEST_F(OpenSession, CancelKeepsTheChanges)
{
    dragGen();
    const std::vector<std::filesystem::path> other{ example() };

    session().requestOpen(other);
    EXPECT_FALSE(session().answer(gfc::editor::Answer::CANCEL));

    EXPECT_EQ(session().pending(), std::nullopt);
    EXPECT_TRUE(session().document().dirty());
    EXPECT_EQ(session().document().sources().front(), copy.root());
}

TEST_F(OpenSession, SaveWritesTheChangesBeforeOpening)
{
    dragGen();
    const Vec2 moved = session().document().state().positions.at("gen");
    const std::vector<std::filesystem::path> same{ copy.root() };

    session().requestOpen(same);
    EXPECT_FALSE(session().answer(gfc::editor::Answer::SAVE));
    frame(at({}));

    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->text, "Loaded 1 library file(s) and 1 flow file(s)");
    EXPECT_FALSE(session().document().hasUnsavedChanges());
    EXPECT_EQ(session().document().state().positions.at("gen"), moved); // read back from the saved file
}

TEST_F(OpenSession, EveryCommandWaitsForTheAnswerToAQuestion)
{
    run(gfc::editor::command_id::SELECT_ALL);
    dragGen();
    ASSERT_FALSE(session().requestQuit());

    for (const gfc::ui::Command<Bench> & command : editorCommands().commands())
    {
        EXPECT_FALSE(command.enabled(bench)) << command.info().id.get();
    }
}

TEST_F(OpenSession, AFailedSaveCancelsTheQuit)
{
    dragGen();
    std::filesystem::remove_all(copy.root());

    ASSERT_FALSE(session().requestQuit());
    EXPECT_EQ(session().pending(), gfc::editor::GuardedAction{ gfc::editor::Quit{} });

    EXPECT_FALSE(session().answer(gfc::editor::Answer::SAVE));
    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(session().document().hasUnsavedChanges());
}

TEST_F(OpenSession, QuitsAtOnceWithoutChangesAndAfterDiscarding)
{
    EXPECT_TRUE(session().requestQuit());
    EXPECT_EQ(session().pending(), std::nullopt);

    dragGen();
    EXPECT_FALSE(session().requestQuit());
    EXPECT_TRUE(session().answer(gfc::editor::Answer::DISCARD));
}

TEST_F(OpenSession, OpensAtOnceWithoutChanges)
{
    const std::vector<std::filesystem::path> other{ example() };

    session().requestOpen(other);

    EXPECT_EQ(session().pending(), std::nullopt);
    EXPECT_EQ(session().document().sources().front(), example());
    EXPECT_CONTRACT_VIOLATION(session().answer(gfc::editor::Answer::DISCARD));
}

TEST_F(OpenSession, FocusSelectsAndCentresANode)
{
    session().focus("light");

    EXPECT_EQ(session().document().state().selection, (gfc::editor::Selection{ "light" }));
    expectNear(centreOf("light"), VIEW_SIZE * 0.5F);

    session().focus("missing");
    EXPECT_EQ(session().document().state().selection, (gfc::editor::Selection{ "light" }));
}

TEST_F(OpenSession, FitsTheViewAgainOnRequest)
{
    run(gfc::editor::command_id::RESET_ZOOM);
    Canvas & canvas =
        const_cast<Document &>(session().document()).state().canvas; // NOLINT(cppcoreguidelines-pro-type-const-cast): test-only pan
    canvas.pan({ .x = 5000.0F, .y = 0.0F });

    run(gfc::editor::command_id::FIT_VIEW);
    frame(at({}));

    EXPECT_GE(centreOf("gen").x, 0.0F);
    EXPECT_LE(centreOf("gen").x, VIEW_SIZE.x);
}

TEST_F(OpenSession, SwitchesToAnotherFlow)
{
    std::filesystem::copy_file(copy.root() / "festival.json", copy.root() / "second.json");
    run(gfc::editor::command_id::RELOAD);
    ASSERT_EQ(session().document().workspace().flows.size(), 2U);

    session().activateFlow(1);
    frame(at({}));

    EXPECT_EQ(session().document().activeIndex(), 1U);
    EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty());
    EXPECT_CONTRACT_VIOLATION(session().activateFlow(2));
}

TEST_F(OpenSession, DeletesTheSelectionAsOneUndoStep)
{
    EXPECT_FALSE(enabled(gfc::editor::command_id::DELETE_SELECTION));
    session().focus("light");

    run(gfc::editor::command_id::DELETE_SELECTION);
    frame(at({}));

    EXPECT_FALSE(session().document().flow().findNode("light").has_value());
    EXPECT_TRUE(session().document().state().selection.empty());
    run(gfc::editor::command_id::UNDO);
    EXPECT_TRUE(session().document().flow().findNode("light").has_value());
}

TEST_F(OpenSession, PlacesANodeAndSelectsIt)
{
    const Vec2 position{ .x = 10.0F, .y = 20.0F };

    ASSERT_TRUE(session().placeNode("consumer.three_phase", position));
    frame(at({}));

    EXPECT_EQ(session().document().state().selection, (gfc::editor::Selection{ "three_phase_1" }));
    EXPECT_EQ(session().document().state().positions.at("three_phase_1"), position);
    EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty());
    EXPECT_TRUE(enabled(gfc::editor::command_id::UNDO));
}

TEST_F(OpenSession, ReportsAnEditThatIsRefused)
{
    const std::size_t nodes = session().document().flow().nodes.size();

    EXPECT_FALSE(session().placeNode("no.such_type", {}));

    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(session().document().flow().nodes.size(), nodes);
    EXPECT_FALSE(enabled(gfc::editor::command_id::UNDO));
}

TEST_F(OpenSession, RenamesANodeAsOneUndoStep)
{
    const auto name = [this]
    {
        return session().document().flow().findNode("light")->label;
    };
    const std::string original = name();

    EXPECT_TRUE(session().renameNode({ .node = "light", .label = original })); // the same name
    EXPECT_TRUE(session().renameNode({ .node = "light", .label = std::format("  {}\t", original) }));
    EXPECT_FALSE(session().document().canUndo());

    EXPECT_TRUE(session().renameNode({ .node = "light", .label = " Front light  " }));
    frame(at({}));
    EXPECT_EQ(name(), "Front light");
    EXPECT_EQ(session().document().views().at(*session().document().scene().find("light")).title, "Front light");
    EXPECT_TRUE(session().document().hasUnsavedChanges());
    run(gfc::editor::command_id::UNDO);
    EXPECT_EQ(name(), original);
    EXPECT_FALSE(session().document().canUndo());

    EXPECT_TRUE(session().renameNode({ .node = "light", .label = " \t " })); // blank: no name
    frame(at({}));
    EXPECT_EQ(name(), "");
    EXPECT_EQ(session().document().views().at(*session().document().scene().find("light")).title, "light");
}

TEST_F(OpenSession, KeepsUnusualNamesWhenSaving)
{
    const std::string unusual = "B\xC3\xBChne \"Nord\" \\ \xF0\x9F\x8E\xB8"; // umlaut, quotes, backslash, guitar emoji
    ASSERT_TRUE(session().renameNode({ .node = "light", .label = unusual }));
    ASSERT_TRUE(session().renameNode({ .node = "sound", .label = unusual })); // two nodes may have the same name
    session().save();

    const Document reloaded = openWithViews({ session().document().sources().begin(), session().document().sources().end() });

    ASSERT_TRUE(reloaded.hasFlow());
    EXPECT_EQ(reloaded.flow().findNode("light")->label, unusual);
    EXPECT_EQ(reloaded.flow().findNode("sound")->label, unusual);
}

TEST_F(OpenSession, NamesTheNodeInItsProblems)
{
    ASSERT_TRUE(session().renameNode({ .node = "food", .label = "Snack bar" }));

    const std::vector<gfc::editor::Problem> problems = session().document().problems();

    const auto problem = std::ranges::find(problems, std::optional<std::string>{ "food" }, &gfc::editor::Problem::node);
    ASSERT_NE(problem, problems.end());
    EXPECT_EQ(problem->source, "Snack bar");
}

TEST_F(OpenSession, PaintsAVeryLongNameOnlyUpToTheStatusDot)
{
    constexpr std::size_t VERY_LONG = 5000;
    const std::string name(VERY_LONG, 'x');
    ASSERT_TRUE(session().renameNode({ .node = "light", .label = name }));
    run(gfc::editor::command_id::RESET_ZOOM);
    session().focus("light");
    frame(at({ .x = -1.0F, .y = -1.0F }));

    const gfc::ui::DrawList list = session().paint(gfc::ui::DARK_PALETTE);

    const auto is_title = [&name](const gfc::ui::DrawCommand & command)
    {
        const auto * text = std::get_if<gfc::ui::TextCommand>(&command);
        return text != nullptr && text->text == name;
    };
    const auto title = std::ranges::find_if(list.commands(), is_title);
    ASSERT_NE(title, list.commands().end());
    ASSERT_NE(title, list.commands().begin());
    const auto * clip = std::get_if<gfc::ui::PushClipCommand>(&*std::prev(title));
    ASSERT_NE(clip, nullptr);
    const gfc::editor::NodeStyle & style = session().style();
    const float node_width = session().document().views().at(*session().document().scene().find("light")).size.x;
    EXPECT_FLOAT_EQ(node_width, style.max_width);
    EXPECT_LT(clip->rect.width(), node_width - style.padding);
}

TEST_F(OpenSession, RemovesALink)
{
    const std::size_t links = session().document().flow().links.size();
    const gfc::model::PinRef to = session().document().flow().links.front().to;

    EXPECT_TRUE(session().removeLink(to));
    EXPECT_EQ(session().document().flow().links.size(), links - 1);

    EXPECT_FALSE(session().removeLink(to)); // no link ends there any more
    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::WARNING);
}

TEST_F(OpenSession, LinksPinsDroppedOntoEachOtherAndEvaluatesAgain)
{
    ASSERT_TRUE(session().apply(balancingConsumer()));
    frame(at({}));
    const std::size_t links = session().document().flow().links.size();
    ASSERT_EQ(nodeProblems(session().document()), 1U); // the food court's phases are unbalanced
    const gfc::model::Link wanted = balancingLink();

    dragLink(wanted.from, wanted.to);
    ASSERT_TRUE(session().overlay().dragged_link.has_value());
    EXPECT_EQ(session().overlay().dragged_link->verdict, gfc::editor::LinkVerdict::FITS);
    EXPECT_EQ(session().linkHint(), std::nullopt);
    EXPECT_FALSE(enabled(gfc::editor::command_id::UNDO)); // no command runs while a link is dragged
    EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty());
    frame(at(pinOf(wanted.to)));

    EXPECT_EQ(session().document().flow().links.size(), links + 1);
    EXPECT_EQ(nodeProblems(session().document()), 0U);
    EXPECT_EQ(session().overlay().dragged_link, std::nullopt);
}

TEST_F(OpenSession, ShowsWhyADraggedLinkIsRefused)
{
    ASSERT_TRUE(session().apply(balancingConsumer()));
    frame(at({}));
    const std::size_t links = session().document().flow().links.size();
    const gfc::model::PinRef from = balancingLink().from;
    const gfc::model::PinRef food_supply = pin("food", "supply", 0);

    frame(press(pinOf(from)));
    frame(hold(pinOf(from) + Vec2{ .x = 60.0F, .y = 60.0F }));
    ASSERT_TRUE(session().overlay().dragged_link.has_value());
    EXPECT_EQ(session().overlay().dragged_link->verdict, gfc::editor::LinkVerdict::OPEN);

    frame(hold(pinOf(food_supply)));
    EXPECT_EQ(session().overlay().dragged_link->verdict, gfc::editor::LinkVerdict::REFUSED);
    ASSERT_TRUE(session().linkHint().has_value());
    const std::string hint = *session().linkHint();
    EXPECT_FALSE(session().paint(gfc::ui::DARK_PALETTE).commands().empty());
    frame(at(pinOf(food_supply)));

    EXPECT_EQ(session().document().flow().links.size(), links);
    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->text, hint);
    EXPECT_EQ(session().linkHint(), std::nullopt);
}

TEST_F(OpenSession, KnowsTheCentreOfTheView)
{
    run(gfc::editor::command_id::RESET_ZOOM);

    expectNear(session().viewCenter(), session().document().state().canvas.toCanvas(VIEW_SIZE * 0.5F));
}

TEST(Document, NamesFlowsAndKnowsWhichFilesAReloadAway)
{
    const std::vector<std::filesystem::path> sources{ "/data/flows", "/data/single.json" };

    EXPECT_EQ(gfc::editor::displayName({}), "Untitled");
    EXPECT_EQ(gfc::editor::displayName("/data/flows/a.json"), "a.json");
    EXPECT_TRUE(gfc::editor::coveredBy("/data/flows/sub/a.json", sources));
    EXPECT_TRUE(gfc::editor::coveredBy("/data/single.json", sources));
    EXPECT_FALSE(gfc::editor::coveredBy("/data/other.json", sources));
    EXPECT_FALSE(gfc::editor::coveredBy("/data/flows/../other.json", sources));
}

TEST(Document, AnswersWithoutAFlow)
{
    const Document document;

    EXPECT_EQ(document.result("gen"), std::nullopt);
    EXPECT_FALSE(document.canUndo());
    EXPECT_FALSE(document.hasUnsavedChanges());
    EXPECT_TRUE(document.problems().empty());
}

TEST_F(OpenSession, StartsANewFlowThatNeedsAFile)
{
    session().newFlow();
    frame(at({}));

    EXPECT_FALSE(session().document().hasFile());
    EXPECT_EQ(session().document().activeIndex(), 1U);
    EXPECT_TRUE(session().document().flow().nodes.empty());
    EXPECT_FALSE(session().document().hasUnsavedChanges()); // nothing to lose yet
    EXPECT_FALSE(session().takeSaveAsRequest());
    session().autoArrange(); // nothing to arrange
    EXPECT_FALSE(session().document().hasUnsavedChanges());

    ASSERT_TRUE(session().placeNode("distributor.sub_32a", {}));
    session().save();
    EXPECT_TRUE(session().takeSaveAsRequest());
    EXPECT_FALSE(session().takeSaveAsRequest()); // once per request

    ASSERT_FALSE(session().requestQuit());
    EXPECT_FALSE(session().answer(gfc::editor::Answer::SAVE)); // the new flow cannot be saved without a file
    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(session().notice()->text.contains("Save As"));
}

TEST_F(OpenSession, SavesAFlowUnderAnotherFile)
{
    session().newFlow();
    ASSERT_TRUE(session().placeNode("distributor.sub_32a", {}));
    const std::filesystem::path inside = copy.root() / "stage.json";
    const std::filesystem::path outside = copy.root().parent_path() / std::format("{}_outside.json", copy.root().filename().string());

    session().saveAs(copy.root() / "missing" / "stage.json");
    ASSERT_TRUE(session().notice().has_value());
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_FALSE(session().document().hasFile());

    session().saveAs(inside);
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::INFO);
    EXPECT_EQ(session().document().path(), inside);
    EXPECT_FALSE(session().document().dirty());
    EXPECT_EQ(session().document().sources().size(), 1U); // reloading the folder reads it already

    session().saveAs(outside);
    EXPECT_EQ(session().document().sources().back(), outside); // reloading reads it as well
    std::filesystem::remove(outside);
}

/// @brief Reads a whole file.
/// @param[in] path  the file.
/// @return its content.
[[nodiscard]] std::string contentOf(const std::filesystem::path & path)
{
    std::ifstream file{ path, std::ios::binary };
    return { std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
}

TEST_F(OpenSession, AsksBeforeSaveAsReplacesAnotherFile)
{
    const std::filesystem::path existing = copy.root() / "festival.json";
    const std::string before = contentOf(existing);
    session().newFlow();

    session().requestSaveAs(existing);
    EXPECT_EQ(session().replacing(), existing);
    EXPECT_FALSE(session().idle()); // no command runs while the question waits
    EXPECT_EQ(contentOf(existing), before);

    session().cancelReplace();
    EXPECT_EQ(session().replacing(), std::nullopt);
    EXPECT_TRUE(session().takeSaveAsRequest()); // back to the file dialog
    EXPECT_EQ(contentOf(existing), before);
    EXPECT_FALSE(session().document().hasFile());

    session().requestSaveAs(existing);
    session().confirmReplace();
    EXPECT_EQ(session().replacing(), std::nullopt);
    EXPECT_EQ(session().document().path(), existing);
    EXPECT_NE(contentOf(existing), before);
}

TEST_F(OpenSession, SavesWithoutAskingUnderANewNameOrItsOwn)
{
    EXPECT_CONTRACT_VIOLATION(session().confirmReplace());
    EXPECT_CONTRACT_VIOLATION(session().cancelReplace());

    session().requestSaveAs(copy.root() / "." / "festival.json"); // the flow's own file, written differently
    EXPECT_EQ(session().replacing(), std::nullopt);
    EXPECT_EQ(session().notice()->severity, gfc::core::Severity::INFO);

    session().requestSaveAs(copy.root() / "new.json");
    EXPECT_EQ(session().replacing(), std::nullopt);
    EXPECT_TRUE(std::filesystem::exists(copy.root() / "new.json"));
}

TEST_F(OpenSession, OpeningOtherFilesDropsTheQuestionAboutReplacing)
{
    session().newFlow();
    session().requestSaveAs(copy.root() / "festival.json");
    ASSERT_TRUE(session().replacing().has_value());

    const std::vector<std::filesystem::path> other{ example() }; // e.g. dropped onto the window
    session().requestOpen(other);

    EXPECT_EQ(session().replacing(), std::nullopt);
}

TEST_F(OpenSession, SavesTheLibraryOfAPlacedNodeWithTheFlow)
{
    // The folder holds the library, but the flow does not name it.
    const std::filesystem::path file = copy.root() / "plain.json";
    std::ofstream{ file } << R"({"format": "gfc.flow/1", "libraries": [], "nodes": []})";
    std::filesystem::remove(copy.root() / "festival.json");
    const std::vector<std::filesystem::path> folder{ copy.root() };
    session().open(folder);

    ASSERT_TRUE(session().placeNode("distributor.sub_32a", {}));
    session().save();

    const std::vector<std::filesystem::path> alone{ file };
    session().open(alone); // needs the library to be named
    EXPECT_TRUE(session().document().problems().empty());
    ASSERT_TRUE(session().document().hasFlow());
    EXPECT_EQ(session().document().flow().nodes.size(), 1U);
}

TEST_F(OpenSession, ListsTheErrorsOfNodesThatCannotBeEvaluated)
{
    const gfc::editor::PlaceNode broken{ .node = typedNode("broken", "consumer.three_phase", { { "cos_phi", "0" } }), .position = {} };
    ASSERT_TRUE(session().apply(broken)); // its current divides by cos_phi
    frame(at({}));

    const auto of_new_node = [](const gfc::editor::Problem & problem)
    {
        return problem.node == "broken";
    };
    EXPECT_TRUE(std::ranges::any_of(session().document().problems(), of_new_node));
}

TEST_F(OpenSession, SelectsKnownNodesOnly)
{
    session().select("light");
    EXPECT_EQ(session().document().state().selection, (gfc::editor::Selection{ "light" }));

    session().select("missing");
    EXPECT_EQ(session().document().state().selection, (gfc::editor::Selection{ "light" }));

    Bench empty{ formats() };
    empty.session().select("light"); // ignored without a flow
    EXPECT_TRUE(empty.session().document().state().selection.empty());
}

TEST_F(OpenSession, WaitsForTheViewSizeBeforeFitting)
{
    run(gfc::editor::command_id::RESET_ZOOM);
    run(gfc::editor::command_id::FIT_VIEW);

    session().update(at({}), {}, fixedWidth); // no size yet
    EXPECT_FLOAT_EQ(session().document().state().canvas.zoom(), 1.0F);

    frame(at({}));
    EXPECT_NE(session().document().state().canvas.zoom(), 1.0F);
}

TEST_F(OpenSession, ChecksADraggedLinkOnlyWhenItsPinsChange)
{
    ASSERT_TRUE(session().apply(balancingConsumer()));
    frame(at({}));
    const gfc::model::Link wanted = balancingLink();

    dragLink(wanted.from, wanted.to);
    frame(hold(pinOf(wanted.to) + Vec2{ .x = 1.0F, .y = 0.0F })); // still over the same pin

    EXPECT_EQ(session().overlay().dragged_link->verdict, gfc::editor::LinkVerdict::FITS);
}

TEST_F(OpenSession, RefusesEveryKindOfEditWithAReason)
{
    const gfc::editor::ConnectPins wrong_link{ .link = balancingLink() }; // the kettle does not exist
    const gfc::editor::RemoveNodes missing_node{ .ids = { "nope" } };
    const gfc::editor::SetParameter wrong_value{ .node = "light", .values = { .name = "P_phase", .text = "lots" } };
    const gfc::editor::PlaceNode duplicate{ .node = typedNode("gen", "supply.generator"), .position = {} };

    EXPECT_FALSE(session().apply(wrong_link));
    EXPECT_FALSE(session().apply(missing_node));
    EXPECT_FALSE(session().apply(wrong_value));
    EXPECT_FALSE(session().apply(duplicate));
    EXPECT_FALSE(session().renameNode({ .node = "nope", .label = "name" }));
    EXPECT_FALSE(session().renameNode({ .node = "light", .label = "n\xFF" }));
    EXPECT_FALSE(session().document().check(wrong_link).has_value());
    EXPECT_FALSE(enabled(gfc::editor::command_id::UNDO));
}

TEST_F(OpenSession, OffersNoCommandWhileALinkIsDragged)
{
    frame(press(pinOf(pin("food", "outlets", 4))));
    frame(hold(pinOf(pin("food", "outlets", 4)) + Vec2{ .x = 50.0F, .y = 50.0F }));
    session().focus("light");

    for (const auto & command : editorCommands().commands())
    {
        EXPECT_FALSE(command.enabled(bench)) << command.info().label;
    }
}

TEST(EditorCommands, RefuseWhatTheRegistryRefuses)
{
    gfc::ui::CommandRegistry<Bench> registry = editorCommands();
    const CommandId undo{ std::string{ gfc::editor::command_id::UNDO } };
    const CommandId unknown{ "nope" };
    const gfc::ui::Command<Bench> copy = *registry.find(undo);
    Bench bench{ formats() };

    gfc::ui::CommandInfo other = copy.info();
    other.id = CommandId{ "edit.other" };
    const gfc::ui::Command<Bench> same_keys{ other, copy }; // the shortcut of Undo

    EXPECT_FALSE(registry.add(copy).has_value());
    EXPECT_FALSE(registry.add(same_keys).has_value());
    EXPECT_FALSE(registry.bind(unknown, std::nullopt).has_value());
    EXPECT_FALSE(registry.bind(CommandId{ std::string{ gfc::editor::command_id::REDO } }, gfc::editor::ctrl(gfc::ui::Key::Z)).has_value());
    EXPECT_EQ(registry.shortcut(unknown), std::nullopt);
    EXPECT_FALSE(registry.run(unknown, bench));
    EXPECT_FALSE(registry.run(undo, bench));
    EXPECT_TRUE(registry.sections("Help").empty());
    EXPECT_EQ(registry.sections(gfc::editor::menu::EDIT).size(), 2U); // history, selection
}

TEST(EditorCommands, NeedAFlow)
{
    const Bench bench{ formats() };

    for (const gfc::ui::Command<Bench> & command : editorCommands().commands())
    {
        EXPECT_FALSE(command.enabled(bench)) << command.info().id.get();
    }
}

} // namespace
