module;

#include <imgui.h>

// The main menu bar. Where the window has no system title bar, the menu bar is the title bar as well:
// it shows the title and the window buttons, moves the window when dragged and maximises it on a
// double click.
export module gfc.gui.app:title_bar;

import std;
import gfc.core;
import gfc.editor;
import gfc.ui;

import :commands;
import :panels;
import :unsaved_dialog;

export namespace gfc::gui {

/// What the title bar asks the layer to do after the frame.
enum class TitleBarAction : std::uint8_t
{
    NONE,      ///< Nothing.
    OPEN_PATH, ///< Show the dialog that opens a path.
};

/// @brief The window title: the active flow file, marked with * while it has unsaved changes.
/// @param[in] session  the editor session.
/// @return e.g. "power.json* - GenericFlowCreator".
[[nodiscard]] std::string windowTitle(const editor::Session & session)
{
    const std::string_view application = core::build_info::PROJECT_NAME;
    const editor::Document & document = session.document();
    if (!document.hasFlow())
    {
        return std::string{ application };
    }
    const std::string_view unsaved = document.dirty() ? "*" : "";
    return std::format("{}{} - {}", document.path().filename().string(), unsaved, application);
}

/// @brief Draws the File menu.
/// @param[in,out] session  the editor session.
/// @param[in,out] context  the application services (quitting).
/// @return OPEN_PATH if "Open..." was chosen.
TitleBarAction fileMenu(editor::Session & session, ui::AppContext & context)
{
    TitleBarAction action = TitleBarAction::NONE;
    if (!ImGui::BeginMenu("File"))
    {
        return action;
    }
    if (ImGui::MenuItem("Open..."))
    {
        action = TitleBarAction::OPEN_PATH;
    }
    commandItem(session, editor::Command::RELOAD);
    commandItem(session, editor::Command::SAVE);
    ImGui::Separator();
    if (ImGui::MenuItem("Quit", "Ctrl+Q"))
    {
        quit(session, context);
    }
    ImGui::EndMenu();
    return action;
}

/// @brief Draws the Edit menu.
/// @param[in,out] session  the editor session.
void editMenu(editor::Session & session)
{
    if (!ImGui::BeginMenu("Edit"))
    {
        return;
    }
    commandItem(session, editor::Command::UNDO);
    commandItem(session, editor::Command::REDO);
    ImGui::Separator();
    commandItem(session, editor::Command::SELECT_ALL);
    commandItem(session, editor::Command::CLEAR_SELECTION);
    ImGui::EndMenu();
}

/// @brief Draws the View menu.
/// @param[in,out] session  the editor session.
/// @param[in,out] context  the application services (theme).
void viewMenu(editor::Session & session, ui::AppContext & context)
{
    if (!ImGui::BeginMenu("View"))
    {
        return;
    }
    commandItem(session, editor::Command::AUTO_ARRANGE);
    commandItem(session, editor::Command::FIT_VIEW);
    commandItem(session, editor::Command::RESET_ZOOM);
    ImGui::Separator();
    const bool dark = context.theme() == ui::ThemeKind::DARK;
    constexpr const char * NO_SHORTCUT = nullptr;
    if (ImGui::MenuItem("Dark theme", NO_SHORTCUT, dark))
    {
        context.setTheme(dark ? ui::ThemeKind::LIGHT : ui::ThemeKind::DARK);
    }
    ImGui::EndMenu();
}

/// @brief Draws the window buttons (minimise, maximise, close) at the right end of the bar.
/// @param[in,out] session  the editor session, asked before closing loses unsaved changes.
/// @param[in,out] context  the application services (window, closing).
/// @param[in]     height   the height of the bar; the buttons are square.
void windowButtons(editor::Session & session, ui::AppContext & context, float height)
{
    constexpr int BUTTON_COUNT = 3;
    const ImVec2 button_size{ height, height };
    ImGui::SameLine(ImGui::GetWindowWidth() - (height * BUTTON_COUNT));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{ 0.0F, 0.0F });
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.0F, 0.0F, 0.0F, 0.0F }); // transparent until hovered
    if (ImGui::Button("_", button_size))
    {
        context.window().minimize();
    }
    ImGui::SameLine(0.0F, 0.0F);
    const char * maximize_label = context.window().maximized() ? "o" : "O";
    if (ImGui::Button(maximize_label, button_size))
    {
        context.window().toggleMaximize();
    }
    ImGui::SameLine(0.0F, 0.0F);
    if (ImGui::Button("X", button_size))
    {
        quit(session, context);
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

/// @brief Shows the window title in the middle of the bar.
/// @param[in] title  the title.
void centeredTitle(const std::string & title)
{
    const float width = ImGui::CalcTextSize(title.c_str()).x;
    // Centred: the text starts half its width left of the middle of the bar.
    const float start = (ImGui::GetWindowWidth() - width) * 0.5F;
    if (start > ImGui::GetCursorPosX())
    {
        ImGui::SameLine(start);
        mutedText(title);
    }
}

/// @brief Moves the window when the free part of the bar is dragged and maximises it on a double click.
/// @param[in,out] context  the application services (window).
void dragCaption(ui::AppContext & context)
{
    if (!ImGui::IsWindowHovered() || ImGui::IsAnyItemHovered())
    {
        return;
    }
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        context.window().toggleMaximize();
    }
    else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        context.window().beginDrag(ui::ChromeRegion::CAPTION);
    }
}

/// @brief Draws the main menu bar, and the title bar controls where the UI draws the title bar.
/// @param[in,out] session         the editor session.
/// @param[in,out] context         the application services.
/// @param[in]     caption_height  the height of a custom title bar in pixels.
/// @return what the layer should do after the frame.
TitleBarAction titleBar(editor::Session & session, ui::AppContext & context, float caption_height)
{
    const bool custom = context.window().customTitleBar();
    // The bar is font size + 2 · padding tall, so padding = (height − font size) / 2 gives the caption height.
    const float padding = std::max(ImGui::GetStyle().FramePadding.y, (caption_height - ImGui::GetFontSize()) * 0.5F);
    const ImVec2 frame_padding{ ImGui::GetStyle().FramePadding.x, custom ? padding : ImGui::GetStyle().FramePadding.y };
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, frame_padding);
    TitleBarAction action = TitleBarAction::NONE;
    if (ImGui::BeginMainMenuBar())
    {
        action = fileMenu(session, context);
        editMenu(session);
        viewMenu(session, context);
        if (custom)
        {
            centeredTitle(windowTitle(session));
            windowButtons(session, context, ImGui::GetWindowHeight());
            dragCaption(context);
        }
        ImGui::EndMainMenuBar();
    }
    ImGui::PopStyleVar();
    return action;
}

} // namespace gfc::gui
