module;

#include <imgui.h>

// A small dialog that opens a file or folder by path (Dear ImGui has no file browser).
export module gfc.gui.app:open_dialog;

import std;
import gfc.editor;

export namespace gfc::gui {

/// The "Open" dialog: a path field and an Open button. The path is untrusted input (GUI-006); the
/// session reports what fails to load.
class OpenDialog
{
public:
    /// @brief Shows the dialog from the next draw on.
    void request() noexcept
    {
        _requested = true;
    }

    /// @brief Draws the dialog while it is open and opens the entered path in the session.
    /// @param[in,out] session  the editor session.
    void draw(editor::Session & session)
    {
        if (std::exchange(_requested, false))
        {
            ImGui::OpenPopup(DIALOG_ID);
        }
        constexpr ImGuiWindowFlags FLAGS = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
        if (!ImGui::BeginPopupModal(DIALOG_ID, nullptr, FLAGS))
        {
            return;
        }
        ImGui::TextUnformatted("A library or flow file, or a folder with both:");
        if (ImGui::IsWindowAppearing())
        {
            ImGui::SetKeyboardFocusHere();
        }
        const ImGuiInputTextFlags enter_confirms = ImGuiInputTextFlags_EnterReturnsTrue;
        ImGui::SetNextItemWidth(FIELD_WIDTH_IN_EMS * ImGui::GetFontSize());
        const bool entered = ImGui::InputText("##path", _buffer.data(), _buffer.size(), enter_confirms);
        const bool open = ImGui::Button("Open") || entered;
        ImGui::SameLine();
        const bool cancel = ImGui::Button("Cancel");
        if (open)
        {
            openEntered(session);
        }
        if (open || cancel)
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

private:
    static constexpr const char * DIALOG_ID = "Open";  ///< ImGui id and title of the dialog.
    static constexpr std::size_t PATH_CAPACITY = 4096; ///< Longest path in bytes, including the terminator.
    static constexpr float FIELD_WIDTH_IN_EMS = 32.0F; ///< Width of the path field in font sizes.

    /// @brief Opens the entered path, if any.
    /// @param[in,out] session  the editor session.
    void openEntered(editor::Session & session) const
    {
        const std::string_view entered{ _buffer.data() }; // the field keeps the text null-terminated
        if (entered.empty())
        {
            return;
        }
        const std::array paths{ std::filesystem::path{ entered } };
        session.requestOpen(paths);
    }

    std::array<char, PATH_CAPACITY> _buffer{}; ///< The text of the path field.
    bool _requested{};                         ///< The dialog opens at the next draw.
};

} // namespace gfc::gui
