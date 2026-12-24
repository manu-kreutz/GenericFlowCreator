module;

#include <imgui.h>

// The question what to do with unsaved changes that a crash left behind (GUI-010).
export module gfc.gui.app:restore_dialog;

import std;
import gfc.editor;

import :autosave;
import :widgets;

export namespace gfc::gui {

/// Title and ImGui id of the dialog.
inline constexpr const char * RESTORE_DIALOG_ID = "Restore unsaved changes";

/// @brief Draws the "Restore unsaved changes" dialog while found changes wait for a decision, and carries it out:
/// Restore or Discard. Esc does nothing here, so that no key pressed by habit gives up the changes.
/// @param[in,out] autosave  what a crash left behind.
/// @param[in,out] session   the editor session.
void restoreDialog(Autosave & autosave, editor::Session & session)
{
    if (!autosave.found().has_value() || !beginQuestion(RESTORE_DIALOG_ID))
    {
        return;
    }
    ImGui::TextUnformatted("The application ended unexpectedly. These flows had changes that were not saved:");
    for (const editor::UnsavedFlow & flow : autosave.found()->flows)
    {
        const std::string name = flow.path.empty() ? editor::displayName(flow.path) : flow.path.string();
        ImGui::Bullet();
        ImGui::TextUnformatted(name.c_str());
    }
    ImGui::TextUnformatted("Restoring does not change the files: the changes stay unsaved until you save them.");
    const bool restore = ImGui::Button("Restore");
    ImGui::SameLine();
    const bool discard = ImGui::Button("Discard");
    if (restore)
    {
        autosave.restore(session);
    }
    else if (discard)
    {
        autosave.discard();
    }
    if (restore || discard)
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace gfc::gui
