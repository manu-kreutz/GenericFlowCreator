module;

#include <imgui.h>

// The question that comes before opening, reloading or quitting would lose unsaved changes.
export module gfc.gui.app:unsaved_dialog;

import std;
import gfc.editor;
import gfc.ui;

export namespace gfc::gui {

/// Title and ImGui id of the dialog.
inline constexpr const char * UNSAVED_DIALOG_ID = "Unsaved changes";

/// @brief Draws the "Unsaved changes" dialog while the session waits for an answer, and passes the
/// answer on: Save, Discard or Cancel. Quits the application if the waiting action was a quit.
/// @param[in,out] session  the editor session.
/// @param[in,out] context  the application services.
void unsavedDialog(editor::Session & session, ui::AppContext & context)
{
    if (!session.pending().has_value())
    {
        return;
    }
    if (!ImGui::IsPopupOpen(UNSAVED_DIALOG_ID))
    {
        ImGui::OpenPopup(UNSAVED_DIALOG_ID);
    }
    constexpr ImGuiWindowFlags FLAGS = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::BeginPopupModal(UNSAVED_DIALOG_ID, nullptr, FLAGS))
    {
        return;
    }
    const bool quitting = std::holds_alternative<editor::Quit>(*session.pending());
    ImGui::TextUnformatted("The flows have changes that are not saved.");
    ImGui::TextUnformatted(quitting ? "Save them before quitting?" : "Save them before opening other files?");
    std::optional<editor::Answer> answer;
    if (ImGui::Button("Save"))
    {
        answer = editor::Answer::SAVE;
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard"))
    {
        answer = editor::Answer::DISCARD;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        answer = editor::Answer::CANCEL;
    }
    if (answer.has_value())
    {
        if (session.answer(*answer))
        {
            context.requestClose();
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

/// @brief Quits the application, or asks first if that would lose unsaved changes.
/// @param[in,out] session  the editor session.
/// @param[in,out] context  the application services.
void quit(editor::Session & session, ui::AppContext & context)
{
    if (session.requestQuit())
    {
        context.requestClose();
    }
}

} // namespace gfc::gui
