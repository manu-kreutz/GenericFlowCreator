module;

#include <imgui.h>

// The GUI application (GUI-003): the editor layer shows the node editor of gfc.editor with Dear ImGui. It
// is a thin composition: the workbench holds the state and the commands, the panels are plug-ins in a
// dockspace (GUI-002), menus and shortcuts come from the command registry, and the user's settings are
// read at the start and written at the end.
export module gfc.gui.app;

import std;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.gui.settings;
import gfc.ui;
import gfc.ui.imgui;

export import :autosave;
export import :canvas_view;
export import :dock;
export import :error_dialog;
export import :file_browser;
export import :file_dialogs;
export import :frame_limit;
export import :keys;
export import :menus;
export import :panel;
export import :panels;
export import :path_dialog;
export import :replace_dialog;
export import :restore_dialog;
export import :shortcuts_panel;
export import :start_options;
export import :system_dialog;
export import :title_bar;
export import :unsaved_dialog;
export import :widgets;
export import :workbench;

export namespace gfc::gui {

/// @brief The file extensions of the supported formats, for the file dialogs.
/// @param[in] formats  the formats.
/// @return every extension with the dot, e.g. {".json"}.
[[nodiscard]] std::vector<std::string> extensionsOf(const data::FormatSet & formats)
{
    return formats.formats() | std::views::transform(&data::Format::extensions) | std::views::join | std::ranges::to<std::vector>();
}

/// Where the user's settings and unsaved changes come from and go to.
struct SettingsStore
{
    Settings settings;                             ///< The settings read at the start.
    std::optional<std::filesystem::path> file;     ///< Where they are written at the end; nullopt: nowhere.
    std::optional<std::filesystem::path> recovery; ///< Folder for unsaved changes (GUI-010); nullopt: they are not stored.
};

/// The areas of the work area below the menu bar.
struct WorkAreaLayout
{
    ui::Rect dock;       ///< The dockspace with the panels.
    ui::Rect status_bar; ///< The status bar at the bottom.
};

/// @brief Splits the work area into the dockspace and the status bar.
/// @param[in] work           the area below the menu bar.
/// @param[in] status_height  the height of the status bar; cut down to the work area.
/// @return the areas; they cover @p work without overlapping.
[[nodiscard]] WorkAreaLayout splitWorkArea(const ui::Rect & work, float status_height)
{
    const float height = std::clamp(status_height, 0.0F, work.height());
    const float status_top = work.max.y - height;
    return {
        .dock = ui::Rect::fromCorners(work.min, { .x = work.max.x, .y = status_top }),
        .status_bar = ui::Rect::fromCorners({ .x = work.min.x, .y = status_top }, work.max),
    };
}

/// The node editor as a layer of gfc::ui::Application.
class EditorLayer
{
public:
    /// @brief Creates the layer with the standard panels.
    /// @param[in] formats         the supported file formats.
    /// @param[in] paths           files and folders to open when the layer is attached (untrusted).
    /// @param[in] caption_height  the height of a custom title bar in pixels.
    /// @param[in] store           the user's settings and where to write them.
    EditorLayer(data::FormatSet formats, std::vector<std::filesystem::path> paths, float caption_height, SettingsStore store = {}) :
        _formats(formats),
        _bench(std::move(formats), std::move(store.settings)),
        _settings_file(std::move(store.file)),
        _recovery_folder(std::move(store.recovery)),
        _initial_paths(std::move(paths)),
        _caption_height(caption_height)
    {
        addPanel(AnyPanel{ CanvasPanel{} });
        addPanel(AnyPanel{ FlowsPanel{} });
        addPanel(AnyPanel{ ProblemsPanel{} });
        addPanel(AnyPanel{ LibraryPanel{} });
        addPanel(AnyPanel{ InspectorPanel{} });
        addPanel(AnyPanel{ ShortcutsPanel{} });
    }

    /// @brief The layer's name.
    /// @return "editor".
    [[nodiscard]] static std::string_view name() noexcept
    {
        return "editor";
    }

    /// @brief The editor session, e.g. for tests.
    /// @return the open documents and their interaction.
    [[nodiscard]] const editor::Session & session() const noexcept
    {
        return _bench.session();
    }

    /// @brief The workbench, e.g. for tests.
    /// @return the state and commands of the front-end.
    [[nodiscard]] Workbench & workbench() noexcept
    {
        return _bench;
    }

    /// @brief Adds a panel: a dockable window with a View menu toggle and a place in the default layout.
    /// @param[in] panel  the panel.
    /// @pre no panel with the same id exists.
    void addPanel(AnyPanel panel)
    {
        _bench.addPanel(panel.info());
        _panels.push_back(std::move(panel));
    }

    /// @brief Uses the file dialog of the system instead of the one that GFC draws.
    /// @param[in] show  shows the dialog; empty: the system has none that GFC can use.
    void useSystemDialog(ShowFileDialog show)
    {
        _file_dialogs.useSystem(std::move(show));
    }

    /// @brief Applies the theme of the settings, opens the paths given at construction and looks for unsaved
    /// changes that a crash left behind.
    /// @param[in,out] context  the application services.
    void onAttach(ui::AppContext & context)
    {
        context.setTheme(_bench.theme());
        for (const std::string & warning : _bench.settingsWarnings())
        {
            log::warn("settings: {}", warning);
        }
        if (!_initial_paths.empty())
        {
            _bench.open(_initial_paths);
        }
        startAutosave();
    }

    /// @brief Writes the settings, if they have a file. Unsaved changes stay stored unless the user quit.
    void onDetach()
    {
        _autosave.end(_bench.session(), _ending);
        if (!_settings_file.has_value())
        {
            return;
        }
        if (const auto saved = saveSettings(*_settings_file, _formats, _bench.settings()); !saved.has_value())
        {
            log::warn("settings not saved: {}", saved.error());
        }
    }

    /// @brief Stores the unsaved changes at once (GUI-010), because the application may end soon.
    /// @return what became of them.
    [[nodiscard]] StoreResult storeChanges()
    {
        return _autosave.storeNow(_bench.session());
    }

    /// @brief Opens dropped files and folders, and keeps the window open while closing would lose unsaved
    /// changes (the user is asked first). While a file dialog of the system is open, both are ignored: its answer
    /// is meant for the document it was opened for. When the graphics device is lost, the unsaved changes are stored
    /// before anything is done about it; once it is replaced, a notice explains the interruption (GUI-013).
    /// @param[in]     event    the event.
    /// @param[in,out] context  the application services (unused).
    /// @return true for dropped files and for a close request that is ignored or waits for the user's answer.
    bool onEvent(const ui::Event & event, [[maybe_unused]] ui::AppContext & context)
    {
        const bool closing = std::holds_alternative<ui::WindowCloseRequested>(event);
        const auto * dropped = std::get_if<ui::FilesDropped>(&event);
        if (_file_dialogs.waiting() && (closing || dropped != nullptr))
        {
            return true;
        }
        if (std::holds_alternative<ui::GraphicsLost>(event))
        {
            static_cast<void>(storeChanges());
        }
        if (std::holds_alternative<ui::GraphicsRestored>(event))
        {
            _bench.session().notify({
                .severity = core::Severity::INFO,
                .text = "The graphics driver was restarted. Your work is unchanged.",
            });
        }
        if (closing)
        {
            const bool may_quit = _bench.session().requestQuit();
            _ending = may_quit ? Ending::CONFIRMED : Ending::UNEXPECTED;
            return !may_quit; // handled (the window stays open) while the user is asked
        }
        if (dropped == nullptr)
        {
            return false;
        }
        _bench.open(dropped->paths);
        return true;
    }

    /// @brief Draws the editor for one frame and carries out the workbench's requests.
    /// @param[in,out] context  the application services.
    void onUi(ui::AppContext & context)
    {
        if (!recordShortcut(_bench))
        {
            runShortcuts(_bench);
        }
        titleBar(_bench, context, _caption_height);
        updateTitle(context.window());
        const ui::Palette & colors = ui::palette(context.theme());
        const WorkAreaLayout layout = splitWorkArea(workArea(), ImGui::GetFrameHeightWithSpacing());
        _dock.draw(layout.dock, _bench.panels());
        showNameField();
        drawPanels(colors);
        statusBar(_bench.session(), layout.status_bar, context, colors);
        if (const std::optional<FileDialog> dialog = _bench.takeDialog(); dialog.has_value())
        {
            _file_dialogs.show(*dialog, _bench.session());
        }
        if (const ui::FrameWait wait = _file_dialogs.draw(_bench); wait.has_value())
        {
            context.requestRedrawIn(*wait);
        }
        replaceDialog(_bench.session());
        unsavedDialog(_bench);
        restoreDialog(_autosave, _bench.session());
        if (const ui::FrameWait wait = _autosave.update(_bench.session(), ui::FrameClock::now()); wait.has_value())
        {
            context.requestRedrawIn(*wait);
        }
        carryOut(_bench.takeRequests(), context);
    }

private:
    /// @brief The area below the menu bar.
    /// @return the work area of the main viewport in screen coordinates.
    [[nodiscard]] static ui::Rect workArea()
    {
        const ImGuiViewport & viewport = *ImGui::GetMainViewport();
        return ui::Rect::fromSize(ui::imgui::fromImVec(viewport.WorkPos), ui::imgui::fromImVec(viewport.WorkSize));
    }

    /// @brief Claims a recovery file and reads what a crash left behind. Without one the editor works, but
    /// unsaved changes do not survive a crash, which the log tells.
    void startAutosave()
    {
        if (!_recovery_folder.has_value())
        {
            return;
        }
        auto file = RecoveryFile::claim(*_recovery_folder, _formats);
        if (!file.has_value())
        {
            log::warn("recovery: no file can be used in {}; unsaved changes will not survive a crash", _recovery_folder->string());
        }
        _autosave = Autosave{ std::move(file) };
    }

    /// @brief Asks the window for the current title if it changed.
    /// @param[in,out] window  the application window.
    void updateTitle(ui::Window & window)
    {
        std::string title = windowTitle(_bench.session());
        if (title != _shown_title)
        {
            window.setTitle(title);
            _shown_title = std::move(title);
        }
    }

    /// @brief Brings the inspector to the front while the cursor is to be put into its name field. A request
    /// that outlives its selection is dropped.
    void showNameField()
    {
        if (!_bench.renaming())
        {
            return;
        }
        if (!_bench.canRename())
        {
            static_cast<void>(_bench.takeRenaming());
            return;
        }
        showInspector(_bench);
    }

    /// @brief Draws every visible panel in its window; closing a window hides the panel.
    /// @param[in] colors  the colours.
    void drawPanels(const ui::Palette & colors)
    {
        for (AnyPanel & panel : _panels)
        {
            const PanelInfo info = panel.info();
            if (!_bench.panelVisible(info.id))
            {
                continue;
            }
            bool open = true;
            const bool edge_to_edge = info.padding == PanelPadding::NONE;
            // An edge-to-edge panel has no padding and keeps the wheel (the editor view zooms with it).
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, edge_to_edge ? ImVec2{ 0.0F, 0.0F } : ImGui::GetStyle().WindowPadding);
            const ImGuiWindowFlags flags =
                edge_to_edge ? ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar : ImGuiWindowFlags_None;
            const bool closable = info.start != PanelStart::ALWAYS; // an always shown panel gets no close button
            const bool visible = ImGui::Begin(windowName(info).c_str(), closable ? &open : nullptr, flags);
            ImGui::PopStyleVar();
            if (visible)
            {
                panel.draw(_bench, colors);
            }
            ImGui::End();
            if (!open)
            {
                _bench.setPanelVisible(info.id, false);
            }
        }
    }

    /// @brief Carries out what the workbench asked the application for.
    /// @param[in]     requests  the requests, in order.
    /// @param[in,out] context   the application services.
    void carryOut(const std::vector<AppRequest> & requests, ui::AppContext & context)
    {
        for (const AppRequest & request : requests)
        {
            if (std::holds_alternative<CloseApplication>(request))
            {
                _ending = Ending::CONFIRMED;
                context.requestClose();
            }
            else if (const auto * theme = std::get_if<ChangeTheme>(&request))
            {
                context.setTheme(theme->theme);
            }
            else if (std::holds_alternative<ResetLayout>(request))
            {
                _dock.resetLayout();
            }
        }
    }

    data::FormatSet _formats;                              ///< File formats (for the settings file).
    Workbench _bench;                                      ///< State and commands of the front-end.
    std::optional<std::filesystem::path> _settings_file;   ///< Where the settings are written.
    std::optional<std::filesystem::path> _recovery_folder; ///< Where unsaved changes are stored.
    Autosave _autosave;                                    ///< Stores unsaved changes and offers lost ones.
    Ending _ending{ Ending::UNEXPECTED };                  ///< Whether the user quit.
    std::vector<AnyPanel> _panels;                         ///< The panels, in the order they were added.
    std::vector<std::filesystem::path> _initial_paths;     ///< Opened when the layer is attached.
    float _caption_height;                                 ///< Height of a custom title bar.
    std::string _shown_title;                              ///< The title last sent to the window.
    Dockspace _dock;                                       ///< The dockspace.
    FileDialogs _file_dialogs{ extensionsOf(_formats) };   ///< The Open and Save as dialogs.
};

} // namespace gfc::gui
