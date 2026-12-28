module;

#include <imgui.h>
#include <imgui_stdlib.h>

// GFC's own dialog of File > Open and File > Save as, drawn with Dear ImGui: it works the same on every platform
// and in the dev container, and is used where GFC has no dialog of the system (:file_dialogs). It has an address bar
// to type or paste a folder or file into, the listing of the folder to click through, and the path to
// open or save, which can be edited and copied. What clicks and keys do is the FileChooser's (unit-tested);
// this module only draws it. Paths are untrusted input (GUI-006): the session reports what fails.
export module gfc.gui.app:path_dialog;

import std;
import gfc.editor;

import :file_browser;
import :widgets;
import :workbench;

export namespace gfc::gui {

/// @brief The folder a file dialog starts in.
/// @param[in] document   the open document.
/// @param[in] save_flow  whether the flow is saved under another name.
/// @return the folder of the flow's file when saving (if it has one), else the first opened folder (or the
///         folder of the first opened file), else the working directory.
[[nodiscard]] std::filesystem::path startFolder(const editor::Document & document, bool save_flow)
{
    const auto folder_of = [](const std::filesystem::path & file)
    {
        return file.parent_path().empty() ? std::filesystem::current_path() : file.parent_path();
    };
    if (save_flow && document.path().has_filename()) // a new flow has no file yet
    {
        return folder_of(document.path());
    }
    if (document.sources().empty())
    {
        return std::filesystem::current_path();
    }
    const std::filesystem::path & source = document.sources().front();
    std::error_code error;
    return std::filesystem::is_directory(source, error) ? source : folder_of(source);
}

/// The dialog of File > Open, File > Open folder and File > Save as that GFC draws itself.
class PathDialog
{
public:
    /// @brief Creates the dialog.
    /// @param[in] extensions  the file extensions of the supported formats, with the dot.
    explicit PathDialog(std::vector<std::string> extensions) :
        _chooser(std::move(extensions))
    {}

    /// @brief Opens the dialog at the next draw.
    /// @param[in] dialog   which dialog.
    /// @param[in] session  the editor session (Save as starts from the flow's file).
    void show(FileDialog dialog, const editor::Session & session)
    {
        _open_requested = true;
        const editor::Document & document = session.document();
        const bool save_flow = dialog == FileDialog::SAVE_AS && document.hasFlow();
        const ChooserMode mode = dialog == FileDialog::SAVE_AS ? ChooserMode::SAVE : ChooserMode::OPEN;
        _chooser.start(mode, startFolder(document, save_flow), save_flow ? document.path().string() : std::string{});
    }

    /// @brief Draws the dialog while it is open; confirming opens or saves the path of the path field.
    /// @param[in,out] bench  the workbench.
    void draw(Workbench & bench)
    {
        if (std::exchange(_open_requested, false))
        {
            ImGui::OpenPopup(DIALOG_ID);
        }
        const float em = ImGui::GetFontSize();
        ImGui::SetNextWindowSize({ DIALOG_WIDTH_IN_EMS * em, DIALOG_HEIGHT_IN_EMS * em }, ImGuiCond_Appearing);
        if (!ImGui::BeginPopupModal(DIALOG_ID, nullptr, ImGuiWindowFlags_NoSavedSettings))
        {
            return;
        }
        const bool saving = _chooser.mode() == ChooserMode::SAVE;
        bool confirm = addressBar();
        confirm = listing() || confirm;
        ImGui::TextUnformatted(saving ? "Save the flow as:" : "A library or flow file, or a folder with both:");
        if (ImGui::IsWindowAppearing())
        {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1.0F);
        confirm = ImGui::InputText("##path", &_chooser.path(), ImGuiInputTextFlags_EnterReturnsTrue) || confirm;
        confirm = ImGui::Button(saving ? "Save" : "Open") || confirm;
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
    static constexpr const char * DIALOG_ID = "Path";    ///< ImGui id and title of the dialog.
    static constexpr float DIALOG_WIDTH_IN_EMS = 44.0F;  ///< Width of the dialog in font sizes.
    static constexpr float DIALOG_HEIGHT_IN_EMS = 28.0F; ///< Height of the dialog in font sizes.

    /// @brief Draws the Up button and the address bar.
    /// @return true if a file typed into the address bar is to be opened or saved.
    bool addressBar()
    {
        if (ImGui::Button("Up"))
        {
            _chooser.up();
        }
        itemTooltip("The parent folder");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0F);
        return ImGui::InputText("##address", &_chooser.address(), ImGuiInputTextFlags_EnterReturnsTrue) && _chooser.submitAddress();
    }

    /// @brief Draws the listing of the current folder.
    /// @return true if a file was double-clicked.
    bool listing()
    {
        const FileBrowser & browser = _chooser.browser();
        if (const auto & error = browser.error(); error.has_value())
        {
            mutedText(*error);
        }
        // The listing takes the room above the path label, the path field and the buttons.
        const float footer = ImGui::GetTextLineHeightWithSpacing() + (2.0F * ImGui::GetFrameHeightWithSpacing());
        bool confirm = false;
        if (ImGui::BeginChild("##listing", { 0.0F, -footer }, ImGuiChildFlags_Borders))
        {
            std::optional<std::pair<std::size_t, bool>> clicked;
            for (const auto [index, entry] : std::views::enumerate(browser.entries()))
            {
                const auto position = static_cast<std::size_t>(index);
                // Folders end in "/"; "##" appends the index to the ImGui id only.
                const std::string label = std::format("{}{}##entry{}", entry.name, entry.directory ? "/" : "", position);
                if (ImGui::Selectable(label.c_str(), _chooser.chosen(position), ImGuiSelectableFlags_AllowDoubleClick))
                {
                    clicked = { position, ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) };
                }
            }
            if (browser.entries().empty())
            {
                mutedText("No folders and no flow or library files here");
            }
            // After the loop: a double click on a folder replaces the listing.
            confirm = clicked.has_value() && _chooser.click(clicked->first, clicked->second);
        }
        ImGui::EndChild();
        return confirm;
    }

    /// @brief Opens or saves the path of the path field, if any.
    /// @param[in,out] bench  the workbench.
    void submit(Workbench & bench)
    {
        if (_chooser.path().empty())
        {
            return;
        }
        const std::filesystem::path path{ _chooser.path() };
        if (_chooser.mode() == ChooserMode::OPEN)
        {
            const std::array paths{ path };
            bench.open(paths);
            return;
        }
        if (bench.session().document().hasFlow())
        {
            bench.session().requestSaveAs(path);
        }
    }

    FileChooser _chooser;   ///< What the dialog shows and what clicks do.
    bool _open_requested{}; ///< The dialog opens at the next draw.
};

} // namespace gfc::gui
