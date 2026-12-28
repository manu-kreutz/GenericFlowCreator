module;

#include "gfc/contracts.hpp"

#include <imgui.h>

// File > Open, Open folder and Save as: the dialog of the system if the program has one, else the one GFC draws
// itself (:path_dialog), which also steps in when the system's cannot be shown (GUI-011).
export module gfc.gui.app:file_dialogs;

import std;
import gfc.core;
import gfc.editor;
import gfc.ui;

import :file_browser;
import :path_dialog;
import :system_dialog;
import :widgets;
import :workbench;

export namespace gfc::gui {

/// Title and ImGui id of the notice that is shown while a dialog of the system is open.
inline constexpr const char * SYSTEM_DIALOG_ID = "File dialog";

/// @brief The name suggested for saving the active flow.
/// @param[in] document  the open document.
/// @pre a flow is active.
/// @return the name of the flow's file, or a default name for a flow without one.
[[nodiscard]] std::string suggestedName(const editor::Document & document) GFC_PRE(document.hasFlow())
{
    if (!document.hasFile())
    {
        return std::string{ FileChooser::DEFAULT_FILE_NAME };
    }
    return document.path().filename().string();
}

/// @brief What the dialog of the system is asked for.
/// @param[in] dialog      which dialog.
/// @param[in] document    the open document: the dialog starts where its files are.
/// @param[in] extensions  the extensions of the supported files, with the dot.
/// @return the request, without the window.
[[nodiscard]] FileRequest fileRequest(FileDialog dialog, const editor::Document & document, const std::vector<std::string> & extensions)
{
    const bool save_flow = dialog == FileDialog::SAVE_AS && document.hasFlow();
    FileRequest request;
    request.dialog = dialog;
    request.folder = startFolder(document, save_flow);
    request.extensions = extensions;
    if (save_flow)
    {
        request.file_name = suggestedName(document);
    }
    return request;
}

/// The file dialogs of the editor.
class FileDialogs
{
public:
    /// @brief Creates the dialogs, without one of the system.
    /// @param[in] extensions  the extensions of the supported files, with the dot.
    explicit FileDialogs(std::vector<std::string> extensions) :
        _extensions(std::move(extensions)),
        _own(_extensions)
    {}

    /// @brief Sets the dialog of the system.
    /// @param[in] show  shows the dialog; empty: the system has none that GFC can use.
    void useSystem(ShowFileDialog show)
    {
        _show = std::move(show);
    }

    /// @brief Opens a dialog.
    /// @param[in] dialog   which dialog.
    /// @param[in] session  the editor session.
    /// @pre no dialog of the system is open.
    void show(FileDialog dialog, const editor::Session & session) GFC_PRE(!waiting())
    {
        if (!_show)
        {
            _own.show(dialog, session);
            return;
        }
        FileRequest request = fileRequest(dialog, session.document(), _extensions);
        request.window = std::bit_cast<std::uintptr_t>(ImGui::GetMainViewport()->PlatformHandleRaw);
        _dialog = dialog;
        _open.emplace(_show, std::move(request));
    }

    /// @brief Tells whether a dialog of the system is open. Until it is closed, nothing else may change the document.
    /// @return true while the user has not answered.
    [[nodiscard]] bool waiting() const noexcept
    {
        return _open.has_value();
    }

    /// @brief Draws GFC's own dialog, or a notice that locks the editor while one of the system is open, and opens
    /// or saves what was chosen.
    /// @param[in,out] bench  the workbench.
    /// @return when to call it again although nothing happens.
    [[nodiscard]] ui::FrameWait draw(Workbench & bench)
    {
        if (waiting())
        {
            const std::optional<FileAnswer> answer = notice();
            if (!answer.has_value())
            {
                return POLL_INTERVAL;
            }
            _open.reset();
            carryOut(bench, *answer);
        }
        _own.draw(bench);
        return std::nullopt;
    }

private:
    /// How often an open dialog of the system is asked for its answer.
    static constexpr std::chrono::milliseconds POLL_INTERVAL{ 50 };

    /// @brief Draws the notice.
    /// @return the answer of the dialog, which ends the notice; std::nullopt while it is open.
    [[nodiscard]] std::optional<FileAnswer> notice()
    {
        std::optional<FileAnswer> answer = _open->take();
        if (beginQuestion(SYSTEM_DIALOG_ID))
        {
            ImGui::TextUnformatted("Choose in the dialog of your system.");
            if (answer.has_value())
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        return answer;
    }

    /// @brief Opens or saves what was chosen. If the dialog could not be shown, GFC's own one opens.
    /// @param[in,out] bench   the workbench.
    /// @param[in]     answer  the answer.
    void carryOut(Workbench & bench, const FileAnswer & answer)
    {
        if (!answer.has_value())
        {
            log::warn("the file dialog of the system cannot be shown: {}", answer.error());
            _own.show(_dialog, bench.session());
            return;
        }
        if (answer->empty()) // cancelled
        {
            return;
        }
        if (_dialog != FileDialog::SAVE_AS)
        {
            bench.open(*answer);
        }
        else if (bench.session().document().hasFlow())
        {
            bench.session().saveAs(answer->front()); // the dialog has asked before replacing a file
        }
    }

    std::vector<std::string> _extensions; ///< Extensions of the supported files.
    PathDialog _own;                      ///< The dialog that GFC draws.
    ShowFileDialog _show;                 ///< Shows the dialog of the system; empty: there is none.
    FileDialog _dialog{};                 ///< What the dialog of the system chooses.
    std::optional<RunningDialog> _open;   ///< The open dialog of the system.
};

} // namespace gfc::gui
