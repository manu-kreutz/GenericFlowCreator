module;

#include "gfc/contracts.hpp"

// The workbench: what the front-end holds besides the drawing. It owns the editor session, the command
// registry (the editor's commands and the application's), the panels' visibility, the files offered in
// the recent list and the requests to the application (quit, theme, layout). It uses no GUI library, so
// everything the menus, shortcuts and panels do is tested without a window; the ImGui code only draws it
// and passes the user's choices in.
export module gfc.gui.app:workbench;

import std;
import gfc.data;
import gfc.editor;
import gfc.gui.settings;
import gfc.ui;

export namespace gfc::gui {

/// Where a panel goes in the default layout.
enum class DockSlot : std::uint8_t
{
    LEFT,         ///< Left column, upper part.
    LEFT_BOTTOM,  ///< Left column, lower part.
    CENTER,       ///< The middle (the editor view).
    RIGHT,        ///< Right column, upper part.
    RIGHT_BOTTOM, ///< Right column, lower part.
};

/// Number of dock slots.
inline constexpr std::size_t DOCK_SLOT_COUNT = 5;

/// Whether a panel is shown when the user has not chosen yet.
enum class PanelStart : std::uint8_t
{
    SHOWN,  ///< Shown.
    HIDDEN, ///< Hidden until chosen in the View menu.
    ALWAYS, ///< Always shown: it cannot be closed and has no View menu toggle (the editor view).
};

/// Whether a panel's content keeps the window padding.
enum class PanelPadding : std::uint8_t
{
    NORMAL, ///< With padding, scrolls with the wheel (lists, forms).
    NONE,   ///< Edge to edge, the wheel is the panel's own (the editor view).
};

/// How a panel is presented.
struct PanelInfo
{
    std::string id;                               ///< Stable id (settings, layout); never changes once released.
    std::string title;                            ///< Window title and View menu label.
    DockSlot slot{ DockSlot::LEFT };              ///< Place in the default layout.
    PanelStart start{ PanelStart::SHOWN };        ///< Visibility before the user chooses.
    PanelPadding padding{ PanelPadding::NORMAL }; ///< Padding of the content.
};

/// The file dialogs of the front-end.
enum class FileDialog : std::uint8_t
{
    OPEN,        ///< Open library and flow files; the dialog of GFC also takes a folder.
    OPEN_FOLDER, ///< Open a folder; the dialog of GFC also takes a file.
    SAVE_AS,     ///< Save the active flow to another file.
};

/// Close the application (all questions about unsaved changes are answered).
struct CloseApplication
{
    /// @brief All close requests are equal.
    /// @return true.
    [[nodiscard]] bool operator==(const CloseApplication &) const = default;
};

/// Switch to another colour theme.
struct ChangeTheme
{
    ui::ThemeKind theme{}; ///< The theme.

    /// @brief Compares the themes.
    /// @return true if both ask for the same theme.
    [[nodiscard]] bool operator==(const ChangeTheme &) const = default;
};

/// Arrange the panels as in the default layout.
struct ResetLayout
{
    /// @brief All reset requests are equal.
    /// @return true.
    [[nodiscard]] bool operator==(const ResetLayout &) const = default;
};

/// Something only the application (window, UI library) can do; the workbench collects these requests and
/// the front-end carries them out after the frame.
using AppRequest = std::variant<CloseApplication, ChangeTheme, ResetLayout>;

/// The stable ids of the application's own commands (the editor's are in editor::command_id).
namespace app_command_id {
inline constexpr std::string_view NEW_FLOW = "file.new";              ///< Start a new flow.
inline constexpr std::string_view OPEN = "file.open";                 ///< Open files.
inline constexpr std::string_view OPEN_FOLDER = "file.open_folder";   ///< Open a folder.
inline constexpr std::string_view SAVE_AS = "file.save_as";           ///< Save the active flow to another file.
inline constexpr std::string_view QUIT = "file.quit";                 ///< Quit (asks about unsaved changes).
inline constexpr std::string_view RENAME = "edit.rename";             ///< Change the name of the selected node.
inline constexpr std::string_view DARK_THEME = "view.dark_theme";     ///< Switch between dark and light.
inline constexpr std::string_view RESET_LAYOUT = "view.reset_layout"; ///< Default panel layout.
inline constexpr std::string_view PANEL_PREFIX = "view.panel.";       ///< Followed by the panel id: show or hide it.
} // namespace app_command_id

/// The front-end's state besides the drawing; see the module comment.
class Workbench
{
public:
    /// @brief Creates the workbench with the editor's and the application's commands, and applies the
    /// settings (theme, recent files, changed shortcuts; panels apply when they are added).
    /// @param[in] formats   the supported file formats.
    /// @param[in] settings  the user's settings.
    explicit Workbench(data::FormatSet formats, Settings settings = {}) :
        _session(std::move(formats)),
        _settings(std::move(settings))
    {
        addFileCommands();
        const auto added = editor::addEditorCommands(_commands);
        GFC_ASSERT(added.has_value()); // the ids and shortcuts of both tables differ
        addMoreFileCommands();
        addEditCommands();
        addViewCommands();
        applyShortcutSettings();
    }

    /// @brief The editor session.
    /// @return the session.
    [[nodiscard]] editor::Session & session() noexcept
    {
        return _session;
    }

    /// @brief The editor session.
    /// @return the session.
    [[nodiscard]] const editor::Session & session() const noexcept
    {
        return _session;
    }

    /// @brief All commands with their current shortcuts; menus and the shortcut handler read it.
    /// @return the registry.
    [[nodiscard]] const ui::CommandRegistry<Workbench> & commands() const noexcept
    {
        return _commands;
    }

    /// @brief Runs a command if it exists and is enabled.
    /// @param[in] id  the command id.
    /// @return true if it ran.
    bool run(std::string_view id)
    {
        const auto found = _commands.find(ui::CommandId{ std::string{ id } });
        if (!found.has_value())
        {
            return false;
        }
        // A copy: running may change the registry.
        const ui::Command<Workbench> command = *found; // NOLINT(performance-unnecessary-copy-initialization)
        return run(command);
    }

    /// @brief Runs a command if it is enabled: a registered one, or one built for a context menu. Menus
    /// and the shortcut handler run every command through here.
    /// @param[in] command  the command.
    /// @return true if it ran.
    bool run(const ui::Command<Workbench> & command)
    {
        if (!command.enabled(*this))
        {
            return false;
        }
        command.run(*this);
        return true;
    }

    // --- Files ------------------------------------------------------------------------------------

    /// @brief Opens files and folders (asks first if that would lose unsaved changes) and records them as
    /// recently opened.
    /// @param[in] paths  the files and folders (untrusted, GUI-006).
    void open(std::span<const std::filesystem::path> paths)
    {
        for (const std::filesystem::path & path : paths | std::views::reverse)
        {
            _settings.recent = withRecent(std::move(_settings.recent), path);
        }
        _session.requestOpen(paths);
    }

    /// @brief The recently opened files and folders.
    /// @return the paths, most recent first.
    [[nodiscard]] std::span<const std::filesystem::path> recent() const noexcept
    {
        return _settings.recent;
    }

    /// @brief Asks the front-end to show a file dialog.
    /// @param[in] dialog  the dialog.
    void showDialog(FileDialog dialog) noexcept
    {
        _dialog = dialog;
    }

    /// @brief The file dialog to show, if one was asked for since the last call (also Save for a flow
    /// without a file).
    /// @return the dialog, once per request.
    [[nodiscard]] std::optional<FileDialog> takeDialog()
    {
        if (_session.takeSaveAsRequest())
        {
            _dialog = FileDialog::SAVE_AS;
        }
        return std::exchange(_dialog, std::nullopt);
    }

    // --- Renaming ---------------------------------------------------------------------------------

    /// @brief Tells whether there is one node to rename.
    /// @return true if exactly one node is selected.
    [[nodiscard]] bool canRename() const noexcept
    {
        const editor::Document & document = _session.document();
        return document.hasFlow() && document.state().selection.size() == 1;
    }

    /// @brief Asks the front-end to show the name field of the selected node and to put the cursor there.
    void startRenaming() noexcept
    {
        _renaming = true;
    }

    /// @brief Tells whether the name field is still to be shown.
    /// @return true from startRenaming() to takeRenaming().
    [[nodiscard]] bool renaming() const noexcept
    {
        return _renaming;
    }

    /// @brief Takes the request to put the cursor into the name field.
    /// @return true once per request.
    [[nodiscard]] bool takeRenaming() noexcept
    {
        return std::exchange(_renaming, false);
    }

    // --- Application requests ---------------------------------------------------------------------

    /// @brief Quits, or asks first if that would lose unsaved changes.
    void quit()
    {
        if (_session.requestQuit())
        {
            _requests.emplace_back(CloseApplication{});
        }
    }

    /// @brief Answers the question about unsaved changes (see editor::Session::answer).
    /// @param[in] answer  the user's answer.
    /// @pre a question waits.
    void answer(editor::Answer answer) GFC_PRE(session().pending().has_value())
    {
        if (_session.answer(answer))
        {
            _requests.emplace_back(CloseApplication{});
        }
    }

    /// @brief The colour theme.
    /// @return the theme.
    [[nodiscard]] ui::ThemeKind theme() const noexcept
    {
        return _settings.theme;
    }

    /// @brief Switches the colour theme.
    /// @param[in] theme  the theme.
    void setTheme(ui::ThemeKind theme)
    {
        _settings.theme = theme;
        _requests.emplace_back(ChangeTheme{ .theme = theme });
    }

    /// @brief Asks for the default panel layout and shows every panel that starts shown.
    void resetLayout()
    {
        for (const PanelInfo & panel : _panels)
        {
            _settings.panels.insert_or_assign(panel.id, panel.start != PanelStart::HIDDEN);
        }
        _requests.emplace_back(ResetLayout{});
    }

    /// @brief The requests to the application since the last call.
    /// @return the requests, in order.
    [[nodiscard]] std::vector<AppRequest> takeRequests()
    {
        return std::exchange(_requests, {});
    }

    // --- Panels -----------------------------------------------------------------------------------

    /// @brief Adds a panel: its visibility (from the settings, else its start) and a View menu command
    /// that shows and hides it. A panel that is always shown is shown whatever the settings say (older
    /// settings may have hidden it) and gets no command.
    /// @param[in] panel  the panel's presentation.
    /// @pre no panel with the same id exists.
    void addPanel(const PanelInfo & panel) GFC_PRE(!std::ranges::contains(panels(), panel.id, &PanelInfo::id))
    {
        _panels.push_back(panel);
        if (panel.start == PanelStart::ALWAYS)
        {
            _settings.panels.insert_or_assign(panel.id, true);
            return;
        }
        if (!_settings.panels.contains(panel.id))
        {
            _settings.panels.insert_or_assign(panel.id, panel.start == PanelStart::SHOWN);
        }
        const auto added = _commands.add(panelCommand(panel));
        GFC_ASSERT(added.has_value()); // the id is new and the command has no default shortcut
        applyShortcutSetting(panelCommandId(panel.id));
    }

    /// @brief The panels, in the order they were added.
    /// @return their presentation.
    [[nodiscard]] std::span<const PanelInfo> panels() const noexcept
    {
        return _panels;
    }

    /// @brief Tells whether a panel is shown.
    /// @param[in] id  the panel id.
    /// @return true if it is shown; false for unknown panels.
    [[nodiscard]] bool panelVisible(std::string_view id) const
    {
        const auto found = _settings.panels.find(id);
        return found != _settings.panels.end() && found->second;
    }

    /// @brief Shows or hides a panel.
    /// @param[in] id       the panel id.
    /// @param[in] visible  whether it is shown.
    void setPanelVisible(std::string_view id, bool visible)
    {
        const auto always = [id](const PanelInfo & panel)
        {
            return panel.id == id && panel.start == PanelStart::ALWAYS;
        };
        if (std::ranges::any_of(_panels, always))
        {
            return; // an always shown panel stays shown
        }
        _settings.panels.insert_or_assign(std::string{ id }, visible);
    }

    // --- Shortcuts --------------------------------------------------------------------------------

    /// @brief Starts waiting for the keys of a new shortcut for a command; the shortcut handler pauses.
    /// @param[in] id  the command id.
    void startCapture(ui::CommandId id)
    {
        _capturing = std::move(id);
        _capture_error.clear();
    }

    /// @brief Stops waiting for keys.
    void cancelCapture() noexcept
    {
        _capturing.reset();
    }

    /// @brief The command waiting for the keys of a new shortcut.
    /// @return its id, or std::nullopt.
    [[nodiscard]] const std::optional<ui::CommandId> & capturing() const noexcept
    {
        return _capturing;
    }

    /// @brief Takes the keys the user pressed as the new shortcut of the command waiting for one. Esc
    /// without modifiers cancels; a shortcut that is taken leaves the command unchanged (captureError()
    /// tells why).
    /// @param[in] pressed  the pressed shortcut.
    /// @pre a command waits for a new shortcut.
    void recordCapture(ui::Shortcut pressed) GFC_PRE(capturing().has_value())
    {
        const ui::Shortcut escape{ .key = ui::Key::ESCAPE, .modifiers = {} };
        if (pressed == escape)
        {
            cancelCapture();
            return;
        }
        const ui::CommandId id = *_capturing;
        const auto bound = bindShortcut(id, pressed);
        _capture_error = bound.has_value() ? std::string{} : bound.error();
    }

    /// @brief Why the last recorded shortcut was refused.
    /// @return the reason; empty if it was accepted.
    [[nodiscard]] const std::string & captureError() const noexcept
    {
        return _capture_error;
    }

    /// @brief Changes the shortcut of a command and records it in the settings; stops waiting for keys.
    /// @param[in] id        the command id.
    /// @param[in] shortcut  the shortcut, or std::nullopt for none.
    /// @return nothing, or why the shortcut cannot be used (it is taken; nothing changes then).
    std::expected<void, std::string> bindShortcut(const ui::CommandId & id, std::optional<ui::Shortcut> shortcut)
    {
        _capturing.reset();
        auto bound = _commands.bind(id, shortcut);
        if (bound.has_value())
        {
            recordShortcut(id);
        }
        return bound;
    }

    /// @brief Gives every command its default shortcut again.
    void resetShortcuts()
    {
        _commands.resetShortcuts();
        _settings.shortcuts.clear();
        _capture_error.clear();
    }

    // --- Settings ---------------------------------------------------------------------------------

    /// @brief The settings as they are now, to be stored.
    /// @return theme, recent files, panel visibility and changed shortcuts.
    [[nodiscard]] const Settings & settings() const noexcept
    {
        return _settings;
    }

    /// @brief Changed shortcuts from the settings that could not be applied (unknown command, taken
    /// shortcut), for the log.
    /// @return one line per entry.
    [[nodiscard]] std::span<const std::string> settingsWarnings() const noexcept
    {
        return _warnings;
    }

private:
    /// A command action on the workbench: enabled while the session is idle and the condition holds.
    /// @tparam Enabled  `bool(const Workbench &)`.
    /// @tparam Run      `void(Workbench &)`.
    template<std::copy_constructible Enabled, std::copy_constructible Run>
    struct Action
    {
        Enabled condition; ///< Whether it can run (besides the session being idle).
        Run operation;     ///< What it does.

        /// @brief Tells whether the action can run.
        /// @param[in] bench  the workbench.
        /// @return true if the session is idle and the condition holds.
        [[nodiscard]] bool enabled(const Workbench & bench) const
        {
            return bench.session().idle() && std::invoke(condition, bench);
        }

        /// @brief Runs the action.
        /// @param[in,out] bench  the workbench.
        void run(Workbench & bench) const
        {
            std::invoke(operation, bench);
        }
    };

    /// An action that is a toggle: shows a check mark.
    /// @tparam Checked  `bool(const Workbench &)`.
    /// @tparam Run      `void(Workbench &)`.
    template<std::copy_constructible Checked, std::copy_constructible Run>
    struct Toggle
    {
        Checked state; ///< Whether the toggle is on.
        Run operation; ///< What it does.

        /// @brief Toggles are always enabled while the session is idle.
        /// @param[in] bench  the workbench.
        /// @return true while idle.
        [[nodiscard]] bool enabled(const Workbench & bench) const
        {
            return bench.session().idle();
        }

        /// @brief Tells whether the toggle is on.
        /// @param[in] bench  the workbench.
        /// @return the state.
        [[nodiscard]] bool checked(const Workbench & bench) const
        {
            return std::invoke(state, bench);
        }

        /// @brief Runs the toggle.
        /// @param[in,out] bench  the workbench.
        void run(Workbench & bench) const
        {
            std::invoke(operation, bench);
        }
    };

    /// @brief Builds an action.
    /// @tparam Enabled  `bool(const Workbench &)`.
    /// @tparam Run      `void(Workbench &)`.
    /// @param[in] condition  whether it can run (besides the session being idle).
    /// @param[in] operation  what it does.
    /// @return the action.
    template<std::copy_constructible Enabled, std::copy_constructible Run>
    [[nodiscard]] static Action<Enabled, Run> action(Enabled condition, Run operation)
    {
        return { .condition = std::move(condition), .operation = std::move(operation) };
    }

    /// @brief Builds a toggle.
    /// @tparam Checked  `bool(const Workbench &)`.
    /// @tparam Run      `void(Workbench &)`.
    /// @param[in] state      whether it is on.
    /// @param[in] operation  what it does.
    /// @return the toggle.
    template<std::copy_constructible Checked, std::copy_constructible Run>
    [[nodiscard]] static Toggle<Checked, Run> toggle(Checked state, Run operation)
    {
        return { .state = std::move(state), .operation = std::move(operation) };
    }

    /// @brief Adds a command that the code guarantees to be new (an id or shortcut clash is a bug).
    /// @param[in] command  the command.
    void addNew(ui::Command<Workbench> command)
    {
        const auto added = _commands.add(std::move(command));
        GFC_ASSERT(added.has_value());
    }

    /// @brief Adds New and Open, which come first in the File menu.
    void addFileCommands()
    {
        const auto always = [](const Workbench &)
        {
            return true;
        };
        const auto has_libraries = [](const Workbench & bench)
        {
            return !bench.session().document().workspace().catalog.libraries.empty();
        };
        const auto new_flow = [](Workbench & bench)
        {
            bench.session().newFlow();
        };
        const auto open = [](Workbench & bench)
        {
            bench.showDialog(FileDialog::OPEN);
        };
        const auto open_folder = [](Workbench & bench)
        {
            bench.showDialog(FileDialog::OPEN_FOLDER);
        };
        const ui::Shortcut open_folder_keys{ .key = ui::Key::O, .modifiers = { .ctrl = true, .shift = true, .alt = false } };
        using editor::commandInfo;
        using editor::ctrl;
        addNew({ commandInfo(app_command_id::NEW_FLOW, "New flow", { editor::menu::FILE, "load" }, ctrl(ui::Key::N)),
                 action(has_libraries, new_flow) });
        addNew({ commandInfo(app_command_id::OPEN, "Open...", { editor::menu::FILE, "load" }, ctrl(ui::Key::O)), action(always, open) });
        addNew({ commandInfo(app_command_id::OPEN_FOLDER, "Open folder...", { editor::menu::FILE, "load" }, open_folder_keys),
                 action(always, open_folder) });
    }

    /// @brief Adds Save As and Quit, after the editor's Save and Reload.
    void addMoreFileCommands()
    {
        const auto has_flow = [](const Workbench & bench)
        {
            return bench.session().document().hasFlow();
        };
        const auto save_as = [](Workbench & bench)
        {
            bench.showDialog(FileDialog::SAVE_AS);
        };
        const auto quit = [](Workbench & bench)
        {
            bench.quit();
        };
        const auto always = [](const Workbench &)
        {
            return true;
        };
        const ui::Shortcut save_as_keys{ .key = ui::Key::S, .modifiers = { .ctrl = true, .shift = true, .alt = false } };
        using editor::commandInfo;
        addNew({ commandInfo(app_command_id::SAVE_AS, "Save as...", { editor::menu::FILE, "save" }, save_as_keys),
                 action(has_flow, save_as) });
        addNew(
            { commandInfo(app_command_id::QUIT, "Quit", { editor::menu::FILE, "quit" }, editor::ctrl(ui::Key::Q)), action(always, quit) });
    }

    /// @brief Adds Rename to the Edit menu, for exactly one selected node.
    void addEditCommands()
    {
        const auto rename = [](Workbench & bench)
        {
            bench.startRenaming();
        };
        addNew({ editor::commandInfo(app_command_id::RENAME, "Rename", { editor::menu::EDIT, "selection" }, editor::plain(ui::Key::F2)),
                 action(&Workbench::canRename, rename) });
    }

    /// @brief Adds the theme toggle and the layout reset to the View menu.
    void addViewCommands()
    {
        const auto dark = [](const Workbench & bench)
        {
            return bench.theme() == ui::ThemeKind::DARK;
        };
        const auto toggle_theme = [](Workbench & bench)
        {
            const bool is_dark = bench.theme() == ui::ThemeKind::DARK;
            bench.setTheme(is_dark ? ui::ThemeKind::LIGHT : ui::ThemeKind::DARK);
        };
        const auto always = [](const Workbench &)
        {
            return true;
        };
        const auto reset = [](Workbench & bench)
        {
            bench.resetLayout();
        };
        using editor::commandInfo;
        addNew({ commandInfo(app_command_id::DARK_THEME, "Dark theme", { editor::menu::VIEW, "look" }, std::nullopt),
                 toggle(dark, toggle_theme) });
        addNew({ commandInfo(app_command_id::RESET_LAYOUT, "Reset layout", { editor::menu::VIEW, "panels" }, std::nullopt),
                 action(always, reset) });
    }

    /// @brief The id of the command that shows and hides a panel.
    /// @param[in] panel_id  the panel id.
    /// @return e.g. "view.panel.problems".
    [[nodiscard]] static ui::CommandId panelCommandId(std::string_view panel_id)
    {
        return ui::CommandId{ std::format("{}{}", app_command_id::PANEL_PREFIX, panel_id) };
    }

    /// @brief The command that shows and hides a panel.
    /// @param[in] panel  the panel.
    /// @return the toggle in the View menu.
    [[nodiscard]] static ui::Command<Workbench> panelCommand(const PanelInfo & panel)
    {
        const auto visible = [id = panel.id](const Workbench & bench)
        {
            return bench.panelVisible(id);
        };
        const auto show_or_hide = [id = panel.id](Workbench & bench)
        {
            bench.setPanelVisible(id, !bench.panelVisible(id));
        };
        ui::CommandInfo info{
            .id = panelCommandId(panel.id),
            .label = panel.title,
            .menu = std::string{ editor::menu::VIEW },
            .group = "panels",
            .shortcut = std::nullopt,
        };
        return { std::move(info), toggle(visible, show_or_hide) };
    }

    /// @brief Applies the changed shortcuts of the settings to the registered commands. Entries for
    /// commands added later (panels) wait until they are added.
    void applyShortcutSettings()
    {
        for (const ui::Command<Workbench> & command : _commands.commands())
        {
            applyShortcutSetting(command.info().id);
        }
    }

    /// @brief Applies the changed shortcut of one command from the settings, if there is one; a shortcut
    /// that is taken is dropped with a warning.
    /// @param[in] id  the command id.
    void applyShortcutSetting(const ui::CommandId & id)
    {
        const auto setting = _settings.shortcuts.find(id.get());
        if (setting == _settings.shortcuts.end())
        {
            return;
        }
        if (auto bound = _commands.bind(id, setting->second); !bound.has_value())
        {
            _warnings.push_back(std::format("shortcut of {}: {}", id.get(), bound.error()));
            _settings.shortcuts.erase(setting);
        }
    }

    /// @brief Records the shortcut of a command in the settings: changed shortcuts are stored, default ones
    /// are not.
    /// @param[in] id  the command id.
    void recordShortcut(const ui::CommandId & id)
    {
        const auto command = _commands.find(id);
        GFC_ASSERT(command.has_value()); // bound before, so it exists
        const std::optional<ui::Shortcut> current = _commands.shortcut(id);
        if (current == command->info().shortcut)
        {
            _settings.shortcuts.erase(id.get());
            return;
        }
        _settings.shortcuts.insert_or_assign(id.get(), current);
    }

    editor::Session _session;                 ///< The open documents and their interaction.
    ui::CommandRegistry<Workbench> _commands; ///< All commands.
    Settings _settings;                       ///< Theme, recent files, panels, changed shortcuts.
    std::vector<PanelInfo> _panels;           ///< The panels, in the order they were added.
    std::optional<FileDialog> _dialog;        ///< The file dialog to show.
    bool _renaming{ false };                  ///< Whether the name field is to be shown and entered.
    std::vector<AppRequest> _requests;        ///< Requests to the application.
    std::optional<ui::CommandId> _capturing;  ///< The command waiting for a new shortcut.
    std::string _capture_error;               ///< Why the last recorded shortcut was refused.
    std::vector<std::string> _warnings;       ///< Settings that could not be applied.
};

} // namespace gfc::gui
