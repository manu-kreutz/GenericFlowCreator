module;

#include <imgui.h>

// The keys of gfc.ui's shortcuts in Dear ImGui: which ImGui key chord a shortcut is, and which shortcut
// the user just pressed (to record a new one).
export module gfc.gui.app:keys;

import std;
import gfc.ui;

export namespace gfc::gui {

/// The ImGui key of every ui::Key, in the order of ui::Key.
inline constexpr std::array<ImGuiKey, ui::KEY_COUNT> IMGUI_KEYS{
    ImGuiKey_A,     ImGuiKey_B,      ImGuiKey_C,        ImGuiKey_D,         ImGuiKey_E,          ImGuiKey_F,       ImGuiKey_G,
    ImGuiKey_H,     ImGuiKey_I,      ImGuiKey_J,        ImGuiKey_K,         ImGuiKey_L,          ImGuiKey_M,       ImGuiKey_N,
    ImGuiKey_O,     ImGuiKey_P,      ImGuiKey_Q,        ImGuiKey_R,         ImGuiKey_S,          ImGuiKey_T,       ImGuiKey_U,
    ImGuiKey_V,     ImGuiKey_W,      ImGuiKey_X,        ImGuiKey_Y,         ImGuiKey_Z,          ImGuiKey_0,       ImGuiKey_1,
    ImGuiKey_2,     ImGuiKey_3,      ImGuiKey_4,        ImGuiKey_5,         ImGuiKey_6,          ImGuiKey_7,       ImGuiKey_8,
    ImGuiKey_9,     ImGuiKey_F1,     ImGuiKey_F2,       ImGuiKey_F3,        ImGuiKey_F4,         ImGuiKey_F5,      ImGuiKey_F6,
    ImGuiKey_F7,    ImGuiKey_F8,     ImGuiKey_F9,       ImGuiKey_F10,       ImGuiKey_F11,        ImGuiKey_F12,     ImGuiKey_Escape,
    ImGuiKey_Enter, ImGuiKey_Tab,    ImGuiKey_Space,    ImGuiKey_Backspace, ImGuiKey_Delete,     ImGuiKey_Insert,  ImGuiKey_Home,
    ImGuiKey_End,   ImGuiKey_PageUp, ImGuiKey_PageDown, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
    ImGuiKey_Equal, ImGuiKey_Minus,
};

/// @brief The ImGui key of a key.
/// @param[in] key  the key.
/// @return the ImGui key (Plus is the "=" key, which carries "+" on most layouts).
[[nodiscard]] constexpr ImGuiKey imguiKey(ui::Key key) noexcept
{
    return IMGUI_KEYS.at(static_cast<std::size_t>(key));
}

/// @brief The ImGui key chord of a shortcut.
/// @param[in] shortcut  the shortcut.
/// @return the key with its modifier flags.
[[nodiscard]] constexpr ImGuiKeyChord chordOf(ui::Shortcut shortcut) noexcept
{
    ImGuiKeyChord chord = imguiKey(shortcut.key);
    chord |= shortcut.modifiers.ctrl ? ImGuiMod_Ctrl : ImGuiMod_None;
    chord |= shortcut.modifiers.shift ? ImGuiMod_Shift : ImGuiMod_None;
    chord |= shortcut.modifiers.alt ? ImGuiMod_Alt : ImGuiMod_None;
    return chord;
}

/// @brief The shortcut pressed this frame, e.g. to record a new one.
/// @return the first key of ui::Key pressed this frame with the held modifiers, or std::nullopt.
[[nodiscard]] std::optional<ui::Shortcut> pressedShortcut()
{
    constexpr bool NO_REPEAT = false;
    const ImGuiIO & io = ImGui::GetIO();
    for (std::size_t index = 0; index < ui::KEY_COUNT; ++index)
    {
        if (ImGui::IsKeyPressed(IMGUI_KEYS.at(index), NO_REPEAT))
        {
            const ui::Modifiers modifiers{ .ctrl = io.KeyCtrl, .shift = io.KeyShift, .alt = io.KeyAlt };
            return ui::Shortcut{ .key = static_cast<ui::Key>(index), .modifiers = modifiers };
        }
    }
    return std::nullopt;
}

} // namespace gfc::gui
