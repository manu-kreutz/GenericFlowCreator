// The file dialog of the operating system, as the editor sees it: what to choose, and a dialog that runs in a
// thread of its own while the editor goes on drawing and storing unsaved changes (GUI-011). Which system has
// one is not known here: the program passes a function that shows it (gfc.gui.system_file_dialog), tests pass
// their own.
export module gfc.gui.app:system_dialog;

import std;

import :workbench;

export namespace gfc::gui {

/// What a file dialog of the system is asked for.
struct FileRequest
{
    FileDialog dialog{ FileDialog::OPEN }; ///< What is to be chosen.
    std::filesystem::path folder;          ///< The folder to start in.
    std::string file_name;                 ///< The suggested name when saving; empty otherwise.
    std::vector<std::string> extensions;   ///< The extensions of the supported files, with the dot.
    std::uintptr_t window{};               ///< The handle of the editor's window in the system; 0: unknown.
};

/// Shows a file dialog of the system and waits until the user closes it. Called in a thread of its own.
/// Returns the chosen paths, none if the user cancelled. Before a file is replaced, the dialog has asked the
/// user. Throws a std::exception if the dialog cannot be shown.
using ShowFileDialog = std::function<std::vector<std::filesystem::path>(const FileRequest &)>;

/// The answer of a file dialog: the chosen paths (none: cancelled), or why it could not be shown.
using FileAnswer = std::expected<std::vector<std::filesystem::path>, std::string>;

/// A file dialog of the system that is open. When this object is destroyed first, the dialog's answer is dropped.
class RunningDialog
{
public:
    /// @brief Opens the dialog.
    /// @param[in] show     shows the dialog.
    /// @param[in] request  what to choose.
    /// @throws std::system_error if no thread can be started.
    RunningDialog(ShowFileDialog show, FileRequest request)
    {
        std::packaged_task<std::vector<std::filesystem::path>()> task{ [show = std::move(show), request = std::move(request)]
                                                                       {
                                                                           return show(request);
                                                                       } };
        _answer = task.get_future();
        // Detached, as nobody can end it but the user: waiting for it would keep a failing program from ending.
        std::thread{ std::move(task) }.detach();
    }

    /// @brief The answer, once the user closed the dialog or it failed.
    /// @return the answer, once; std::nullopt while the dialog is open and after the answer was taken.
    [[nodiscard]] std::optional<FileAnswer> take()
    {
        if (!_answer.valid() || _answer.wait_for(std::chrono::seconds{ 0 }) != std::future_status::ready)
        {
            return std::nullopt;
        }
        try
        {
            return _answer.get();
        }
        catch (const std::exception & exception)
        {
            return std::unexpected{ std::string{ exception.what() } };
        }
    }

private:
    std::future<std::vector<std::filesystem::path>> _answer; ///< Set by the dialog's thread.
};

} // namespace gfc::gui
