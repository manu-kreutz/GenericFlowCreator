module;

#include <imgui.h>

// The editor view in ImGui: reads the pointer for the session, shows what the session paints and opens
// the context menu of the canvas.
export module gfc.gui.app:canvas_view;

import std;
import gfc.editor;
import gfc.ui;
import gfc.ui.imgui;

import :commands;

export namespace gfc::gui {

/// The commands of the canvas context menu.
inline constexpr std::array CANVAS_MENU_COMMANDS{
    editor::Command::SELECT_ALL, editor::Command::CLEAR_SELECTION, editor::Command::AUTO_ARRANGE,
    editor::Command::FIT_VIEW,   editor::Command::RESET_ZOOM,
};

/// The pointer buttons of the editor, in the order of editor::Button.
inline constexpr std::array ALL_BUTTONS{ editor::Button::LEFT, editor::Button::RIGHT, editor::Button::MIDDLE };

/// @brief The ImGui number of a pointer button.
/// @param[in] button  the editor button.
/// @return the ImGui mouse button.
[[nodiscard]] constexpr ImGuiMouseButton imguiButton(editor::Button button) noexcept
{
    switch (button)
    {
    case editor::Button::LEFT:
        return ImGuiMouseButton_Left;
    case editor::Button::RIGHT:
        return ImGuiMouseButton_Right;
    case editor::Button::MIDDLE:
        return ImGuiMouseButton_Middle;
    }
    std::unreachable();
}

/// @brief Reads the pointer state of this frame for the editor view.
/// @param[in] origin   the top-left corner of the view on screen.
/// @param[in] hovered  whether the pointer is over the view and not over another window.
/// @return the pointer input; presses and the wheel count only while @p hovered.
[[nodiscard]] editor::PointerInput pointerInput(ui::Vec2 origin, bool hovered)
{
    const ImGuiIO & io = ImGui::GetIO();
    editor::PointerInput input{
        .position = ui::imgui::fromImVec(io.MousePos) - origin,
        .hovered = hovered,
        .double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left),
        .wheel = hovered ? io.MouseWheel : 0.0F,
        .shift = io.KeyShift,
        .ctrl = io.KeyCtrl,
    };
    for (const editor::Button button : ALL_BUTTONS)
    {
        const auto index = static_cast<std::size_t>(button);
        const ImGuiMouseButton imgui_button = imguiButton(button);
        input.pressed.at(index) = hovered && ImGui::IsMouseClicked(imgui_button);
        input.down.at(index) = ImGui::IsMouseDown(imgui_button);
    }
    return input;
}

/// @brief Draws a painting of the session into the current window, clipped to the view.
/// @param[in] list  the drawing commands in view coordinates.
/// @param[in] view  the view rectangle on screen.
void showPainting(const ui::DrawList & list, const ui::Rect & view)
{
    ImDrawList & target = *ImGui::GetWindowDrawList();
    constexpr bool INTERSECT_WITH_CURRENT_CLIP = true;
    target.PushClipRect(ui::imgui::toImVec(view.min), ui::imgui::toImVec(view.max), INTERSECT_WITH_CURRENT_CLIP);
    ui::imgui::replay(list, target, view.min);
    target.PopClipRect();
}

/// @brief Shows how to load files while no flow is open.
/// @param[in] view     the view rectangle on screen.
/// @param[in] palette  the colours.
void showEmptyHint(const ui::Rect & view, const ui::Palette & palette)
{
    constexpr std::string_view HINT = "Drop library and flow files or folders here, or use File > Open";
    const ui::Vec2 text_size = ui::imgui::fromImVec(ImGui::CalcTextSize(ui::imgui::beginOf(HINT), ui::imgui::endOf(HINT)));
    // Centred text: its top-left corner is half the text size away from the centre of the view.
    const ui::Vec2 position = view.center() - text_size * 0.5F;
    const ImU32 color = ui::imgui::toU32(palette.text_muted);
    ImGui::GetWindowDrawList()->AddText(ui::imgui::toImVec(position), color, ui::imgui::beginOf(HINT), ui::imgui::endOf(HINT));
}

/// @brief Opens the canvas context menu after a right click and draws it while it is open.
/// @param[in,out] session  the editor session.
/// @param[in]     result   the interaction of this frame.
void canvasMenu(editor::Session & session, const editor::InteractionResult & result)
{
    constexpr const char * MENU_ID = "canvas_menu";
    if (result.open_context_menu)
    {
        ImGui::OpenPopup(MENU_ID);
    }
    if (!ImGui::BeginPopup(MENU_ID))
    {
        return;
    }
    for (const editor::Command command : CANVAS_MENU_COMMANDS)
    {
        commandItem(session, command);
    }
    ImGui::EndPopup();
}

/// @brief Draws the editor view into the rest of the current window: passes the pointer to the session,
/// shows its painting and its context menu.
/// @param[in,out] session  the editor session.
/// @param[in]     palette  the colours.
void canvasView(editor::Session & session, const ui::Palette & palette)
{
    const ui::Vec2 origin = ui::imgui::fromImVec(ImGui::GetCursorScreenPos());
    const ui::Vec2 size = ui::imgui::fromImVec(ImGui::GetContentRegionAvail());
    if (size.x <= 0.0F || size.y <= 0.0F)
    {
        return; // ImGui refuses empty items, e.g. while the window is tiny
    }
    // The invisible button takes the pointer, so that dragging on the canvas never moves an ImGui window.
    constexpr ImGuiButtonFlags EVERY_BUTTON =
        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle;
    ImGui::InvisibleButton("canvas", ui::imgui::toImVec(size), EVERY_BUTTON);
    const editor::PointerInput input = pointerInput(origin, ImGui::IsItemHovered());
    const editor::InteractionResult result = session.update(input, size, ui::imgui::measureText);
    const ui::Rect view = ui::Rect::fromSize(origin, size);
    if (session.document().hasFlow())
    {
        showPainting(session.paint(palette), view);
    }
    else
    {
        showEmptyHint(view, palette);
    }
    canvasMenu(session, result);
}

} // namespace gfc::gui
