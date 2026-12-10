module;

#include <imgui.h>

// The editor commands as menu items and keyboard shortcuts.
export module gfc.gui.app:commands;

import std;
import gfc.editor;

export namespace gfc::gui {

/// Every editor command, in the order of the menus.
inline constexpr std::array ALL_COMMANDS{
    editor::Command::RELOAD,       editor::Command::SAVE,       editor::Command::UNDO,
    editor::Command::REDO,         editor::Command::SELECT_ALL, editor::Command::CLEAR_SELECTION,
    editor::Command::AUTO_ARRANGE, editor::Command::FIT_VIEW,   editor::Command::RESET_ZOOM,
};

/// The key chord that quits the application.
inline constexpr ImGuiKeyChord QUIT_CHORD = ImGuiMod_Ctrl | ImGuiKey_Q;

/// @brief The key chord that runs a command; it matches the shortcut text of editor::describe.
/// @param[in] command  the command.
/// @return the ImGui key chord.
[[nodiscard]] constexpr ImGuiKeyChord chordOf(editor::Command command) noexcept
{
    switch (command)
    {
    case editor::Command::RELOAD:
        return ImGuiKey_F5;
    case editor::Command::SAVE:
        return ImGuiMod_Ctrl | ImGuiKey_S;
    case editor::Command::UNDO:
        return ImGuiMod_Ctrl | ImGuiKey_Z;
    case editor::Command::REDO:
        return ImGuiMod_Ctrl | ImGuiKey_Y;
    case editor::Command::SELECT_ALL:
        return ImGuiMod_Ctrl | ImGuiKey_A;
    case editor::Command::CLEAR_SELECTION:
        return ImGuiKey_Escape;
    case editor::Command::AUTO_ARRANGE:
        return ImGuiMod_Ctrl | ImGuiKey_L;
    case editor::Command::FIT_VIEW:
        return ImGuiKey_F;
    case editor::Command::RESET_ZOOM:
        return ImGuiMod_Ctrl | ImGuiKey_0;
    }
    std::unreachable();
}

/// @brief Shows a command as a menu item, disabled while it cannot run, and runs it when chosen.
/// @param[in,out] session  the editor session.
/// @param[in]     command  the command.
void commandItem(editor::Session & session, editor::Command command)
{
    const editor::CommandInfo info = editor::describe(command);
    const std::string label{ info.label }; // ImGui needs null-terminated strings
    const std::string shortcut{ info.shortcut };
    constexpr bool NOT_SELECTED = false;
    const bool enabled = session.canExecute(command);
    if (ImGui::MenuItem(label.c_str(), shortcut.c_str(), NOT_SELECTED, enabled))
    {
        session.execute(command);
    }
}

/// @brief Runs the commands whose shortcut was pressed this frame, unless a text field has the keyboard.
/// @param[in,out] session  the editor session.
void runShortcuts(editor::Session & session)
{
    if (ImGui::GetIO().WantTextInput)
    {
        return;
    }
    for (const editor::Command command : ALL_COMMANDS)
    {
        if (ImGui::IsKeyChordPressed(chordOf(command)) && session.canExecute(command))
        {
            session.execute(command);
        }
    }
}

} // namespace gfc::gui
