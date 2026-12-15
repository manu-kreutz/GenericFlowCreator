// The editor's pointer interaction as a state machine: select, drag nodes, box-select, pan and zoom, and
// panning with the arrow keys. The UI backend translates its input into a PointerInput once per frame; everything else happens here,
// so the behaviour is the same with every UI library and is unit-tested.
export module gfc.editor:interaction;

import std;
import gfc.model;
import gfc.ui;
import :canvas;
import :hit_test;
import :layout;
import :node_view;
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

/// The input of one frame for the editor view: the pointer in view coordinates and the held arrow keys.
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
    ui::Vec2 arrows;                          ///< Held arrow keys: −1, 0 or 1 per axis (right and down positive).
    float delta_time{};                       ///< Seconds since the previous frame (for the arrow key speed).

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

/// A request to move the ends of a link: the user dragged an end of the selected link onto another pin.
struct RewireRequest
{
    model::PinRef to; ///< The input pin of the link before the move, which identifies it.
    model::Link link; ///< The link with its new ends.

    /// @brief Compares all members.
    /// @return true if both requests are equal.
    [[nodiscard]] bool operator==(const RewireRequest &) const = default;
};

/// What a frame of interaction changed or asks the UI to do.
struct InteractionResult
{
    bool positions_changed{};                    ///< Nodes moved this frame (while dragging).
    bool positions_committed{};                  ///< A drag ended after moving nodes: record an undo step.
    bool selection_changed{};                    ///< The selection changed.
    bool open_context_menu{};                    ///< A right click without dragging: open a context menu.
    std::optional<std::string> context_node;     ///< The node under the right click, if any.
    std::optional<model::PinRef> context_link;   ///< The input pin of the link under the right click, if any.
    ui::Vec2 context_position;                   ///< Where the right click was, in canvas coordinates.
    std::optional<model::Link> link_request;     ///< A pin was dragged onto another pin: link them (if the model allows).
    std::optional<RewireRequest> rewire_request; ///< An end of the selected link was dragged onto another pin.
    std::optional<std::string> activated_node;   ///< A node was double-clicked.
    std::optional<model::PinRef> activated_link; ///< A link or its label was double-clicked (it is selected).
    std::optional<std::size_t> hovered_node;     ///< The node view under the pointer.
    std::optional<std::size_t> hovered_link;     ///< The link under the pointer.
    std::optional<model::PinRef> hovered_pin;    ///< The pin under the pointer.
};

/// A link being dragged out of a pin, or an end of the selected link being moved, for painting and for
/// checking it before it is made.
struct DraggedLink
{
    model::PinRef from;                  ///< The pin the drag started at, or the end of a re-wired link that stays.
    ui::Vec2 pointer;                    ///< The pointer in canvas coordinates.
    std::optional<model::PinRef> target; ///< The pin under the pointer, if any (never `from`).
    std::optional<model::Link> rewiring; ///< The link whose other end moves; std::nullopt for a new link.
};

/// Which end of a link moves where.
struct EndMove
{
    model::PinRef fixed;  ///< The end that stays (the link's `from` or `to`).
    model::PinRef target; ///< The pin the other end moves to.
};

/// @brief Moves one end of a link to another pin; the other end and the link's type, label and
/// parameters stay.
/// @param[in] original  the link.
/// @param[in] move      the end that stays and where the other one goes.
/// @return the moved link. Whether its ends fit is for the model to decide.
[[nodiscard]] model::Link rewiredLink(model::Link original, const EndMove & move)
{
    if (original.from == move.fixed)
    {
        original.to = move.target;
    }
    else
    {
        original.from = move.target;
    }
    return original;
}

/// @brief Orients a link between two pins from the output to the input, whichever end the user dragged
/// from. Two pins of the same direction stay as dragged; the model refuses them with a reason.
/// @param[in] scene  the drawn flow (for the pin directions).
/// @param[in] start  the pin the drag started at.
/// @param[in] end    the pin it ended at.
/// @return the link.
[[nodiscard]] model::Link orientedLink(const Scene & scene, const model::PinRef & start, const model::PinRef & end)
{
    const auto direction_of = [](const PinView & pin)
    {
        return pin.direction;
    };
    const bool started_at_input = scene.pin(start).transform(direction_of) == model::Direction::INPUT;
    return started_at_input ? model::Link{ .from = end, .to = start, .type = {}, .label = {}, .parameters = {} }
                            : model::Link{ .from = start, .to = end, .type = {}, .label = {}, .parameters = {} };
}

/// The pointer interaction of the editor view: a state machine over the gestures Idle, Panning,
/// DraggingNodes, BoxSelecting and ConnectingPin. Each frame advances the current gesture with the frame's
/// input. A left drag on the background pans; with Shift or Ctrl it draws a selection box. The arrow keys
/// pan while no gesture runs. A left click without movement selects the link (or link label) under it, or
/// clears the selection over the empty background. Dragging an end of the selected link moves that end to
/// another pin (RewiringLink).
class Interaction
{
public:
    static constexpr float DRAG_THRESHOLD = 3.0F;     ///< Pointer movement in view pixels before a press becomes a drag.
    static constexpr float ZOOM_STEP = 1.15F;         ///< Zoom factor per wheel notch.
    static constexpr float PIN_HIT_RADIUS = 8.0F;     ///< Pin hit radius in canvas units.
    static constexpr float LINK_HIT_TOLERANCE = 5.0F; ///< Link hit distance in view pixels.
    static constexpr float KEY_PAN_SPEED = 800.0F;    ///< Arrow key panning in view pixels per second.
    /// Longest time one frame pans for, in seconds. The GUI draws no frames while nothing changes (GUI-009),
    /// so the first frame after a pause reports the whole pause, which must not make the view jump.
    static constexpr float MAX_KEY_PAN_STEP = 0.1F;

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
        if (!active())
        {
            step.panWithArrows(state);
        }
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

    /// @brief The link being dragged out of a pin.
    /// @return the dragged link, or std::nullopt if no pin is being dragged.
    [[nodiscard]] std::optional<DraggedLink> draggedLink() const
    {
        if (const auto * rewiring = std::get_if<RewiringLink>(&_state); rewiring != nullptr)
        {
            return DraggedLink{
                .from = rewiring->fixed,
                .pointer = rewiring->pointer,
                .target = rewiring->target,
                .rewiring = rewiring->original,
            };
        }
        if (const auto * connecting = std::get_if<ConnectingPin>(&_state); connecting != nullptr)
        {
            return DraggedLink{
                .from = connecting->from,
                .pointer = connecting->pointer,
                .target = connecting->target,
                .rewiring = std::nullopt,
            };
        }
        return std::nullopt;
    }

    /// @brief Tells whether a pointer gesture is in progress.
    /// @return true while panning, dragging, box-selecting or connecting pins.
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

    /// Panning with any button (the left one only from the background).
    struct Panning
    {
        Button button{};                   ///< The held button.
        ui::Vec2 start;                    ///< Pointer position at the press (view).
        ui::Vec2 last;                     ///< Pointer position of the previous frame (view).
        bool moved{};                      ///< Whether the pointer moved beyond the drag threshold.
        std::optional<std::string> node;   ///< The node under a right-button press.
        std::optional<model::PinRef> link; ///< The input pin of the link under a right or left button press.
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

    /// Dragging a link out of a pin with the left button.
    struct ConnectingPin
    {
        model::PinRef from;                  ///< The pin the drag started at.
        ui::Vec2 pointer;                    ///< The pointer (canvas).
        std::optional<model::PinRef> target; ///< The pin under the pointer.
    };

    /// Moving one end of the selected link with the left button.
    struct RewiringLink
    {
        model::Link original;                ///< The link as it is.
        model::PinRef fixed;                 ///< The end that stays.
        ui::Vec2 pointer;                    ///< The pointer (canvas).
        std::optional<model::PinRef> target; ///< The pin under the pointer, other than `fixed`.
    };

    /// The gesture in progress.
    using Gesture = std::variant<Idle, Panning, DraggingNodes, BoxSelecting, ConnectingPin, RewiringLink>;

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
            const ui::Vec2 point = state.canvas.toCanvas(input().position);
            if (const auto pin = pinAt(scene(), point, PIN_HIT_RADIUS); pin.has_value())
            {
                return pressPin(*pin, point, state);
            }
            const std::optional<std::string> node = nodeUnderPointer(state);
            if (!node.has_value())
            {
                activateLink(state);
                return pressBackground(state);
            }
            _result.activated_node = input().double_clicked ? node : std::nullopt;
            return pressNode(*node, state);
        }

        /// @brief Continues panning; a right click without movement opens a context menu, a left click
        /// without movement selects the link under it or clears the selection.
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
                _result.context_link = std::move(panning.link);
                _result.context_position = state.canvas.toCanvas(panning.start);
            }
            if (!panning.moved && panning.button == Button::LEFT)
            {
                selectLink(std::move(panning.link), state); // a plain click on a link or the background
            }
            return Idle{};
        }

        /// @brief Continues dragging a link out of a pin; on release over another pin, asks to link them.
        /// @param[in] connecting  the gesture.
        /// @param[in,out] state  the editor state.
        /// @return the continued gesture, or Idle on release.
        Gesture advance(ConnectingPin connecting, EditorState & state)
        {
            connecting.pointer = state.canvas.toCanvas(input().position);
            const auto other = [&connecting](const model::PinRef & pin)
            {
                return pin != connecting.from ? std::optional{ pin } : std::nullopt;
            };
            connecting.target = pinAt(scene(), connecting.pointer, PIN_HIT_RADIUS).and_then(other);
            if (input().isDown(Button::LEFT))
            {
                return connecting;
            }
            if (connecting.target.has_value())
            {
                _result.link_request = orientedLink(scene(), connecting.from, *connecting.target);
            }
            return Idle{};
        }

        /// @brief Continues moving an end of the selected link; on release over another pin, asks to move it
        /// there.
        /// @param[in] rewiring  the gesture.
        /// @param[in,out] state  the editor state.
        /// @return the continued gesture, or Idle on release.
        Gesture advance(RewiringLink rewiring, EditorState & state)
        {
            rewiring.pointer = state.canvas.toCanvas(input().position);
            const auto other = [&rewiring](const model::PinRef & pin)
            {
                return pin != rewiring.fixed ? std::optional{ pin } : std::nullopt;
            };
            rewiring.target = pinAt(scene(), rewiring.pointer, PIN_HIT_RADIUS).and_then(other);
            if (input().isDown(Button::LEFT))
            {
                return rewiring;
            }
            if (rewiring.target.has_value())
            {
                model::Link moved = rewiredLink(rewiring.original, { .fixed = rewiring.fixed, .target = *rewiring.target });
                if (moved != rewiring.original)
                {
                    _result.rewire_request = RewireRequest{ .to = rewiring.original.to, .link = std::move(moved) };
                }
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
                state.selected_link.reset();
                _result.selection_changed = true;
            }
            if (input().isDown(Button::LEFT))
            {
                return box;
            }
            return Idle{};
        }

        /// @brief Pans with the held arrow keys: the view moves towards the arrow, so the canvas moves the
        /// other way, at KEY_PAN_SPEED view pixels per second whatever the zoom.
        /// @param[in,out] state  the editor state.
        void panWithArrows(EditorState & state)
        {
            const float time = input().delta_time;
            const float step = std::isfinite(time) ? std::min(time, MAX_KEY_PAN_STEP) : time; // a broken clock stays broken
            const ui::Vec2 delta = input().arrows * (-KEY_PAN_SPEED * step);
            if (ui::isFinite(delta) && ui::lengthSquared(delta) > 0.0F)
            {
                state.canvas.pan(delta);
            }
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
                _result.hovered_link = linkIndexAt(point, state.canvas.zoom());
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

        /// @brief The link under the pointer, unless a node covers it.
        /// @param[in] state  the editor state.
        /// @return the input pin of the link, or nothing.
        [[nodiscard]] std::optional<model::PinRef> linkUnderPointer(const EditorState & state) const
        {
            if (nodeUnderPointer(state).has_value())
            {
                return std::nullopt;
            }
            const ui::Vec2 point = state.canvas.toCanvas(input().position);
            const auto index = linkIndexAt(point, state.canvas.zoom());
            if (!index.has_value())
            {
                return std::nullopt;
            }
            return scene().links.at(*index).to;
        }

        /// @brief The link under a point: its label, where labels are drawn, else its curve.
        /// @param[in] point  the canvas point.
        /// @param[in] zoom   the zoom factor.
        /// @return the index of the link, or std::nullopt.
        [[nodiscard]] std::optional<std::size_t> linkIndexAt(ui::Vec2 point, float zoom) const
        {
            if (zoom >= DETAIL_ZOOM)
            {
                if (const auto label = linkLabelAt(scene(), point); label.has_value())
                {
                    return label;
                }
            }
            // The tolerance is constant on screen: view pixels / zoom = canvas units.
            return linkAt(scene(), point, LINK_HIT_TOLERANCE / zoom);
        }

        /// @brief Handles a left press on a pin: on an end of the selected link it starts moving that end,
        /// on any other pin it starts a new link.
        /// @param[in] pin    the pressed pin.
        /// @param[in] point  the pointer (canvas).
        /// @param[in] state  the editor state.
        /// @return the RewiringLink or ConnectingPin gesture.
        [[nodiscard]] Gesture pressPin(const model::PinRef & pin, ui::Vec2 point, const EditorState & state) const
        {
            if (state.selected_link.has_value())
            {
                const auto link = std::ranges::find(scene().links, *state.selected_link, &model::Link::to);
                if (link != scene().links.end() && (link->from == pin || link->to == pin))
                {
                    const model::PinRef & fixed = link->from == pin ? link->to : link->from;
                    return RewiringLink{ .original = *link, .fixed = fixed, .pointer = point, .target = std::nullopt };
                }
            }
            return ConnectingPin{ .from = pin, .pointer = point, .target = std::nullopt };
        }

        /// @brief On a double click over a link or its label, selects the link and reports it, so the UI
        /// can show it in the Inspector.
        /// @param[in,out] state  the editor state.
        void activateLink(EditorState & state)
        {
            if (!input().double_clicked)
            {
                return;
            }
            if (auto link = linkUnderPointer(state); link.has_value())
            {
                _result.activated_link = link;
                selectLink(std::move(link), state);
            }
        }

        /// @brief Starts panning with the pressed middle or right button.
        /// @param[in] state  the editor state.
        /// @return the panning gesture; a right press remembers the node under it for a context menu.
        [[nodiscard]] Gesture startPanning(const EditorState & state) const
        {
            const Button button = input().wasPressed(Button::MIDDLE) ? Button::MIDDLE : Button::RIGHT;
            const bool for_menu = button == Button::RIGHT;
            return Panning{
                .button = button,
                .start = input().position,
                .last = input().position,
                .moved = false,
                .node = for_menu ? nodeUnderPointer(state) : std::nullopt,
                .link = for_menu ? linkUnderPointer(state) : std::nullopt,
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
            state.selected_link.reset(); // nodes or a link are selected, never both
            _result.selection_changed = true;
        }

        /// @brief Selects a link instead of the selected nodes, or clears the selection.
        /// @param[in] link  the input pin of the link, or std::nullopt to select nothing.
        /// @param[in,out] state  the editor state.
        void selectLink(std::optional<model::PinRef> link, EditorState & state)
        {
            if (state.selection.empty() && state.selected_link == link)
            {
                return;
            }
            state.selection.clear();
            state.selected_link = std::move(link);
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

        /// @brief Handles a left press on the background: pans (a click without movement selects the link
        /// under it or clears the selection on release); with Shift or Ctrl, starts a box selection that adds
        /// to the selection.
        /// @param[in] state  the editor state.
        /// @return the panning or box selection gesture.
        [[nodiscard]] Gesture pressBackground(const EditorState & state) const
        {
            if (!(input().shift || input().ctrl))
            {
                return Panning{
                    .button = Button::LEFT,
                    .start = input().position,
                    .last = input().position,
                    .moved = false,
                    .node = std::nullopt,
                    .link = linkUnderPointer(state),
                };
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
