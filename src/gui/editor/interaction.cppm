// The editor's pointer interaction as a state machine: select, drag nodes, box-select, pan and zoom.
// The UI backend translates its input into a PointerInput once per frame; everything else happens here,
// so the behaviour is the same with every UI library and is unit-tested.
export module gfc.editor:interaction;

import std;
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

/// Number of Button values.
inline constexpr std::size_t BUTTON_COUNT = static_cast<std::size_t>(Button::MIDDLE) + 1;

/// The pointer state of one frame, in view coordinates.
struct PointerInput
{
    ui::Vec2 position;                        ///< Pointer position relative to the editor view.
    bool hovered{};                           ///< Whether the pointer is over the view (and not over another window).
    std::array<bool, BUTTON_COUNT> pressed{}; ///< Buttons pressed this frame.
    std::array<bool, BUTTON_COUNT> down{};    ///< Buttons held down.
    bool double_clicked{};                    ///< The left button was double-clicked this frame.
    float wheel{};                            ///< Vertical wheel movement (positive: away from the user).
    bool shift{};                             ///< Shift is held.
    bool ctrl{};                              ///< Ctrl (Cmd on macOS) is held.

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

/// The pointer interaction of the editor view: a state machine over the gestures Idle, Panning,
/// DraggingNodes and BoxSelecting. Each frame advances the current gesture with the frame's input.
class Interaction
{
public:
    static constexpr float DRAG_THRESHOLD = 3.0F;     ///< Pointer movement in view pixels before a press becomes a drag.
    static constexpr float ZOOM_STEP = 1.15F;         ///< Zoom factor per wheel notch.
    static constexpr float PIN_HIT_RADIUS = 8.0F;     ///< Pin hit radius in canvas units.
    static constexpr float LINK_HIT_TOLERANCE = 5.0F; ///< Link hit distance in view pixels.

    /// @brief Processes the input of one frame.
    /// @param[in]     input  the pointer state.
    /// @param[in]     scene  the drawn flow; its positions are those of @p state.
    /// @param[in,out] state  canvas, positions and selection; changed by the gesture.
    /// @return what changed.
    InteractionResult update(const PointerInput & input, const Scene & scene, EditorState & state)
    {
        Step step{ input, scene };
        const auto advance = [&step, &state](auto & gesture) -> Gesture
        {
            return step.advance(std::move(gesture), state);
        };
        _state = std::visit(advance, _state);
        if (!active() && input.hovered)
        {
            step.hover(state);
        }
        return std::move(step).result();
    }

    /// @brief The rubber band of a box selection.
    /// @return the selection box in canvas coordinates, or std::nullopt if no box selection is active.
    [[nodiscard]] std::optional<ui::Rect> selectionBox() const
    {
        if (!std::holds_alternative<BoxSelecting>(_state))
        {
            return std::nullopt;
        }
        const auto & box = std::get<BoxSelecting>(_state);
        return ui::Rect::fromCorners(box.start, box.current);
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

    /// How a click selects a node.
    enum class SelectMode : std::uint8_t
    {
        REPLACE, ///< The node becomes the only selected node (plain click).
        ADD,     ///< The node joins the selection (Shift or Ctrl click).
    };

    /// One frame of interaction: the frame's input and scene, and what the frame changed. The editor state
    /// is passed to every call that reads or changes it, so the step holds only values and a view of the
    /// document (LNG-011, D-18). `advance` has one overload per gesture and returns the gesture of the next
    /// frame.
    class Step
    {
    public:
        /// @brief Prepares a frame.
        /// @param[in] input  the pointer state.
        /// @param[in] scene  the drawn flow; a view of the document, which outlives the step.
        Step(const PointerInput & input, const Scene & scene) :
            _input(input),
            _scene(scene)
        {}

        /// @brief Starts a gesture on a button press.
        /// @param[in] idle  no gesture (no data).
        /// @param[in,out] state  the editor state.
        /// @return the started gesture, or Idle.
        Gesture advance([[maybe_unused]] Idle idle, EditorState & state)
        {
            if (!input().hovered)
            {
                return Idle{};
            }
            if (input().wasPressed(Button::MIDDLE) || input().wasPressed(Button::RIGHT))
            {
                return startPanning(state);
            }
            if (!input().wasPressed(Button::LEFT))
            {
                return Idle{};
            }
            const std::optional<std::string> node = nodeUnderPointer(state);
            if (!node.has_value())
            {
                return pressBackground(state);
            }
            _result.activated_node = input().double_clicked ? node : std::nullopt;
            return pressNode(*node, state);
        }

        /// @brief Continues panning; a right click without movement opens a context menu.
        /// @param[in] panning  the gesture.
        /// @param[in,out] state  the editor state.
        /// @return the continued gesture, or Idle on release.
        Gesture advance(Panning panning, EditorState & state)
        {
            panning.moved = panning.moved || beyondThreshold(panning.start);
            if (panning.moved)
            {
                state.canvas.pan(input().position - panning.last); // the canvas follows the pointer 1:1
            }
            panning.last = input().position;
            if (input().isDown(panning.button))
            {
                return panning;
            }
            if (!panning.moved && panning.button == Button::RIGHT)
            {
                _result.open_context_menu = true;
                _result.context_node = std::move(panning.node);
            }
            return Idle{};
        }

        /// @brief Continues dragging nodes; commits the move on release.
        /// @param[in] dragging  the gesture.
        /// @param[in,out] state  the editor state.
        /// @return the continued gesture, or Idle on release.
        Gesture advance(DraggingNodes dragging, EditorState & state)
        {
            dragging.moved = dragging.moved || beyondThreshold(dragging.start);
            if (dragging.moved)
            {
                moveNodes(dragging, state);
            }
            if (input().isDown(Button::LEFT))
            {
                return dragging;
            }
            _result.positions_committed = dragging.moved;
            return Idle{};
        }

        /// @brief Continues a box selection; the selection follows the box live.
        /// @param[in] box  the gesture.
        /// @param[in,out] state  the editor state.
        /// @return the continued gesture, or Idle on release.
        Gesture advance(BoxSelecting box, EditorState & state)
        {
            box.current = state.canvas.toCanvas(input().position);
            Selection next = box.base;
            std::ranges::move(nodesIn(scene(), ui::Rect::fromCorners(box.start, box.current)), std::inserter(next, next.end()));
            if (next != state.selection)
            {
                state.selection = std::move(next);
                _result.selection_changed = true;
            }
            if (input().isDown(Button::LEFT))
            {
                return box;
            }
            return Idle{};
        }

        /// @brief Zooms with the wheel and finds what is under the pointer (only while no gesture runs).
        /// @param[in,out] state  the editor state.
        void hover(EditorState & state)
        {
            if (std::abs(input().wheel) > 0.0F)
            {
                // Every wheel notch multiplies the zoom by ZOOM_STEP: factor = ZOOM_STEP^wheel. Fractional
                // touchpad scrolling gives fractional steps, and scrolling back returns to the same zoom.
                state.canvas.zoomAt(input().position, std::pow(ZOOM_STEP, input().wheel));
            }
            const ui::Vec2 point = state.canvas.toCanvas(input().position);
            _result.hovered_node = nodeAt(scene(), drawOrder(scene().views, state.selection), point);
            _result.hovered_pin = pinAt(scene(), point, PIN_HIT_RADIUS);
            if (!_result.hovered_node.has_value())
            {
                // The tolerance is constant on screen: view pixels / zoom = canvas units.
                _result.hovered_link = linkAt(scene(), point, LINK_HIT_TOLERANCE / state.canvas.zoom());
            }
        }

        /// @brief What the frame changed.
        /// @return the result, moved out of the step.
        [[nodiscard]] InteractionResult result() &&
        {
            return std::move(_result);
        }

    private:
        /// @brief The pointer state.
        /// @return the input given at construction.
        [[nodiscard]] const PointerInput & input() const noexcept
        {
            return _input;
        }

        /// @brief The drawn flow.
        /// @return the scene given at construction.
        [[nodiscard]] const Scene & scene() const noexcept
        {
            return _scene;
        }

        /// @brief Tells whether the pointer moved far enough from a press to count as a drag.
        /// @param[in] start  the pointer position at the press (view).
        /// @return true if |pointer − start| > DRAG_THRESHOLD.
        [[nodiscard]] bool beyondThreshold(ui::Vec2 start) const
        {
            return ui::length(input().position - start) > DRAG_THRESHOLD;
        }

        /// @brief The topmost node under the pointer.
        /// @param[in] state  the editor state.
        /// @return its id, or nothing over the background.
        [[nodiscard]] std::optional<std::string> nodeUnderPointer(const EditorState & state) const
        {
            const ui::Vec2 point = state.canvas.toCanvas(input().position);
            const std::optional<std::size_t> index = nodeAt(scene(), drawOrder(scene().views, state.selection), point);
            if (!index.has_value())
            {
                return std::nullopt;
            }
            return scene().views.at(*index).id;
        }

        /// @brief Starts panning with the pressed middle or right button.
        /// @param[in] state  the editor state.
        /// @return the panning gesture; a right press remembers the node under it for a context menu.
        [[nodiscard]] Gesture startPanning(const EditorState & state) const
        {
            const Button button = input().wasPressed(Button::MIDDLE) ? Button::MIDDLE : Button::RIGHT;
            return Panning{
                .button = button,
                .start = input().position,
                .last = input().position,
                .moved = false,
                .node = button == Button::RIGHT ? nodeUnderPointer(state) : std::nullopt,
            };
        }

        /// @brief Handles a left press on a node: selects it and starts dragging the selection. With Shift or
        /// Ctrl, a selected node is removed from the selection instead.
        /// @param[in] id  the pressed node.
        /// @param[in,out] state  the editor state.
        /// @return the drag gesture, or Idle if the node was removed from the selection.
        Gesture pressNode(const std::string & id, EditorState & state)
        {
            const SelectMode mode = input().shift || input().ctrl ? SelectMode::ADD : SelectMode::REPLACE;
            if (mode == SelectMode::ADD && state.selection.contains(id))
            {
                state.selection.erase(id);
                _result.selection_changed = true;
                return Idle{};
            }
            if (!state.selection.contains(id))
            {
                select(id, mode, state);
            }
            return DraggingNodes{ .start = input().position, .original = selectedPositions(state), .moved = false };
        }

        /// @brief Selects a node.
        /// @param[in] id    the node.
        /// @param[in] mode  whether the node replaces the selection or is added to it.
        /// @param[in,out] state  the editor state.
        void select(const std::string & id, SelectMode mode, EditorState & state)
        {
            if (mode == SelectMode::REPLACE)
            {
                state.selection.clear();
            }
            state.selection.insert(id);
            _result.selection_changed = true;
        }

        /// @brief The positions of the selected nodes, where the drag starts from.
        /// @param[in] state  the editor state.
        /// @return the position of every selected node that has one.
        [[nodiscard]] static Positions selectedPositions(const EditorState & state)
        {
            Positions original;
            for (const std::string & selected : state.selection)
            {
                if (const auto found = state.positions.find(selected); found != state.positions.end())
                {
                    original.insert(*found);
                }
            }
            return original;
        }

        /// @brief Handles a left press on the background: clears the selection (unless Shift/Ctrl) and starts
        /// a box selection.
        /// @param[in,out] state  the editor state.
        /// @return the box selection gesture.
        Gesture pressBackground(EditorState & state)
        {
            if (!(input().shift || input().ctrl) && !state.selection.empty())
            {
                state.selection.clear();
                _result.selection_changed = true;
            }
            const ui::Vec2 point = state.canvas.toCanvas(input().position);
            return BoxSelecting{ .start = point, .current = point, .base = state.selection };
        }

        /// @brief Moves the dragged nodes along with the pointer.
        /// @param[in] dragging  the gesture with the positions at the press.
        /// @param[in,out] state  the editor state.
        void moveNodes(const DraggingNodes & dragging, EditorState & state)
        {
            // The pointer moved in view pixels; nodes move in canvas units: Δcanvas = Δview / zoom.
            const ui::Vec2 delta = (input().position - dragging.start) / state.canvas.zoom();
            for (const auto & [id, original] : dragging.original)
            {
                state.positions.insert_or_assign(id, original + delta);
            }
            _result.positions_changed = true;
        }

        PointerInput _input;       ///< The pointer state.
        Scene _scene;              ///< The drawn flow.
        InteractionResult _result; ///< What the frame changed.
    };

    Gesture _state{ Idle{} }; ///< The gesture in progress.
};

} // namespace gfc::editor
