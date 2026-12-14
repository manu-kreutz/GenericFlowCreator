// The editor's commands as data (ARC-007): one table of ids, labels, menus and default shortcuts with the
// session operation each runs. A front-end registers them in its ui::CommandRegistry next to its own
// commands; menus, context menus, the shortcut handler and the shortcut settings are generated from the
// registry, so a new command is one entry here and nothing else.
export module gfc.editor:commands;

import std;
import gfc.ui;
import :session;

export namespace gfc::editor {

/// Something that owns an editor session, e.g. the workbench of a front-end: `Session & session()` and
/// `const Session & session() const`.
/// @tparam T  the owner type.
template<typename T>
concept SessionOwner = requires(T & owner, const T & observed) {
    { owner.session() } -> std::same_as<Session &>;
    { observed.session() } -> std::same_as<const Session &>;
};

/// The stable ids of the editor's commands (used in settings, so they never change once released).
namespace command_id {
inline constexpr std::string_view RELOAD = "file.reload";                   ///< Load the files again.
inline constexpr std::string_view SAVE = "file.save";                       ///< Write the active flow.
inline constexpr std::string_view UNDO = "edit.undo";                       ///< Undo the last change.
inline constexpr std::string_view REDO = "edit.redo";                       ///< Redo the last undone change.
inline constexpr std::string_view SELECT_ALL = "edit.select_all";           ///< Select every node.
inline constexpr std::string_view CLEAR_SELECTION = "edit.clear_selection"; ///< Select nothing.
inline constexpr std::string_view DELETE_SELECTION = "edit.delete";         ///< Remove the selected nodes or link.
inline constexpr std::string_view AUTO_ARRANGE = "view.arrange";            ///< Arrange the nodes automatically.
inline constexpr std::string_view FIT_VIEW = "view.fit";                    ///< Show all nodes.
inline constexpr std::string_view RESET_ZOOM = "view.reset_zoom";           ///< Zoom to 100 %.
} // namespace command_id

/// A command action on the session of an owner: runs only while the session is idle and the condition
/// holds.
/// @tparam Enabled  `bool(const Session &)`: whether the operation can run.
/// @tparam Run      `void(Session &)`: the operation.
template<std::copy_constructible Enabled, std::copy_constructible Run>
struct SessionAction
{
    Enabled condition; ///< Whether the operation can run (besides the session being idle).
    Run operation;     ///< The operation.

    /// @brief Tells whether the operation can run.
    /// @tparam T  the owner type.
    /// @param[in] owner  the owner of the session.
    /// @return true if the session is idle and the condition holds.
    template<SessionOwner T>
    [[nodiscard]] bool enabled(const T & owner) const
    {
        const Session & session = owner.session();
        return session.idle() && std::invoke(condition, session);
    }

    /// @brief Runs the operation.
    /// @tparam T  the owner type.
    /// @param[in,out] owner  the owner of the session.
    template<SessionOwner T>
    void run(T & owner) const
    {
        std::invoke(operation, owner.session());
    }
};

/// @brief A shortcut with Ctrl.
/// @param[in] key  the key.
/// @return Ctrl + @p key.
[[nodiscard]] constexpr ui::Shortcut ctrl(ui::Key key) noexcept
{
    return { .key = key, .modifiers = { .ctrl = true, .shift = false, .alt = false } };
}

/// @brief A shortcut without modifiers.
/// @param[in] key  the key.
/// @return @p key alone.
[[nodiscard]] constexpr ui::Shortcut plain(ui::Key key) noexcept
{
    return { .key = key, .modifiers = {} };
}

/// The menus and sections of the editor's commands.
namespace menu {
inline constexpr std::string_view FILE = "File"; ///< File menu.
inline constexpr std::string_view EDIT = "Edit"; ///< Edit menu.
inline constexpr std::string_view VIEW = "View"; ///< View menu.
} // namespace menu

/// @brief Builds a command on the session of an owner.
/// @tparam T        the owner type.
/// @tparam Enabled  `bool(const Session &)`.
/// @tparam Run      `void(Session &)`.
/// @param[in] info       presentation.
/// @param[in] condition  whether it can run (besides the session being idle).
/// @param[in] operation  what it does.
/// @return the command.
template<SessionOwner T, std::copy_constructible Enabled, std::copy_constructible Run>
[[nodiscard]] ui::Command<T> sessionCommand(ui::CommandInfo info, Enabled condition, Run operation)
{
    SessionAction<Enabled, Run> action{ .condition = std::move(condition), .operation = std::move(operation) };
    return { std::move(info), std::move(action) };
}

/// @brief Describes a command.
/// @param[in] id        the stable id.
/// @param[in] label     the menu label.
/// @param[in] place     the menu and the section in it.
/// @param[in] shortcut  the default shortcut.
/// @return the presentation.
[[nodiscard]] ui::CommandInfo commandInfo(std::string_view id,
                                          std::string_view label,
                                          std::pair<std::string_view, std::string_view> place,
                                          std::optional<ui::Shortcut> shortcut)
{
    return {
        .id = ui::CommandId{ std::string{ id } },
        .label = std::string{ label },
        .menu = std::string{ place.first },
        .group = std::string{ place.second },
        .shortcut = shortcut,
    };
}

/// @brief The editor's file commands: Reload and Save.
/// @tparam T  the owner type.
/// @return the commands.
template<SessionOwner T>
[[nodiscard]] std::vector<ui::Command<T>> fileCommands()
{
    const auto has_sources = [](const Session & session)
    {
        return !session.document().sources().empty();
    };
    const auto dirty = [](const Session & session)
    {
        return session.document().dirty();
    };
    return {
        sessionCommand<T>(commandInfo(command_id::SAVE, "Save", { menu::FILE, "save" }, ctrl(ui::Key::S)), dirty, &Session::save),
        sessionCommand<T>(commandInfo(command_id::RELOAD, "Reload", { menu::FILE, "load" }, plain(ui::Key::F5)),
                          has_sources,
                          &Session::reload),
    };
}

/// @brief The editor's edit commands: Undo, Redo and the selection.
/// @tparam T  the owner type.
/// @return the commands.
template<SessionOwner T>
[[nodiscard]] std::vector<ui::Command<T>> editCommands()
{
    const auto can_undo = [](const Session & session)
    {
        return session.document().canUndo();
    };
    const auto can_redo = [](const Session & session)
    {
        return session.document().canRedo();
    };
    const auto has_flow = [](const Session & session)
    {
        return session.document().hasFlow();
    };
    const auto has_selection = [](const Session & session)
    {
        return session.document().state().hasSelection();
    };
    const auto delete_selection = [](Session & session)
    {
        session.deleteSelection();
    };
    constexpr ui::Key DELETE_KEY = ui::Key::DEL;
    return {
        sessionCommand<T>(commandInfo(command_id::UNDO, "Undo", { menu::EDIT, "history" }, ctrl(ui::Key::Z)), can_undo, &Session::undo),
        sessionCommand<T>(commandInfo(command_id::REDO, "Redo", { menu::EDIT, "history" }, ctrl(ui::Key::Y)), can_redo, &Session::redo),
        sessionCommand<T>(commandInfo(command_id::SELECT_ALL, "Select all", { menu::EDIT, "selection" }, ctrl(ui::Key::A)),
                          has_flow,
                          &Session::selectAll),
        sessionCommand<T>(commandInfo(command_id::CLEAR_SELECTION, "Clear selection", { menu::EDIT, "selection" }, plain(ui::Key::ESCAPE)),
                          has_selection,
                          &Session::clearSelection),
        sessionCommand<T>(commandInfo(command_id::DELETE_SELECTION, "Delete", { menu::EDIT, "selection" }, plain(DELETE_KEY)),
                          has_selection,
                          delete_selection),
    };
}

/// @brief The editor's view commands: arranging and zooming.
/// @tparam T  the owner type.
/// @return the commands.
template<SessionOwner T>
[[nodiscard]] std::vector<ui::Command<T>> viewCommands()
{
    const auto has_flow = [](const Session & session)
    {
        return session.document().hasFlow();
    };
    return {
        sessionCommand<T>(commandInfo(command_id::AUTO_ARRANGE, "Arrange automatically", { menu::VIEW, "arrange" }, ctrl(ui::Key::L)),
                          has_flow,
                          &Session::autoArrange),
        sessionCommand<T>(commandInfo(command_id::FIT_VIEW, "Fit to view", { menu::VIEW, "zoom" }, plain(ui::Key::F)),
                          has_flow,
                          &Session::fitView),
        sessionCommand<T>(commandInfo(command_id::RESET_ZOOM, "Zoom 100 %", { menu::VIEW, "zoom" }, ctrl(ui::Key::DIGIT_0)),
                          has_flow,
                          &Session::resetZoom),
    };
}

/// @brief Registers the editor's commands, in menu order.
/// @tparam T  the owner type.
/// @param[in,out] registry  the front-end's command registry.
/// @return nothing, or why a command could not be added (an id or a shortcut is taken already).
template<SessionOwner T>
std::expected<void, std::string> addEditorCommands(ui::CommandRegistry<T> & registry)
{
    std::vector<ui::Command<T>> all = fileCommands<T>();
    std::ranges::move(editCommands<T>(), std::back_inserter(all));
    std::ranges::move(viewCommands<T>(), std::back_inserter(all));
    for (ui::Command<T> & command : all)
    {
        if (auto added = registry.add(std::move(command)); !added.has_value())
        {
            return added;
        }
    }
    return {};
}

} // namespace gfc::editor
