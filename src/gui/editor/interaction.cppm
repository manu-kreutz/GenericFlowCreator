/// The editor's pointer interaction as a state machine: select, drag nodes, box-select, pan and zoom.
/// The UI backend translates its input into a PointerInput once per frame; everything else happens here,
/// so the behaviour is the same with every UI library and is unit-tested.
export module gfc.editor:interaction;

import std;
import gfc.core;
import gfc.model;
import gfc.ui;
import :canvas;
import :hit_test;
import :layout;
import :state;

export namespace gfc::editor {

/// Mouse buttons, used as indices into PointerInput's arrays.
enum class Button : std::uint8_t
{
    LEFT,
    RIGHT,
    MIDDLE,
};

/// The pointer state of one frame, in view coordinates.
struct PointerInput
{
    ui::Vec2 position;             ///< Pointer position relative to the editor view.
    bool hovered{};                ///< Whether the pointer is over the view (and not over another window).
    std::array<bool, 3> pressed{}; ///< Buttons pressed this frame.
    std::array<bool, 3> down{};    ///< Buttons held down.
    bool double_clicked{};         ///< The left button was double-clicked this frame.
    float wheel{};                 ///< Vertical wheel movement (positive: away from the user).
    bool shift{};                  ///< Shift is held.
    bool ctrl{};                   ///< Ctrl (Cmd on macOS) is held.

    /// @brief Tells whether a button was pressed this frame.
    /// @param[in] button  the button.
    /// @return true if @p button went down this frame.
    [[nodiscard]] constexpr bool wasPressed(Button button) const noexcept
    {
        return pressed.at(static_cast<std::size_t>(button));
    }

    /// @brief Tells whether a button is held.
    /// @param[in] button  the button.
    /// @return true if @p button is down.
    [[nodiscard]] constexpr bool isDown(Button button) const noexcept
    {
        return down.at(static_cast<std::size_t>(button));
    }
};

/// What a frame of interaction changed or asks the UI to do.
struct InteractionResult
{
    bool positions_changed{};                  ///< Nodes moved this frame (while dragging).
    bool positions_committed{};                ///< A drag ended after moving nodes: record an undo step.
    bool selection_changed{};                  ///< The selection changed.
    bool open_context_menu{};                  ///< A right click without dragging: open a context menu.
    std::optional<std::string> context_node;   ///< The node under the right click, if any.
    std::optional<std::string> activated_node; ///< A node was double-clicked.
    std::optional<std::size_t> hovered_node;   ///< The node view under the pointer.
    std::optional<std::size_t> hovered_link;   ///< The link under the pointer.
    std::optional<model::PinRef> hovered_pin;  ///< The pin under the pointer.
};

/// The pointer interaction of the editor view.
class Interaction
{
public:
    static constexpr float DRAG_THRESHOLD = 3.0F; ///< Pointer movement in pixels before a press becomes a drag.
    static constexpr float ZOOM_STEP = 1.15F;     ///< Zoom factor per wheel notch.

    /// @brief Processes the input of one frame.
    /// @param[in]     input  the pointer state.
    /// @param[in]     scene  the drawn flow; its positions are those of @p state.
    /// @param[in,out] state  canvas, positions and selection; changed by the gesture.
    /// @return what changed.
    InteractionResult update(const PointerInput & input, const Scene & scene, EditorState & state)
    {
        InteractionResult result;
        _state = std::visit(
            core::Overloaded{
                [&](Idle &) -> Gesture
                {
                    return start(input, scene, state, result);
                },
                [&](Panning & panning) -> Gesture
                {
                    return continuePanning(std::move(panning), input, state.canvas, result);
                },
                [&](DraggingNodes & dragging) -> Gesture
                {
                    return continueDragging(std::move(dragging), input, state, result);
                },
                [&](BoxSelecting & box) -> Gesture
                {
                    return continueBoxSelection(std::move(box), input, scene, state, result);
                },
            },
            _state);
        if (std::holds_alternative<Idle>(_state) && input.hovered)
        {
            hover(input, scene, state, result);
        }
        return result;
    }

    /// @brief The rubber band of a box selection.
    /// @return the selection box in canvas coordinates, or std::nullopt if no box selection is active.
    [[nodiscard]] std::optional<ui::Rect> selectionBox() const
    {
        const auto * box = std::get_if<BoxSelecting>(&_state);
        return box == nullptr ? std::nullopt : std::optional{ ui::Rect::fromCorners(box->start, box->current) };
    }

    /// @brief Tells whether a pointer gesture is in progress.
    /// @return true while panning, dragging or box-selecting.
    [[nodiscard]] bool active() const noexcept
    {
        return !std::holds_alternative<Idle>(_state);
    }

    /// @brief Ends any gesture (e.g. when the document is replaced).
    void cancel() noexcept
    {
        _state = Idle{};
    }

private:
    static constexpr float PIN_HIT_RADIUS = 8.0F;     ///< Pin hit radius in canvas units.
    static constexpr float LINK_HIT_TOLERANCE = 5.0F; ///< Link hit distance in view pixels.

    /// No gesture.
    struct Idle
    {};

    /// Panning with the middle or right button.
    struct Panning
    {
        Button button{};                 ///< The held button.
        ui::Vec2 start;                  ///< Pointer position at the press (view).
        ui::Vec2 last;                   ///< Pointer position of the previous frame (view).
        bool moved{};                    ///< Whether the pointer moved beyond the drag threshold.
        std::optional<std::string> node; ///< The node under a right-button press.
    };

    /// Dragging the selected nodes with the left button.
    struct DraggingNodes
    {
        ui::Vec2 start;     ///< Pointer position at the press (view).
        Positions original; ///< Positions of the dragged nodes at the press.
        bool moved{};       ///< Whether the pointer moved beyond the drag threshold.
    };

    /// Selecting with a rubber band.
    struct BoxSelecting
    {
        ui::Vec2 start;   ///< First corner (canvas).
        ui::Vec2 current; ///< Opposite corner (canvas).
        Selection base;   ///< The selection the box adds to.
    };

    /// The gesture in progress.
    using Gesture = std::variant<Idle, Panning, DraggingNodes, BoxSelecting>;

    /// @brief Starts a gesture on a button press.
    /// @param[in]     input   the pointer state.
    /// @param[in]     scene   the drawn flow.
    /// @param[in,out] state   the editor state (the selection may change).
    /// @param[in,out] result  receives what changed.
    /// @return the started gesture, or Idle.
    static Gesture start(const PointerInput & input, const Scene & scene, EditorState & state, InteractionResult & result)
    {
        if (!input.hovered)
        {
            return Idle{};
        }
        const auto node = nodeAt(scene, drawOrder(scene.views, state.selection), state.canvas.toCanvas(input.position))
                              .transform(
                                  [&](std::size_t index)
                                  {
                                      return scene.views[index].id;
                                  });
        if (input.wasPressed(Button::MIDDLE) || input.wasPressed(Button::RIGHT))
        {
            const Button button = input.wasPressed(Button::MIDDLE) ? Button::MIDDLE : Button::RIGHT;
            return Panning{ .button = button,
                            .start = input.position,
                            .last = input.position,
                            .moved = false,
                            .node = button == Button::RIGHT ? node : std::nullopt };
        }
        if (!input.wasPressed(Button::LEFT))
        {
            return Idle{};
        }
        if (node.has_value())
        {
            result.activated_node = input.double_clicked ? node : std::nullopt;
            return pressNode(*node, input, state, result);
        }
        return pressBackground(input, state, result);
    }

    /// @brief Handles a left press on a node: selects it and starts dragging the selection.
    /// @param[in]     id      the pressed node.
    /// @param[in]     input   the pointer state (Shift/Ctrl toggle the node instead).
    /// @param[in,out] state   the editor state.
    /// @param[in,out] result  receives the selection change.
    /// @return the drag gesture, or Idle if the node was removed from the selection.
    static Gesture pressNode(const std::string & id, const PointerInput & input, EditorState & state, InteractionResult & result)
    {
        const bool additive = input.shift || input.ctrl;
        if (additive && state.selection.contains(id))
        {
            state.selection.erase(id);
            result.selection_changed = true;
            return Idle{};
        }
        if (!state.selection.contains(id))
        {
            if (!additive)
            {
                state.selection.clear();
            }
            state.selection.insert(id);
            result.selection_changed = true;
        }
        Positions original;
        for (const std::string & selected : state.selection)
        {
            if (const auto found = state.positions.find(selected); found != state.positions.end())
            {
                original.insert(*found);
            }
        }
        return DraggingNodes{ .start = input.position, .original = std::move(original), .moved = false };
    }

    /// @brief Handles a left press on the background: clears the selection (unless Shift/Ctrl) and starts
    /// a box selection.
    /// @param[in]     input   the pointer state.
    /// @param[in,out] state   the editor state.
    /// @param[in,out] result  receives the selection change.
    /// @return the box selection gesture.
    static Gesture pressBackground(const PointerInput & input, EditorState & state, InteractionResult & result)
    {
        if (!(input.shift || input.ctrl) && !state.selection.empty())
        {
            state.selection.clear();
            result.selection_changed = true;
        }
        const ui::Vec2 point = state.canvas.toCanvas(input.position);
        return BoxSelecting{ .start = point, .current = point, .base = state.selection };
    }

    /// @brief Continues panning; a right click without movement opens a context menu.
    /// @param[in]     panning  the gesture.
    /// @param[in]     input    the pointer state.
    /// @param[in,out] canvas   the view transform.
    /// @param[in,out] result   receives the context menu request.
    /// @return the continued gesture, or Idle on release.
    static Gesture continuePanning(Panning panning, const PointerInput & input, Canvas & canvas, InteractionResult & result)
    {
        panning.moved = panning.moved || ui::length(input.position - panning.start) > DRAG_THRESHOLD;
        if (panning.moved)
        {
            canvas.pan(input.position - panning.last);
        }
        panning.last = input.position;
        if (input.isDown(panning.button))
        {
            return panning;
        }
        if (!panning.moved && panning.button == Button::RIGHT)
        {
            result.open_context_menu = true;
            result.context_node = std::move(panning.node);
        }
        return Idle{};
    }

    /// @brief Continues dragging nodes; commits the move on release.
    /// @param[in]     dragging  the gesture.
    /// @param[in]     input     the pointer state.
    /// @param[in,out] state     the editor state (positions change).
    /// @param[in,out] result    receives the position changes.
    /// @return the continued gesture, or Idle on release.
    static Gesture continueDragging(DraggingNodes dragging, const PointerInput & input, EditorState & state, InteractionResult & result)
    {
        dragging.moved = dragging.moved || ui::length(input.position - dragging.start) > DRAG_THRESHOLD;
        if (dragging.moved)
        {
            const ui::Vec2 delta = (input.position - dragging.start) / state.canvas.zoom();
            for (const auto & [id, original] : dragging.original)
            {
                state.positions.insert_or_assign(id, original + delta);
            }
            result.positions_changed = true;
        }
        if (input.isDown(Button::LEFT))
        {
            return dragging;
        }
        result.positions_committed = dragging.moved;
        return Idle{};
    }

    /// @brief Continues a box selection; the selection follows the box live.
    /// @param[in]     box     the gesture.
    /// @param[in]     input   the pointer state.
    /// @param[in]     scene   the drawn flow.
    /// @param[in,out] state   the editor state (the selection changes).
    /// @param[in,out] result  receives the selection change.
    /// @return the continued gesture, or Idle on release.
    static Gesture continueBoxSelection(BoxSelecting box,
                                        const PointerInput & input,
                                        const Scene & scene,
                                        EditorState & state,
                                        InteractionResult & result)
    {
        box.current = state.canvas.toCanvas(input.position);
        Selection next = box.base;
        std::ranges::move(nodesIn(scene, ui::Rect::fromCorners(box.start, box.current)), std::inserter(next, next.end()));
        if (next != state.selection)
        {
            state.selection = std::move(next);
            result.selection_changed = true;
        }
        if (input.isDown(Button::LEFT))
        {
            return box;
        }
        return Idle{};
    }

    /// @brief Zooms with the wheel and finds what is under the pointer (only while no gesture runs).
    /// @param[in]     input   the pointer state.
    /// @param[in]     scene   the drawn flow.
    /// @param[in,out] state   the editor state (the canvas zooms).
    /// @param[in,out] result  receives the hovered node, pin and link.
    static void hover(const PointerInput & input, const Scene & scene, EditorState & state, InteractionResult & result)
    {
        if (std::abs(input.wheel) > 0.0F)
        {
            state.canvas.zoomAt(input.position, std::pow(ZOOM_STEP, input.wheel));
        }
        const ui::Vec2 point = state.canvas.toCanvas(input.position);
        result.hovered_node = nodeAt(scene, drawOrder(scene.views, state.selection), point);
        result.hovered_pin = pinAt(scene, point, PIN_HIT_RADIUS);
        if (!result.hovered_node.has_value())
        {
            result.hovered_link = linkAt(scene, point, LINK_HIT_TOLERANCE / state.canvas.zoom());
        }
    }

    Gesture _state{ Idle{} }; ///< The gesture in progress.
};

} // namespace gfc::editor
