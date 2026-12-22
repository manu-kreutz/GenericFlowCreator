module;

#include <imgui.h>

// The question that comes before Save as would replace an existing file.
export module gfc.gui.app:replace_dialog;

import std;
import gfc.editor;

import :widgets;

export namespace gfc::gui {

/// Title and ImGui id of the dialog.
inline constexpr const char * REPLACE_DIALOG_ID = "Replace file";

/// @brief Draws the "Replace file" dialog while the session waits for an answer, and passes the answer on:
/// Replace, or Cancel (also Esc), which leads back to the file dialog. The question about unsaved changes
/// comes first if both wait, as only one dialog can be open.
/// @param[in,out] session  the editor session.
void replaceDialog(editor::Session & session)
{
    if (!session.replacing().has_value() || session.pending().has_value() || !beginQuestion(REPLACE_DIALOG_ID))
    {
        return;
    }
    ImGui::TextUnformatted("This file exists already:");
    ImGui::TextUnformatted(session.replacing()->string().c_str());
    ImGui::TextUnformatted("Replace it? Its content will be lost.");
    const bool replace = ImGui::Button("Replace");
    ImGui::SameLine();
    const bool cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (replace)
    {
        session.confirmReplace();
    }
    else if (cancel)
    {
        session.cancelReplace();
    }
    if (replace || cancel)
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace gfc::gui
