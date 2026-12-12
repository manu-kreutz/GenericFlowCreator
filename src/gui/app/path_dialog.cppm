module;

#include <imgui.h>
#include <imgui_stdlib.h>

// The file dialog of File > Open and File > Save as, drawn with Dear ImGui so that it works the same on
// every platform and in the dev container (a native dialog would need another library): an address bar
// to type or paste a folder or file into, the listing of the folder to click through, and the path to
// open or save, which can be edited and copied. Paths are untrusted input (GUI-006): the session reports
// what fails.
export module gfc.gui.app:path_dialog;

import std;
import gfc.editor;

import :file_browser;
import :widgets;
import :workbench;

export namespace gfc::gui {

/// The file dialog of File > Open and File > Save as.
class PathDialog
{
public:
    /// @brief Creates the dialog.
    /// @param[in] extensions  the file extensions of the supported formats, with the dot.
    explicit PathDialog(std::vector<std::string> extensions) :
        _browser(std::move(extensions))
    {}

    /// @brief Opens the dialog at the next draw, in the folder of the open document (or the working
    /// directory).
    /// @param[in] dialog   which dialog.
    /// @param[in] session  the editor session (Save as starts from the flow's file).
    void show(FileDialog dialog, const editor::Session & session)
    {
        _dialog = dialog;
        _open_requested = true;
        const editor::Document & document = session.document();
        const bool save_flow = dialog == FileDialog::SAVE_AS && document.hasFlow();
        _path = save_flow ? document.path().string() : std::string{};
        const std::filesystem::path start = startFolder(document, save_flow);
        _address = start.string();
        goTo(start);
    }

    /// @brief Draws the dialog while it is open. A double click on a folder enters it, on a file opens or
    /// saves it; Enter in the path field or the button opens or saves the entered path.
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
        const bool saving = _dialog == FileDialog::SAVE_AS;
        bool confirm = addressBar();
        confirm = listing() || confirm;
        ImGui::TextUnformatted(saving ? "Save the flow as:" : "A library or flow file, or a folder with both:");
        if (ImGui::IsWindowAppearing())
        {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1.0F);
        confirm = ImGui::InputText("##path", &_path, ImGuiInputTextFlags_EnterReturnsTrue) || confirm;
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

    /// @brief The folder the dialog starts in.
    /// @param[in] document   the open document.
    /// @param[in] save_flow  whether the flow is saved under another name.
    /// @return the folder of the flow when saving, else the first opened folder (or the folder of the first
    ///         opened file), else the working directory.
    [[nodiscard]] static std::filesystem::path startFolder(const editor::Document & document, bool save_flow)
    {
        if (save_flow && document.path().has_filename()) // a new flow has no file yet
        {
            return document.path().parent_path().empty() ? std::filesystem::current_path() : document.path().parent_path();
        }
        if (document.sources().empty())
        {
            return std::filesystem::current_path();
        }
        const std::filesystem::path & source = document.sources().front();
        std::error_code error;
        return std::filesystem::is_directory(source, error) ? source : source.parent_path();
    }

    /// @brief Goes to a folder and shows it in the address bar; the path to open becomes the folder, the
    /// path to save keeps its file name in the new folder.
    /// @param[in] folder  the folder.
    /// @return true if the browser is in @p folder now; otherwise the browser tells why and nothing changes.
    bool goTo(const std::filesystem::path & folder)
    {
        if (!_browser.go(folder))
        {
            return false;
        }
        _address = _browser.directory().string();
        if (_dialog == FileDialog::OPEN)
        {
            _path = _address;
        }
        else
        {
            const std::filesystem::path name = std::filesystem::path{ _path }.filename();
            _path = (_browser.directory() / (name.empty() ? std::filesystem::path{ "flow.json" } : name)).string();
        }
        return true;
    }

    /// @brief Draws the Up button and the address bar. Enter goes to the typed folder; a typed file is
    /// opened or saved.
    /// @return true if a typed file is to be opened or saved.
    bool addressBar()
    {
        if (ImGui::Button("Up"))
        {
            _browser.up();
            goTo(_browser.directory());
        }
        itemTooltip("The parent folder");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0F);
        if (!ImGui::InputText("##address", &_address, ImGuiInputTextFlags_EnterReturnsTrue))
        {
            return false;
        }
        const std::filesystem::path typed{ _address };
        std::error_code error;
        if (std::filesystem::is_regular_file(typed, error))
        {
            _path = typed.string();
            return true;
        }
        goTo(typed);
        return false;
    }

    /// @brief Draws the listing of the current folder. A click on a file chooses it, a double click on a
    /// folder enters it, a double click on a file opens or saves it.
    /// @return true if a file was double-clicked.
    bool listing()
    {
        if (const auto & error = _browser.error(); error.has_value())
        {
            mutedText(*error);
        }
        // The listing takes the room above the path label, the path field and the buttons.
        const float footer = ImGui::GetTextLineHeightWithSpacing() + (2.0F * ImGui::GetFrameHeightWithSpacing());
        if (!ImGui::BeginChild("##listing", { 0.0F, -footer }, ImGuiChildFlags_Borders))
        {
            ImGui::EndChild();
            return false;
        }
        std::optional<std::filesystem::path> enter;
        bool chosen = false;
        for (const auto [index, entry] : std::views::enumerate(_browser.entries()))
        {
            const std::filesystem::path full = _browser.directory() / entry.name;
            // Folders end in "/"; "##" appends the index to the ImGui id only.
            const std::string label = std::format("{}{}##entry{}", entry.name, entry.directory ? "/" : "", index);
            const bool selected = !entry.directory && full.string() == _path;
            if (!ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick))
            {
                continue;
            }
            const bool double_click = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
            if (entry.directory)
            {
                enter = double_click ? std::optional{ full } : std::nullopt;
                if (_dialog == FileDialog::OPEN)
                {
                    _path = full.string(); // a folder with libraries and flows can be opened as a whole
                }
                continue;
            }
            _path = full.string();
            chosen = double_click;
        }
        if (_browser.entries().empty() && !_browser.error().has_value())
        {
            mutedText("No folders and no flow or library files here");
        }
        ImGui::EndChild();
        if (enter.has_value())
        {
            goTo(*enter);
        }
        return chosen;
    }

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
    FileBrowser _browser;                   ///< The folder shown in the listing.
    std::string _address;                   ///< The text of the address bar.
    std::string _path;                      ///< The text of the path field.
    bool _open_requested{};                 ///< The dialog opens at the next draw.
};

} // namespace gfc::gui
