module;

#include "gfc/contracts.hpp"

// An editing session: the open document plus everything the user can do with it, as commands. It is
// independent of the UI library, so menus, shortcuts and buttons of any front-end call the same tested
// logic.
export module gfc.editor:session;

import std;
import gfc.core;
import gfc.app;
import gfc.data;
import gfc.model;
import gfc.ui;
import :document;
import :hit_test;
import :interaction;
import :layout;
import :node_view;
import :painter;
import :state;

export namespace gfc::editor {

/// What the user can do with the editor.
enum class Command : std::uint8_t
{
    RELOAD,          ///< Load the files again from disk (asks first if that would lose changes).
    SAVE,            ///< Write the active flow (with its layout) to its file.
    UNDO,            ///< Undo the last change.
    REDO,            ///< Redo the last undone change.
    SELECT_ALL,      ///< Select every node.
    CLEAR_SELECTION, ///< Select nothing.
    AUTO_ARRANGE,    ///< Arrange all nodes automatically.
    FIT_VIEW,        ///< Show all nodes.
    RESET_ZOOM,      ///< Zoom to 100 %.
};

/// How a command is shown in menus.
struct CommandInfo
{
    std::string_view label;    ///< Menu label.
    std::string_view shortcut; ///< Shortcut as shown in menus (the UI binds the key).
};

/// @brief Describes a command for menus.
/// @param[in] command  the command.
/// @return label and shortcut text.
[[nodiscard]] constexpr CommandInfo describe(Command command) noexcept
{
    switch (command) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
    {
    case Command::RELOAD:
        return { .label = "Reload", .shortcut = "F5" };
    case Command::SAVE:
        return { .label = "Save", .shortcut = "Ctrl+S" };
    case Command::UNDO:
        return { .label = "Undo", .shortcut = "Ctrl+Z" };
    case Command::REDO:
        return { .label = "Redo", .shortcut = "Ctrl+Y" };
    case Command::SELECT_ALL:
        return { .label = "Select all", .shortcut = "Ctrl+A" };
    case Command::CLEAR_SELECTION:
        return { .label = "Clear selection", .shortcut = "Esc" };
    case Command::AUTO_ARRANGE:
        return { .label = "Arrange automatically", .shortcut = "Ctrl+L" };
    case Command::FIT_VIEW:
        return { .label = "Fit to view", .shortcut = "F" };
    case Command::RESET_ZOOM:
        return { .label = "Zoom 100 %", .shortcut = "Ctrl+0" };
    }
    std::unreachable();
}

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

/// The open document, its interaction and the commands on it.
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

    /// @brief Tells whether a command can run now.
    /// @param[in] command  the command.
    /// @return false e.g. for Undo without history or for anything while a drag is in progress.
    [[nodiscard]] bool canExecute(Command command) const noexcept
    {
        if (_interaction.active() || _pending.has_value())
        {
            return false;
        }
        switch (command) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
        {
        case Command::RELOAD:
            return !_document.sources().empty();
        case Command::SAVE:
            return _document.dirty();
        case Command::UNDO:
            return _document.canUndo();
        case Command::REDO:
            return _document.canRedo();
        case Command::SELECT_ALL:
        case Command::AUTO_ARRANGE:
        case Command::FIT_VIEW:
        case Command::RESET_ZOOM:
            return _document.hasFlow();
        case Command::CLEAR_SELECTION:
            return !_document.state().selection.empty();
        }
        std::unreachable();
    }

    /// @brief Runs a command.
    /// @param[in] command  the command.
    void execute(Command command) GFC_PRE(canExecute(command))
    {
        switch (command) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
        {
        case Command::RELOAD:
            reload();
            break;
        case Command::SAVE:
            save();
            break;
        case Command::UNDO:
            _document.undo();
            break;
        case Command::REDO:
            _document.redo();
            break;
        case Command::SELECT_ALL:
            selectAll();
            break;
        case Command::CLEAR_SELECTION:
            _document.state().selection.clear();
            break;
        case Command::AUTO_ARRANGE:
            _document.autoArrange();
            _fit_pending = true;
            break;
        case Command::FIT_VIEW:
            _fit_pending = true;
            break;
        case Command::RESET_ZOOM:
            resetZoom();
            break;
        }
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
            _document.state().selection = { std::string{ id } };
            _document.state().canvas.centerOn(scene.rect(*index).center(), _view_size);
        }
    }

    /// @brief Processes one frame of the editor view: refreshes the node views, runs the pointer
    /// interaction and records finished drags as undo steps.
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
        _overlay = {
            .hovered_node = result.hovered_node,
            .hovered_link = result.hovered_link,
            .hovered_pin = result.hovered_pin,
            .selection_box = _interaction.selectionBox(),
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
            fitView();
        }
    }

    /// @brief Shows all nodes.
    void fitView()
    {
        if (const auto area = bounds(_document.views(), _document.state().positions); area.has_value())
        {
            _document.state().canvas.fit(*area, _view_size, FIT_MARGIN);
        }
        _fit_pending = false;
    }

    /// @brief Zooms to 100 % around the centre of the view.
    void resetZoom()
    {
        Canvas & canvas = _document.state().canvas;
        // Zooming by the factor 1 / zoom ends at exactly zoom = 1.
        canvas.zoomAt(_view_size * 0.5F, 1.0F / canvas.zoom());
    }

    /// @brief Selects every node.
    void selectAll()
    {
        _document.state().selection = _document.flow().nodes | std::views::transform(&model::Node::id) | std::ranges::to<Selection>();
    }

    /// @brief Loads the same paths again, unless that would lose unsaved changes (see requestOpen).
    void reload()
    {
        const std::vector<std::filesystem::path> sources{ std::from_range, _document.sources() };
        requestOpen(sources);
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

    /// @brief Writes the active flow and reports the outcome.
    void save()
    {
        const auto written = _document.save(_formats);
        _notice = written.has_value()
                      ? Notice{ .severity = core::Severity::INFO, .text = std::format("Saved {}", _document.path().string()) }
                      : Notice{ .severity = core::Severity::ERROR, .text = core::format(written.error()) };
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

    data::FormatSet _formats;              ///< Supported file formats.
    NodeStyle _style;                      ///< Node sizes.
    Document _document;                    ///< The open document.
    Interaction _interaction;              ///< Pointer interaction.
    Overlay _overlay;                      ///< Pointer feedback of the last update.
    ui::Vec2 _view_size;                   ///< Size of the editor view in the last update.
    bool _fit_pending{};                   ///< Fit the view at the next update.
    std::optional<Notice> _notice;         ///< Last status message.
    std::optional<GuardedAction> _pending; ///< Action waiting for the answer about unsaved changes.
};

} // namespace gfc::editor
