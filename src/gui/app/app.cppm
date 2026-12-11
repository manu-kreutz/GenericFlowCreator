module;

#include <imgui.h>

// The GUI application (GUI-003): the editor layer, which shows the node editor of gfc.editor with Dear
// ImGui: menu and title bar, sidebar, editor view and status bar.
export module gfc.gui.app;

import std;
import gfc.data;
import gfc.editor;
import gfc.ui;
import gfc.ui.imgui;

export import :canvas_view;
export import :commands;
export import :open_dialog;
export import :panels;
export import :title_bar;
export import :unsaved_dialog;

export namespace gfc::gui {

/// The node editor as a layer of gfc::ui::Application.
class EditorLayer
{
public:
    static constexpr float SIDEBAR_WIDTH_IN_EMS = 18.0F; ///< Width of the sidebar in font sizes.

    /// @brief Creates the layer.
    /// @param[in] formats         the supported file formats.
    /// @param[in] paths           files and folders to open when the layer is attached (untrusted).
    /// @param[in] caption_height  the height of a custom title bar in pixels.
    EditorLayer(data::FormatSet formats, std::vector<std::filesystem::path> paths, float caption_height) :
        _session(std::move(formats)),
        _initial_paths(std::move(paths)),
        _caption_height(caption_height)
    {}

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
        return _session;
    }

    /// @brief Opens the paths given at construction.
    /// @param[in,out] context  the application services (unused).
    void onAttach([[maybe_unused]] ui::AppContext & context)
    {
        if (!_initial_paths.empty())
        {
            _session.open(_initial_paths);
        }
    }

    /// @brief Opens dropped files and folders, and keeps the window open while closing would lose unsaved
    /// changes (the user is asked first).
    /// @param[in]     event    the event.
    /// @param[in,out] context  the application services (unused).
    /// @return true for dropped files and for a close request that waits for the user's answer.
    bool onEvent(const ui::Event & event, [[maybe_unused]] ui::AppContext & context)
    {
        if (std::holds_alternative<ui::WindowCloseRequested>(event))
        {
            return !_session.requestQuit(); // handled (the window stays open) while the user is asked
        }
        const auto * dropped = std::get_if<ui::FilesDropped>(&event);
        if (dropped == nullptr)
        {
            return false;
        }
        _session.requestOpen(dropped->paths);
        return true;
    }

    /// @brief Draws the editor for one frame.
    /// @param[in,out] context  the application services.
    void onUi(ui::AppContext & context)
    {
        runShortcuts(_session);
        if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyChordPressed(QUIT_CHORD))
        {
            quit(_session, context);
        }
        if (titleBar(_session, context, _caption_height) == TitleBarAction::OPEN_PATH)
        {
            _open_dialog.request();
        }
        updateTitle(context.window());
        const ui::Palette & colors = ui::palette(context.theme());
        const PanelLayout layout = panelLayout(workArea(), panelSizes());
        sidebar(_session, layout.sidebar, colors);
        statusBar(_session, layout.status_bar, context, colors);
        drawCanvas(layout.canvas, colors);
        _open_dialog.draw(_session);
        unsavedDialog(_session, context);
    }

private:
    /// @brief The area below the menu bar.
    /// @return the work area of the main viewport in screen coordinates.
    [[nodiscard]] static ui::Rect workArea()
    {
        const ImGuiViewport & viewport = *ImGui::GetMainViewport();
        return ui::Rect::fromSize(ui::imgui::fromImVec(viewport.WorkPos), ui::imgui::fromImVec(viewport.WorkSize));
    }

    /// @brief The panel sizes for the current font size.
    /// @return sidebar width and status bar height.
    [[nodiscard]] static PanelSizes panelSizes()
    {
        return {
            .sidebar_width = SIDEBAR_WIDTH_IN_EMS * ImGui::GetFontSize(),
            .status_bar_height = ImGui::GetFrameHeightWithSpacing(),
        };
    }

    /// @brief Asks the window for the current title if it changed.
    /// @param[in,out] window  the application window.
    void updateTitle(ui::Window & window)
    {
        std::string title = windowTitle(_session);
        if (title != _shown_title)
        {
            window.setTitle(title);
            _shown_title = std::move(title);
        }
    }

    /// @brief Draws the editor view into its panel.
    /// @param[in] area    where the editor view is.
    /// @param[in] colors  the colours.
    void drawCanvas(const ui::Rect & area, const ui::Palette & colors)
    {
        // The view starts at the window's edge: no padding.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0.0F, 0.0F });
        const FixedWindow window{ "canvas", area, CANVAS_FLAGS };
        ImGui::PopStyleVar();
        if (window.visible())
        {
            canvasView(_session, colors);
        }
    }

    static constexpr ImGuiWindowFlags CANVAS_FLAGS = ImGuiWindowFlags_NoScrollWithMouse; ///< The wheel zooms.

    editor::Session _session;                          ///< The open documents and their interaction.
    std::vector<std::filesystem::path> _initial_paths; ///< Opened when the layer is attached.
    float _caption_height;                             ///< Height of a custom title bar.
    std::string _shown_title;                          ///< The title last sent to the window.
    OpenDialog _open_dialog;                           ///< The "Open" dialog.
};

} // namespace gfc::gui
