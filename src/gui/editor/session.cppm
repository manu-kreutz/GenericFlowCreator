module;

#include "gfc/contracts.hpp"

// An editing session: the open document, the pointer interaction on it and the operations the user can
// run. It is independent of the UI library: menus, shortcuts, panels and context menus of any front-end
// call these operations (through the command table of :commands), so all of them run the same tested
// logic. Changes of the flow go through apply(edit), the one edit path (see :edits).
export module gfc.editor:session;

import std;
import gfc.core;
import gfc.app;
import gfc.data;
import gfc.model;
import gfc.ui;
import :document;
import :edits;
import :hit_test;
import :interaction;
import :layout;
import :node_view;
import :painter;
import :recovery;
import :state;

export namespace gfc::editor {

/// A message for the status bar.
struct Notice
{
    core::Severity severity{}; ///< INFO for confirmations, WARNING/ERROR for problems.
    std::string text;          ///< The message.

    /// @brief Compares all members.
    /// @return true if both notices are equal.
    [[nodiscard]] bool operator==(const Notice &) const = default;
};

/// Opening other files (also reloading), waiting until the user decides about unsaved changes.
struct OpenPaths
{
    std::vector<std::filesystem::path> paths; ///< The files and folders to open.

    /// @brief Compares the paths.
    /// @return true if both open the same paths.
    [[nodiscard]] bool operator==(const OpenPaths &) const = default;
};

/// Quitting the application, waiting until the user decides about unsaved changes.
struct Quit
{
    /// @brief All quit actions are equal.
    /// @return true.
    [[nodiscard]] bool operator==(const Quit &) const = default;
};

/// An action that would lose unsaved changes and therefore waits for the user's answer.
using GuardedAction = std::variant<OpenPaths, Quit>;

/// The user's answer to "save the unsaved changes?".
enum class Answer : std::uint8_t
{
    SAVE,    ///< Save every changed flow, then run the action.
    DISCARD, ///< Run the action and lose the changes.
    CANCEL,  ///< Do not run the action.
};

/// The open document, its pointer interaction and the operations on it.
class Session
{
public:
    static constexpr float FIT_MARGIN = 40.0F; ///< Free space around the nodes when fitting, in pixels.

    /// @brief Starts a session without documents.
    /// @param[in] formats  the supported file formats.
    /// @param[in] style    the node sizes.
    explicit Session(data::FormatSet formats, NodeStyle style = {}) :
        _formats(std::move(formats)),
        _style(style)
    {}

    /// @brief Opens libraries and flows, replacing the current document. Paths are untrusted (GUI-006):
    /// whatever fails is reported as a problem and a notice.
    /// @param[in] paths  files and directories.
    void open(std::span<const std::filesystem::path> paths)
    {
        _replacing.reset(); // the flow that was to be saved is gone
        _document = Document::open(paths, _formats);
        _interaction.cancel();
        _fit_pending = true;
        _notice = loadNotice();
    }

    /// @brief Opens libraries and flows unless that would lose unsaved changes; then the opening waits for
    /// the user's answer (see pending() and answer()).
    /// @param[in] paths  files and directories.
    void requestOpen(std::span<const std::filesystem::path> paths)
    {
        OpenPaths action{ .paths = { std::from_range, paths } };
        if (_document.hasUnsavedChanges())
        {
            _pending = std::move(action);
            return;
        }
        open(action.paths);
    }

    /// @brief Restores the unsaved changes of a session that ended unexpectedly (GUI-010): opens the files it
    /// had open, replacing the current document, and applies the changes on top, which stay unsaved.
    /// @param[in] recovery  the unsaved changes (untrusted).
    /// @return true if every flow was restored; otherwise the reasons are among the problems.
    bool restore(const Recovery & recovery)
    {
        open(recovery.sources);
        const std::size_t restored = _document.restore(recovery.flows);
        const bool complete = restored == recovery.flows.size();
        _notice = Notice{
            .severity = complete ? core::Severity::INFO : core::Severity::ERROR,
            .text = std::format("Restored {} of {} flow(s) with unsaved changes{}",
                                restored,
                                recovery.flows.size(),
                                complete ? "" : ", see Problems"),
        };
        return complete;
    }

    /// @brief Asks to quit the application.
    /// @return true if the application may quit now; false if the quit waits for the user's answer about
    ///         unsaved changes (see pending() and answer()).
    [[nodiscard]] bool requestQuit()
    {
        if (_document.hasUnsavedChanges())
        {
            _pending = Quit{};
            return false;
        }
        return true;
    }

    /// @brief The action waiting for the user's answer about unsaved changes.
    /// @return the action, or std::nullopt if nothing waits.
    [[nodiscard]] const std::optional<GuardedAction> & pending() const noexcept
    {
        return _pending;
    }

    /// @brief Answers the question about unsaved changes and runs the waiting action unless the answer is
    /// CANCEL or the changes could not be saved (the notice then tells why).
    /// @param[in] answer  the user's answer.
    /// @return true if the waiting action was a quit and the application may quit now.
    /// @pre an action is waiting.
    bool answer(Answer answer) GFC_PRE(pending().has_value())
    {
        GuardedAction action = *std::exchange(_pending, std::nullopt);
        if (answer == Answer::CANCEL || (answer == Answer::SAVE && !saveAll()))
        {
            return false;
        }
        if (const auto * open_paths = std::get_if<OpenPaths>(&action))
        {
            open(open_paths->paths);
            return false;
        }
        return true;
    }

    /// @brief Activates another loaded flow.
    /// @param[in] index  the index into the workspace's flows.
    void activateFlow(std::size_t index) GFC_PRE(index < document().workspace().flows.size())
    {
        _document.activate(index);
        _interaction.cancel();
        _fit_pending = true;
    }

    /// @brief The document.
    /// @return the open document.
    [[nodiscard]] const Document & document() const noexcept
    {
        return _document;
    }

    /// @brief The node sizes.
    /// @return the style.
    [[nodiscard]] const NodeStyle & style() const noexcept
    {
        return _style;
    }

    /// @brief The last status message.
    /// @return the notice, if any.
    [[nodiscard]] const std::optional<Notice> & notice() const noexcept
    {
        return _notice;
    }

    /// @brief Shows a message of the front-end in the status bar, in place of the last one.
    /// @param[in] notice  the message.
    void notify(Notice notice)
    {
        _notice = std::move(notice);
    }

    /// @brief Tells whether the session takes commands: no drag is in progress and no question waits.
    /// @return true if commands may run.
    [[nodiscard]] bool idle() const noexcept
    {
        return !_interaction.active() && !_pending.has_value() && !_replacing.has_value();
    }

    /// @brief Loads the same paths again, unless that would lose unsaved changes (see requestOpen).
    void reload()
    {
        const std::vector<std::filesystem::path> sources{ std::from_range, _document.sources() };
        requestOpen(sources);
    }

    /// @brief Starts a new, empty flow (see Document::newFlow) and shows it.
    void newFlow()
    {
        _document.newFlow();
        _interaction.cancel();
        _fit_pending = true;
        _notice = Notice{ .severity = core::Severity::INFO, .text = "New flow: add nodes from the node library" };
    }

    /// @brief Writes the active flow and reports the outcome. A new flow has no file yet: then the session
    /// asks the front-end to choose one (see takeSaveAsRequest).
    /// @pre a flow is active.
    void save() GFC_PRE(document().hasFlow())
    {
        if (!_document.hasFile())
        {
            _save_as_requested = true;
            return;
        }
        const auto written = _document.save(_formats);
        _notice = written.has_value()
                      ? Notice{ .severity = core::Severity::INFO, .text = std::format("Saved {}", _document.path().string()) }
                      : Notice{ .severity = core::Severity::ERROR, .text = core::format(written.error()) };
    }

    /// @brief Writes the active flow to another file, which becomes its file, and reports the outcome.
    /// @param[in] path  the file (untrusted: a failure is reported, never thrown).
    /// @pre a flow is active.
    void saveAs(const std::filesystem::path & path) GFC_PRE(document().hasFlow())
    {
        const auto written = _document.saveAs(path, _formats);
        _notice = written.has_value() ? Notice{ .severity = core::Severity::INFO, .text = std::format("Saved {}", path.string()) }
                                      : Notice{ .severity = core::Severity::ERROR, .text = core::format(written.error()) };
    }

    /// @brief Writes the active flow to another file (see saveAs) unless that would replace a file other than
    /// the flow's own; then saving waits for the user's answer (see replacing()).
    /// @param[in] path  the file (untrusted).
    /// @pre a flow is active.
    void requestSaveAs(const std::filesystem::path & path) GFC_PRE(document().hasFlow())
    {
        std::error_code error;
        const bool exists = std::filesystem::is_regular_file(path, error);
        const bool own_file = _document.hasFile() && std::filesystem::equivalent(path, _document.path(), error);
        if (exists && !own_file)
        {
            _replacing = path;
            return;
        }
        saveAs(path);
    }

    /// @brief The existing file that Save as would replace, while it waits for the user's answer.
    /// @return the file, or std::nullopt if nothing waits.
    [[nodiscard]] const std::optional<std::filesystem::path> & replacing() const noexcept
    {
        return _replacing;
    }

    /// @brief Replaces the existing file with the active flow, as the user confirmed.
    /// @pre a file waits to be replaced.
    void confirmReplace() GFC_PRE(replacing().has_value())
    {
        const std::filesystem::path path = *std::exchange(_replacing, std::nullopt);
        saveAs(path);
    }

    /// @brief Keeps the existing file and asks the front-end for another file name (see takeSaveAsRequest).
    /// @pre a file waits to be replaced.
    void cancelReplace() GFC_PRE(replacing().has_value())
    {
        _replacing.reset();
        _save_as_requested = true;
    }

    /// @brief Tells whether a file name is needed since the last call, because Save was chosen for a flow
    /// without a file or an existing file is not to be replaced, so the front-end asks for one.
    /// @return true once per request.
    [[nodiscard]] bool takeSaveAsRequest() noexcept
    {
        return std::exchange(_save_as_requested, false);
    }

    /// @brief Selects one node, e.g. before a context menu acts on it.
    /// @param[in] id  the node id; unknown ids are ignored.
    void select(std::string_view id)
    {
        if (_document.hasFlow() && _document.flow().findNode(id).has_value())
        {
            selectNodes({ std::string{ id } });
        }
    }

    /// @brief Selects one link instead of the selected nodes, e.g. to show it in the Inspector.
    /// @param[in] to  the input pin of the link; unknown links are ignored.
    void selectLink(const model::PinRef & to)
    {
        if (_document.hasFlow() && _document.flow().findLink(to).has_value())
        {
            _document.state().selection.clear();
            _document.state().selected_link = to;
        }
    }

    /// @brief Selects one link and moves the view to the middle of it (e.g. from the problems list).
    /// @param[in] to  the input pin of the link; unknown links are ignored.
    void focusLink(const model::PinRef & to)
    {
        if (!_document.hasFlow())
        {
            return;
        }
        const Scene scene = _document.scene();
        const auto link = _document.flow().findLink(to);
        const auto curve = link.has_value() ? scene.curve(*link) : std::nullopt;
        if (curve.has_value())
        {
            selectLink(to);
            _document.state().canvas.centerOn(bezierPoint(*curve, 0.5F), _view_size);
        }
    }

    /// @brief Undoes the last change.
    /// @pre there is a change to undo.
    void undo() GFC_PRE(document().canUndo())
    {
        _document.undo();
    }

    /// @brief Redoes the last undone change.
    /// @pre there is a change to redo.
    void redo() GFC_PRE(document().canRedo())
    {
        _document.redo();
    }

    /// @brief Selects every node.
    /// @pre a flow is active.
    void selectAll() GFC_PRE(document().hasFlow())
    {
        selectNodes(_document.flow().nodes | std::views::transform(&model::Node::id) | std::ranges::to<Selection>());
    }

    /// @brief Selects nothing: no node and no link.
    void clearSelection() noexcept
    {
        _document.state().selection.clear();
        _document.state().selected_link.reset();
    }

    /// @brief Removes the selected nodes with their links, or the selected link, as one undo step.
    /// @return true if they were removed.
    /// @pre a node or a link is selected.
    bool deleteSelection() GFC_PRE(document().state().hasSelection())
    {
        if (const auto link = _document.state().selected_link; link.has_value())
        {
            return removeLink(*link);
        }
        const Selection & selection = _document.state().selection;
        return apply(RemoveNodes{ .ids = { selection.begin(), selection.end() } });
    }

    /// @brief Arranges all nodes automatically, as one undo step, and shows them all.
    /// @pre a flow is active.
    void autoArrange() GFC_PRE(document().hasFlow())
    {
        _document.autoArrange();
        _fit_pending = true;
    }

    /// @brief Shows all nodes (at the next update, when the size of the view is known).
    void fitView() noexcept
    {
        _fit_pending = true;
    }

    /// @brief Zooms to 100 % around the centre of the view.
    void resetZoom()
    {
        Canvas & canvas = _document.state().canvas;
        // Zooming by the factor 1 / zoom ends at exactly zoom = 1.
        canvas.zoomAt(_view_size * 0.5F, 1.0F / canvas.zoom());
    }

    /// @brief Applies an edit to the active flow as one undo step (see Document::apply). A refused edit
    /// leaves the flow unchanged and its reason in the notice.
    /// @param[in] edit  the edit.
    /// @return true if the edit was applied.
    /// @tparam E  the edit type.
    /// @pre a flow is active.
    template<FlowEdit E>
    bool apply(const E & edit)
    {
        GFC_ASSERT(_document.hasFlow()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        const std::expected<void, std::string> applied = _document.apply(edit);
        if (!applied.has_value())
        {
            _notice = Notice{ .severity = core::Severity::WARNING, .text = applied.error() };
        }
        return applied.has_value();
    }

    /// @brief Places a new node of a type with default parameters and selects it.
    /// @param[in] type_id   the node type id.
    /// @param[in] position  its top-left corner in canvas coordinates.
    /// @return true if it was placed; otherwise the notice tells why (e.g. an unknown type).
    /// @pre a flow is active.
    bool placeNode(std::string_view type_id, ui::Vec2 position) GFC_PRE(document().hasFlow())
    {
        std::string id = newNodeId(_document.flow(), type_id);
        const PlaceNode edit{ .node = { .id = id, .type = std::string{ type_id }, .label = {}, .parameters = {} }, .position = position };
        if (!apply(edit))
        {
            return false;
        }
        selectNodes({ std::move(id) });
        return true;
    }

    /// @brief Gives a node the name the user typed, without the blanks around it, as one undo step. The name it
    /// has already changes nothing.
    /// @param[in] typed  the node and the typed name; an empty or blank name shows the id instead.
    /// @return true if the node has the name; otherwise the notice tells why it is refused.
    /// @pre a flow is active.
    bool renameNode(const SetNodeLabel & typed) GFC_PRE(document().hasFlow())
    {
        const SetNodeLabel edit{ .node = typed.node, .label = std::string{ trimmed(typed.label) } };
        if (const auto node = _document.flow().findNode(edit.node); node.has_value() && node->label == edit.label)
        {
            return true;
        }
        return apply(edit);
    }

    /// @brief Removes the link into an input pin, as one undo step.
    /// @param[in] to  the input pin.
    /// @return true if it was removed.
    /// @pre a flow is active.
    bool removeLink(const model::PinRef & to) GFC_PRE(document().hasFlow())
    {
        return apply(DisconnectPin{ .to = to });
    }

    /// @brief The canvas point in the middle of the view, e.g. to place a node chosen from a list.
    /// @return the point in canvas coordinates.
    [[nodiscard]] ui::Vec2 viewCenter() const
    {
        // The centre of the view is half its size away from its top-left corner.
        return _document.state().canvas.toCanvas(_view_size * 0.5F);
    }

    /// @brief The pointer feedback of the last update (hover, rubber band, dragged link).
    /// @return the overlay.
    [[nodiscard]] const Overlay & overlay() const noexcept
    {
        return _overlay;
    }

    /// @brief Why the link being dragged could not be made where the pointer is (GUI-004).
    /// @return the reason, or std::nullopt if no link is dragged, it is not over a pin or it fits.
    [[nodiscard]] const std::optional<std::string> & linkHint() const noexcept
    {
        return _link_hint;
    }

    /// @brief Selects one node and moves the view to it (e.g. from the outline or the problems list).
    /// @param[in] id  the node id; unknown ids are ignored.
    void focus(std::string_view id)
    {
        if (!_document.hasFlow())
        {
            return;
        }
        const Scene scene = _document.scene();
        if (const auto index = scene.find(id); index.has_value())
        {
            selectNodes({ std::string{ id } });
            _document.state().canvas.centerOn(scene.rect(*index).center(), _view_size);
        }
    }

    /// @brief Processes one frame of the editor view: refreshes the node views, runs the pointer
    /// interaction, records finished drags as undo steps and links pins dropped onto each other.
    /// @param[in] input      the pointer state.
    /// @param[in] view_size  the size of the editor view.
    /// @param[in] measure    measures text in the backend's fonts.
    /// @return what the interaction changed (hover, context menu, …).
    InteractionResult update(const PointerInput & input, ui::Vec2 view_size, ui::TextMeasure measure)
    {
        _view_size = view_size;
        if (!_document.hasFlow())
        {
            return {};
        }
        refresh(measure);
        InteractionResult result = _interaction.update(input, _document.scene(), _document.state());
        if (result.positions_committed)
        {
            _document.commitPositions();
        }
        if (result.link_request.has_value())
        {
            apply(ConnectPins{ .link = *result.link_request });
        }
        if (result.rewire_request.has_value())
        {
            const RewireRequest & request = *result.rewire_request;
            const bool moved = apply(RewireLink{ .to = request.to, .link = request.link });
            if (moved)
            {
                selectLink(request.link.to); // the moved link stays selected
            }
        }
        refresh(measure); // an edit of this frame is shown in this frame's painting
        const auto dragged = _interaction.draggedLink();
        _overlay = {
            .hovered_node = result.hovered_node,
            .hovered_link = result.hovered_link,
            .hovered_pin = result.hovered_pin,
            .selection_box = _interaction.selectionBox(),
            .dragged_link = linkPreview(),
            .rewired_link = dragged.has_value() && dragged->rewiring.has_value() ? std::optional{ dragged->rewiring->to } : std::nullopt,
        };
        return result;
    }

    /// @brief Paints the editor view as of the last update.
    /// @param[in] palette  the colours.
    /// @return the drawing commands in view coordinates; none while no flow is shown.
    [[nodiscard]] ui::DrawList paint(const ui::Palette & palette) const
    {
        if (!_document.hasFlow() || _document.viewsStale())
        {
            return {};
        }
        Painter painter{ palette, _style };
        return std::move(painter).paint(_document.scene(), _document.state(), _overlay, _view_size);
    }

private:
    /// @brief Selects nodes instead of the selected link: nodes or a link are selected, never both.
    /// @param[in] nodes  the node ids.
    void selectNodes(Selection nodes)
    {
        _document.state().selection = std::move(nodes);
        _document.state().selected_link.reset();
    }

    /// @brief Rebuilds stale node views and fits the view once after loading.
    /// @param[in] measure  measures text in the backend's fonts.
    void refresh(ui::TextMeasure measure)
    {
        if (_document.viewsStale())
        {
            _document.refreshViews(measure, _style);
        }
        if (_fit_pending && _view_size.x > 0.0F && _view_size.y > 0.0F)
        {
            fitNow();
        }
    }

    /// @brief Shows all nodes now.
    void fitNow()
    {
        if (const auto area = bounds(_document.views(), _document.state().positions); area.has_value())
        {
            _document.state().canvas.fit(*area, _view_size, FIT_MARGIN);
        }
        _fit_pending = false;
    }

    /// @brief The link that dropping the dragged link on a pin makes.
    /// @param[in] scene    the drawn flow.
    /// @param[in] dragged  the dragged link.
    /// @param[in] target   the pin it is dropped on.
    /// @return the new link, or the selected link with its moved end.
    [[nodiscard]] static model::Link droppedLink(const Scene & scene, const DraggedLink & dragged, const model::PinRef & target)
    {
        if (dragged.rewiring.has_value())
        {
            return rewiredLink(*dragged.rewiring, { .fixed = dragged.from, .target = target });
        }
        return orientedLink(scene, dragged.from, target);
    }

    /// @brief Checks a dropped link against the model rules without changing the flow.
    /// @param[in] dragged  the dragged link.
    /// @param[in] link     the link that dropping it makes.
    /// @return nothing, or why the link would be refused.
    [[nodiscard]] std::expected<void, std::string> checkDropped(const DraggedLink & dragged, const model::Link & link) const
    {
        if (!dragged.rewiring.has_value())
        {
            return _document.check(ConnectPins{ .link = link });
        }
        RewireLink edit;
        edit.to = dragged.rewiring->to;
        edit.link = link;
        return _document.check(edit);
    }

    /// @brief Checks the link being dragged (a new link, or the selected link with a moved end) against the
    /// model rules and describes it for painting. The check runs only when the pair of pins changes, not
    /// every frame.
    /// @return the preview, or std::nullopt if no link is dragged.
    [[nodiscard]] std::optional<LinkPreview> linkPreview()
    {
        const std::optional<DraggedLink> dragged = _interaction.draggedLink();
        if (!dragged.has_value())
        {
            _link_check.reset();
            _link_hint.reset();
            return std::nullopt;
        }
        const Scene scene = _document.scene();
        const ui::Vec2 from = scene.pinCenter(dragged->from).value_or(dragged->pointer);
        if (!dragged->target.has_value())
        {
            _link_hint.reset();
            return LinkPreview{ .from = from, .to = dragged->pointer, .verdict = LinkVerdict::OPEN };
        }
        const model::Link link = droppedLink(scene, *dragged, *dragged->target);
        if (_link_check != link)
        {
            const std::expected<void, std::string> fits = checkDropped(*dragged, link);
            _link_hint = fits.has_value() ? std::nullopt : std::optional{ fits.error() };
            _link_check = link;
        }
        const ui::Vec2 to = scene.pinCenter(*dragged->target).value_or(dragged->pointer);
        const LinkVerdict verdict = _link_hint.has_value() ? LinkVerdict::REFUSED : LinkVerdict::FITS;
        return LinkPreview{ .from = from, .to = to, .verdict = verdict };
    }

    /// @brief Writes every changed flow and reports the outcome.
    /// @return true if all were written.
    bool saveAll()
    {
        const auto written = _document.saveAll(_formats);
        _notice = written.has_value() ? Notice{ .severity = core::Severity::INFO, .text = std::format("Saved {} file(s)", *written) }
                                      : Notice{ .severity = core::Severity::ERROR, .text = core::format(written.error()) };
        return written.has_value();
    }

    /// @brief Summarises a load for the status bar.
    /// @return e.g. "Loaded 1 library and 1 flow" or the number of errors.
    [[nodiscard]] Notice loadNotice() const
    {
        const app::Workspace & workspace = _document.workspace();
        const auto errors = std::ranges::count(workspace.diagnostics, core::Severity::ERROR, &core::Diagnostic::severity);
        if (errors > 0)
        {
            return { .severity = core::Severity::ERROR, .text = std::format("{} error(s) while loading, see Problems", errors) };
        }
        return {
            .severity = core::Severity::INFO,
            .text = std::format("Loaded {} library file(s) and {} flow file(s)", workspace.library_count, workspace.flow_count),
        };
    }

    data::FormatSet _formats;                        ///< Supported file formats.
    NodeStyle _style;                                ///< Node sizes.
    Document _document;                              ///< The open document.
    Interaction _interaction;                        ///< Pointer interaction.
    Overlay _overlay;                                ///< Pointer feedback of the last update.
    ui::Vec2 _view_size;                             ///< Size of the editor view in the last update.
    bool _fit_pending{};                             ///< Fit the view at the next update.
    std::optional<Notice> _notice;                   ///< Last status message.
    std::optional<GuardedAction> _pending;           ///< Action waiting for the answer about unsaved changes.
    std::optional<model::Link> _link_check;          ///< The dragged link checked last.
    std::optional<std::string> _link_hint;           ///< Why it is refused, if it is.
    bool _save_as_requested{};                       ///< The front-end is to ask for a file name.
    std::optional<std::filesystem::path> _replacing; ///< Existing file waiting for the answer whether to replace it.
};

} // namespace gfc::editor
