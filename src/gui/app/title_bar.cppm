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

import :menus;
import :widgets;
import :workbench;

export namespace gfc::gui {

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
    return std::format("{}{} - {}", editor::displayName(document.path()), unsaved, application);
}

/// @brief Draws the window buttons (minimise, maximise, close) at the right end of the bar.
/// @param[in,out] bench    the workbench, asked before closing loses unsaved changes.
/// @param[in,out] context  the application services (window).
/// @param[in]     height   the height of the bar; the buttons are square.
void windowButtons(Workbench & bench, ui::AppContext & context, float height)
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
        bench.quit();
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

/// @brief Draws the main menu bar - the menus of the command registry - and the title bar controls where
/// the UI draws the title bar.
/// @param[in,out] bench           the workbench.
/// @param[in,out] context         the application services.
/// @param[in]     caption_height  the height of a custom title bar in pixels.
void titleBar(Workbench & bench, ui::AppContext & context, float caption_height)
{
    const bool custom = context.window().customTitleBar();
    // The bar is font size + 2 · padding tall, so padding = (height − font size) / 2 gives the caption height.
    const float padding = std::max(ImGui::GetStyle().FramePadding.y, (caption_height - ImGui::GetFontSize()) * 0.5F);
    const ImVec2 frame_padding{ ImGui::GetStyle().FramePadding.x, custom ? padding : ImGui::GetStyle().FramePadding.y };
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, frame_padding);
    if (ImGui::BeginMainMenuBar())
    {
        mainMenus(bench);
        if (custom)
        {
            centeredTitle(windowTitle(bench.session()));
            windowButtons(bench, context, ImGui::GetWindowHeight());
            dragCaption(context);
        }
        ImGui::EndMainMenuBar();
    }
    ImGui::PopStyleVar();
}

} // namespace gfc::gui
