#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.io.json;
import gfc.model;
import gfc.ui;

namespace {

using gfc::editor::Button;
using gfc::editor::Canvas;
using gfc::editor::Command;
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
using gfc::ui::Rect;
using gfc::ui::Vec2;

// --- Test data ------------------------------------------------------------------------------------

/// @brief The shipped example: one library and the festival flow.
/// @return its folder.
[[nodiscard]] std::filesystem::path example()
{
    return std::filesystem::path{ GFC_EXAMPLES_DIR } / "power";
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
    EditorState state{ .canvas = {},
                       .positions = { { "a", { .x = 0.0F, .y = 0.0F } }, { "b", { .x = 200.0F, .y = 0.0F } } },
                       .selection = {} };
    Interaction interaction;

    /// @brief The scene over the fixture's views, positions and links.
    /// @return the scene.
    [[nodiscard]] Scene scene() const
    {
        return { .views = views, .positions = std::ranges::ref_view{ state.positions }, .links = links };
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

/// A copy of the example folder in a fresh temporary folder, removed again at the end of the test, so tests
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
        std::filesystem::copy(example(), _root, std::filesystem::copy_options::recursive);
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
    const gfc::ui::Bezier curve{ Vec2{ .x = 0.0F, .y = 0.0F },
                                 Vec2{ .x = 0.0F, .y = 10.0F },
                                 Vec2{ .x = 10.0F, .y = 10.0F },
                                 Vec2{ .x = 10.0F, .y = 0.0F } };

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

TEST_F(TwoNodes, ABoxSelectsTheNodesItTouches)
{
    state.selection = { "a" };

    frame(press({ .x = 150.0F, .y = 100.0F })); // on the background: clears the selection
    EXPECT_TRUE(state.selection.empty());

    const InteractionResult boxing = frame(hold({ .x = 250.0F, .y = 10.0F }));
    EXPECT_TRUE(boxing.selection_changed);
    EXPECT_EQ(state.selection, (gfc::editor::Selection{ "b" }));
    EXPECT_EQ(interaction.selectionBox(), Rect::fromCorners({ .x = 150.0F, .y = 100.0F }, { .x = 250.0F, .y = 10.0F }));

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
        { .key = "nodes",
          .value = gfc::data::object({
              { .key = "good", .value = point(Value{ 1.0 }, Value{ -2.0 }) },
              { .key = "text", .value = point(Value{ std::string{ "1" } }, Value{ 2.0 }) },
              { .key = "missing", .value = gfc::data::object({ { .key = "x", .value = Value{ 1.0 } } }) },
              { .key = "huge", .value = point(Value{ 2.0e6 }, Value{ 0.0 }) },
              { .key = "infinite", .value = point(Value{ std::numeric_limits<double>::infinity() }, Value{ 0.0 }) },
              { .key = "scalar", .value = Value{ 3.0 } },
          }) },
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
    const NodeView & food = document.views()[*document.scene().find("food")];
    EXPECT_EQ(food.status, NodeStatus::WARNING);
    ASSERT_EQ(food.badges.size(), 1U);
    EXPECT_EQ(food.badges.front().severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(document.views()[*document.scene().find("gen")].status, NodeStatus::OK);
}

TEST(NodeViews, MarkLinkedPins)
{
    const Document document = openWithViews({ example() });
    const NodeView & stage = document.views()[*document.scene().find("stage")];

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

    const NodeView mystery = builder.build(document.workspace().catalog, flow, flow.nodes.front(), std::nullopt);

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
    const gfc::model::Node & food = *document.flow().findNode("food");

    const NodeView unevaluated = builder.build(document.workspace().catalog, document.flow(), food, std::nullopt);
    const NodeView evaluated = document.views()[*document.scene().find("food")];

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

TEST(NodeViews, AreUnevaluatedWithoutAResult)
{
    EXPECT_EQ(gfc::editor::nodeStatus(std::nullopt), NodeStatus::UNEVALUATED);
    EXPECT_EQ(gfc::editor::categoryIndex(std::vector<std::string>{ "supply", "consumer" }, "consumer.three_phase"), 1U);
}

// --- Document -------------------------------------------------------------------------------------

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
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_EQ(problems.front().severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(problems.front().node, "food");
}

TEST(Document, ReportsUnreadablePathsAsProblems)
{
    const Document document = Document::open(std::vector<std::filesystem::path>{ "/nonexistent/gfc/path.json" }, formats());

    EXPECT_FALSE(document.hasFlow());
    EXPECT_FALSE(document.canUndo());
    EXPECT_FALSE(document.dirty());
    ASSERT_FALSE(document.problems().empty());
    EXPECT_EQ(document.problems().front().severity, gfc::core::Severity::ERROR);
}

TEST(Document, ListsErrorsBeforeWarnings)
{
    const Document document =
        openWithViews({ example() / "power.events.json", std::filesystem::path{ GFC_TEST_DATA_DIR } / "overloaded.json" });

    const std::vector<gfc::editor::Problem> problems = document.problems();

    ASSERT_FALSE(problems.empty());
    EXPECT_EQ(problems.front().severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(std::ranges::is_sorted(problems, std::ranges::greater{}, &gfc::editor::Problem::severity));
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

    EXPECT_EQ(document.state().positions.at("gen").x,
              50.0F + openWithViews({ copy.root() / "festival.json", copy.root() / "power.events.json" }).state().positions.at("gen").x);
    EXPECT_TRUE(document.dirty()) << "the moved node is not in the file, so the flow must still count as unsaved";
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

// --- Session --------------------------------------------------------------------------------------

/// Every command, for loops over all of them.
constexpr std::array ALL_COMMANDS{
    Command::RELOAD,          Command::SAVE,         Command::UNDO,     Command::REDO,       Command::SELECT_ALL,
    Command::CLEAR_SELECTION, Command::AUTO_ARRANGE, Command::FIT_VIEW, Command::RESET_ZOOM,
};

/// Size of the editor view in the session tests, in pixels.
constexpr Vec2 VIEW_SIZE{ .x = 1000.0F, .y = 700.0F };

/// A session with the example opened in a temporary folder and one frame processed, so the views are built
/// and the view is fitted.
class OpenSession : public ::testing::Test
{
protected:
    ExampleCopy copy;
    Session session{ formats() };

    /// @brief Opens the copy of the example and processes the first frame.
    void SetUp() override
    {
        const std::vector<std::filesystem::path> paths{ copy.root() };
        session.open(paths);
        frame(at({ .x = -1.0F, .y = -1.0F }));
    }

    /// @brief Processes one frame.
    /// @param[in] input  the pointer state.
    /// @return what the frame changed.
    InteractionResult frame(const PointerInput & input)
    {
        return session.update(input, VIEW_SIZE, fixedWidth);
    }

    /// @brief Drags the node "gen" 40 pixels down, which records one undo step.
    void dragGen()
    {
        const Vec2 start = centreOf("gen");
        frame(press(start));
        frame(hold(start + Vec2{ .x = 0.0F, .y = 40.0F }));
        frame(at({}));
        ASSERT_TRUE(session.document().dirty());
    }

    /// @brief The view position of the centre of a node.
    /// @param[in] id  the node id.
    /// @return the centre in view coordinates.
    [[nodiscard]] Vec2 centreOf(std::string_view id) const
    {
        const Scene scene = session.document().scene();
        return session.document().state().canvas.toView(scene.rect(*scene.find(id)).center());
    }
};

TEST(Session, DescribesEveryCommand)
{
    for (const Command command : ALL_COMMANDS)
    {
        EXPECT_FALSE(gfc::editor::describe(command).label.empty());
        EXPECT_FALSE(gfc::editor::describe(command).shortcut.empty());
    }
}

TEST(Session, OffersNoCommandWithoutADocument)
{
    Session session{ formats() };

    for (const Command command : ALL_COMMANDS)
    {
        EXPECT_FALSE(session.canExecute(command)) << gfc::editor::describe(command).label;
    }
    EXPECT_EQ(session.update(at({}), VIEW_SIZE, fixedWidth).hovered_node, std::nullopt);
    EXPECT_TRUE(session.paint(gfc::ui::DARK_PALETTE).commands().empty());
    EXPECT_CONTRACT_VIOLATION(session.execute(Command::UNDO));
    session.focus("gen"); // ignored without a flow
}

TEST(Session, ReportsLoadErrors)
{
    Session session{ formats() };
    const std::vector<std::filesystem::path> paths{ "/nonexistent/gfc/path.json" };

    session.open(paths);

    ASSERT_TRUE(session.notice().has_value());
    EXPECT_EQ(session.notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(session.canExecute(Command::RELOAD));
}

TEST_F(OpenSession, ConfirmsTheLoadAndFitsAllNodesIntoTheView)
{
    ASSERT_TRUE(session.notice().has_value());
    EXPECT_EQ(session.notice()->text, "Loaded 1 library file(s) and 1 flow file(s)");

    const auto area = gfc::editor::bounds(session.document().views(), session.document().state().positions);
    ASSERT_TRUE(area.has_value());
    const Rect shown = session.document().state().canvas.toView(*area);
    EXPECT_GE(shown.min.x, 0.0F);
    EXPECT_GE(shown.min.y, 0.0F);
    EXPECT_LE(shown.max.x, VIEW_SIZE.x);
    EXPECT_LE(shown.max.y, VIEW_SIZE.y);
}

TEST_F(OpenSession, PaintsABalancedClippedDrawList)
{
    const gfc::ui::DrawList list = session.paint(gfc::ui::LIGHT_PALETTE);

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
            const_cast<Document &>(session.document()).state().canvas; // NOLINT(cppcoreguidelines-pro-type-const-cast): test-only zoom
        canvas.zoomAt(VIEW_SIZE * 0.5F, zoom / canvas.zoom());
        session.execute(Command::SELECT_ALL);
        frame(at(centreOf("food")));

        EXPECT_FALSE(session.paint(gfc::ui::DARK_PALETTE).commands().empty()) << zoom;
    }
}

TEST_F(OpenSession, SelectsAllAndClears)
{
    EXPECT_FALSE(session.canExecute(Command::CLEAR_SELECTION));

    session.execute(Command::SELECT_ALL);
    EXPECT_EQ(session.document().state().selection.size(), session.document().flow().nodes.size());

    session.execute(Command::CLEAR_SELECTION);
    EXPECT_TRUE(session.document().state().selection.empty());
}

TEST_F(OpenSession, ResetsTheZoomAroundTheViewCentre)
{
    const Vec2 centre = session.document().state().canvas.toCanvas(VIEW_SIZE * 0.5F);

    session.execute(Command::RESET_ZOOM);

    EXPECT_FLOAT_EQ(session.document().state().canvas.zoom(), 1.0F);
    expectNear(session.document().state().canvas.toCanvas(VIEW_SIZE * 0.5F), centre);
}

TEST_F(OpenSession, RecordsADragAsOneUndoStep)
{
    const Vec2 start = centreOf("gen");
    const Vec2 before = session.document().state().positions.at("gen");

    frame(press(start));
    frame(hold(start + Vec2{ .x = 30.0F, .y = 0.0F }));
    EXPECT_FALSE(session.canExecute(Command::SAVE)); // no command runs during a drag
    frame(at(start + Vec2{ .x = 30.0F, .y = 0.0F }));

    ASSERT_TRUE(session.canExecute(Command::UNDO));
    EXPECT_TRUE(session.canExecute(Command::SAVE));
    EXPECT_GT(session.document().state().positions.at("gen").x, before.x);

    session.execute(Command::UNDO);
    EXPECT_TRUE(session.paint(gfc::ui::DARK_PALETTE).commands().empty()); // views are rebuilt in the next update
    frame(at({}));
    EXPECT_FALSE(session.paint(gfc::ui::DARK_PALETTE).commands().empty());
    EXPECT_EQ(session.document().state().positions.at("gen"), before);

    session.execute(Command::REDO);
    frame(at({}));
    EXPECT_GT(session.document().state().positions.at("gen").x, before.x);
}

TEST_F(OpenSession, SavesAndConfirms)
{
    session.execute(Command::AUTO_ARRANGE);
    if (!session.canExecute(Command::SAVE)) // the example may already be arranged automatically
    {
        frame(press(centreOf("gen")));
        frame(hold(centreOf("gen") + Vec2{ .x = 0.0F, .y = 40.0F }));
        frame(at({}));
    }

    session.execute(Command::SAVE);

    ASSERT_TRUE(session.notice().has_value());
    EXPECT_EQ(session.notice()->severity, gfc::core::Severity::INFO);
    EXPECT_TRUE(session.notice()->text.starts_with("Saved "));
    EXPECT_FALSE(session.canExecute(Command::SAVE));
}

TEST_F(OpenSession, ReportsAFailedSave)
{
    frame(press(centreOf("gen")));
    frame(hold(centreOf("gen") + Vec2{ .x = 0.0F, .y = 40.0F }));
    frame(at({}));
    std::filesystem::remove_all(copy.root()); // the file's folder is gone

    session.execute(Command::SAVE);

    ASSERT_TRUE(session.notice().has_value());
    EXPECT_EQ(session.notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(session.canExecute(Command::SAVE)); // still unsaved
}

TEST_F(OpenSession, ReloadAsksBeforeDiscardingChanges)
{
    const Vec2 before = session.document().state().positions.at("gen");
    dragGen();

    session.execute(Command::RELOAD);
    ASSERT_EQ(session.pending(), gfc::editor::GuardedAction{ gfc::editor::OpenPaths{ .paths = { copy.root() } } });
    EXPECT_TRUE(session.document().hasUnsavedChanges()); // nothing reloaded yet
    for (const Command command : ALL_COMMANDS)
    {
        EXPECT_FALSE(session.canExecute(command)) << gfc::editor::describe(command).label; // until answered
    }

    EXPECT_FALSE(session.answer(gfc::editor::Answer::DISCARD));
    frame(at({}));

    EXPECT_EQ(session.pending(), std::nullopt);
    EXPECT_EQ(session.document().state().positions.at("gen"), before);
    EXPECT_FALSE(session.canExecute(Command::UNDO));
}

TEST_F(OpenSession, CancelKeepsTheChanges)
{
    dragGen();
    const std::vector<std::filesystem::path> other{ example() };

    session.requestOpen(other);
    EXPECT_FALSE(session.answer(gfc::editor::Answer::CANCEL));

    EXPECT_EQ(session.pending(), std::nullopt);
    EXPECT_TRUE(session.document().dirty());
    EXPECT_EQ(session.document().sources().front(), copy.root());
}

TEST_F(OpenSession, SaveWritesTheChangesBeforeOpening)
{
    dragGen();
    const Vec2 moved = session.document().state().positions.at("gen");
    const std::vector<std::filesystem::path> same{ copy.root() };

    session.requestOpen(same);
    EXPECT_FALSE(session.answer(gfc::editor::Answer::SAVE));
    frame(at({}));

    ASSERT_TRUE(session.notice().has_value());
    EXPECT_EQ(session.notice()->text, "Loaded 1 library file(s) and 1 flow file(s)");
    EXPECT_FALSE(session.document().hasUnsavedChanges());
    EXPECT_EQ(session.document().state().positions.at("gen"), moved); // read back from the saved file
}

TEST_F(OpenSession, AFailedSaveCancelsTheQuit)
{
    dragGen();
    std::filesystem::remove_all(copy.root());

    ASSERT_FALSE(session.requestQuit());
    EXPECT_EQ(session.pending(), gfc::editor::GuardedAction{ gfc::editor::Quit{} });

    EXPECT_FALSE(session.answer(gfc::editor::Answer::SAVE));
    ASSERT_TRUE(session.notice().has_value());
    EXPECT_EQ(session.notice()->severity, gfc::core::Severity::ERROR);
    EXPECT_TRUE(session.document().hasUnsavedChanges());
}

TEST_F(OpenSession, QuitsAtOnceWithoutChangesAndAfterDiscarding)
{
    EXPECT_TRUE(session.requestQuit());
    EXPECT_EQ(session.pending(), std::nullopt);

    dragGen();
    EXPECT_FALSE(session.requestQuit());
    EXPECT_TRUE(session.answer(gfc::editor::Answer::DISCARD));
}

TEST_F(OpenSession, OpensAtOnceWithoutChanges)
{
    const std::vector<std::filesystem::path> other{ example() };

    session.requestOpen(other);

    EXPECT_EQ(session.pending(), std::nullopt);
    EXPECT_EQ(session.document().sources().front(), example());
    EXPECT_CONTRACT_VIOLATION(session.answer(gfc::editor::Answer::DISCARD));
}

TEST_F(OpenSession, FocusSelectsAndCentresANode)
{
    session.focus("light");

    EXPECT_EQ(session.document().state().selection, (gfc::editor::Selection{ "light" }));
    expectNear(centreOf("light"), VIEW_SIZE * 0.5F);

    session.focus("missing");
    EXPECT_EQ(session.document().state().selection, (gfc::editor::Selection{ "light" }));
}

TEST_F(OpenSession, FitsTheViewAgainOnRequest)
{
    session.execute(Command::RESET_ZOOM);
    Canvas & canvas =
        const_cast<Document &>(session.document()).state().canvas; // NOLINT(cppcoreguidelines-pro-type-const-cast): test-only pan
    canvas.pan({ .x = 5000.0F, .y = 0.0F });

    session.execute(Command::FIT_VIEW);
    frame(at({}));

    EXPECT_GE(centreOf("gen").x, 0.0F);
    EXPECT_LE(centreOf("gen").x, VIEW_SIZE.x);
}

TEST_F(OpenSession, SwitchesToAnotherFlow)
{
    std::filesystem::copy_file(copy.root() / "festival.json", copy.root() / "second.json");
    session.execute(Command::RELOAD);
    ASSERT_EQ(session.document().workspace().flows.size(), 2U);

    session.activateFlow(1);
    frame(at({}));

    EXPECT_EQ(session.document().activeIndex(), 1U);
    EXPECT_FALSE(session.paint(gfc::ui::DARK_PALETTE).commands().empty());
    EXPECT_CONTRACT_VIOLATION(session.activateFlow(2));
}

} // namespace
