module;

#include <imgui.h>
#include <imgui_stdlib.h>

// A small dialog that takes a path, for File > Open and File > Save as (Dear ImGui has no file browser;
// a native file dialog would need another library). The path is untrusted input (GUI-006): the session
// reports what fails.
export module gfc.gui.app:path_dialog;

import std;
import gfc.editor;

import :workbench;

export namespace gfc::gui {

/// The path dialog of File > Open and File > Save as.
class PathDialog
{
public:
    /// @brief Opens the dialog at the next draw.
    /// @param[in] dialog   which dialog.
    /// @param[in] session  the editor session (Save as starts from the flow's file).
    void show(FileDialog dialog, const editor::Session & session)
    {
        _dialog = dialog;
        _open_requested = true;
        const editor::Document & document = session.document();
        _path = dialog == FileDialog::SAVE_AS && document.hasFlow() ? document.path().string() : std::string{};
    }

    /// @brief Draws the dialog while it is open; Enter or the button opens or saves the entered path.
    /// @param[in,out] bench  the workbench.
    void draw(Workbench & bench)
    {
        if (std::exchange(_open_requested, false))
        {
            ImGui::OpenPopup(DIALOG_ID);
        }
        constexpr ImGuiWindowFlags FLAGS = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
        if (!ImGui::BeginPopupModal(DIALOG_ID, nullptr, FLAGS))
        {
            return;
        }
        const bool saving = _dialog == FileDialog::SAVE_AS;
        ImGui::TextUnformatted(saving ? "Save the flow as (e.g. flows/stage.json):" : "A library or flow file, or a folder with both:");
        if (ImGui::IsWindowAppearing())
        {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(FIELD_WIDTH_IN_EMS * ImGui::GetFontSize());
        const bool entered = ImGui::InputText("##path", &_path, ImGuiInputTextFlags_EnterReturnsTrue);
        const bool confirm = ImGui::Button(saving ? "Save" : "Open") || entered;
        ImGui::SameLine();
        const bool cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (confirm)
        {
            submit(bench);
        }
        if (confirm || cancel)
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

private:
    static constexpr const char * DIALOG_ID = "Path";  ///< ImGui id and title of the dialog.
    static constexpr float FIELD_WIDTH_IN_EMS = 32.0F; ///< Width of the path field in font sizes.

    /// @brief Opens or saves the entered path, if any.
    /// @param[in,out] bench  the workbench.
    void submit(Workbench & bench) const
    {
        if (_path.empty())
        {
            return;
        }
        const std::filesystem::path path{ _path };
        if (_dialog == FileDialog::OPEN)
        {
            const std::array paths{ path };
            bench.open(paths);
            return;
        }
        if (bench.session().document().hasFlow())
        {
            bench.session().saveAs(path);
        }
    }

    FileDialog _dialog{ FileDialog::OPEN }; ///< Which dialog is shown.
    std::string _path;                      ///< The text of the path field.
    bool _open_requested{};                 ///< The dialog opens at the next draw.
};

} // namespace gfc::gui
