module;

#include "gfc/windows.hpp"

#ifdef _WIN32
#    include <objbase.h>
#    include <shobjidl.h>
#endif

// The file dialog of the operating system (GUI-012): that of Windows. GFC uses none of Linux and macOS yet; the editor
// then draws its own. Part of the executable only: a dialog needs a desktop and a user, so it is not unit-tested and
// not counted by the coverage gate; what the editor does with its answer is (gfc.gui.app:file_dialogs).
export module gfc.gui.system_file_dialog;

import std;
import gfc.gui.app;

namespace gfc::gui {

#ifdef _WIN32

/// @brief Throws if a function of Windows failed.
/// @param[in] result  the result of the function.
/// @param[in] step    what was tried, for the message.
/// @throws std::runtime_error if @p result says that it failed.
void require(HRESULT result, std::string_view step)
{
    if (FAILED(result))
    {
        throw std::runtime_error{ std::format("{} failed with 0x{:08X}", step, static_cast<std::uint32_t>(result)) };
    }
}

/// Prepares the calling thread for the components of Windows, to which its file dialog belongs.
class ComponentThread
{
public:
    /// @brief Prepares the thread.
    /// @throws std::runtime_error if Windows refuses it.
    ComponentThread()
    {
        require(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE), "CoInitializeEx");
    }

    ComponentThread(const ComponentThread &) = delete ("ends exactly one CoInitializeEx");
    ComponentThread(ComponentThread &&) = delete ("ends exactly one CoInitializeEx");
    ComponentThread & operator=(const ComponentThread &) = delete ("ends exactly one CoInitializeEx");
    ComponentThread & operator=(ComponentThread &&) = delete ("ends exactly one CoInitializeEx");

    /// @brief Undoes the preparation.
    ~ComponentThread()
    {
        ::CoUninitialize();
    }
};

/// Gives an object of Windows back.
struct ReleaseObject
{
    /// @brief Gives the object back.
    /// @param[in] object  the object.
    void operator()(IUnknown * object) const noexcept
    {
        object->Release();
    }
};

/// An object of Windows that is given back when it is destroyed.
template<typename Interface>
using Object = std::unique_ptr<Interface, ReleaseObject>;

/// @brief Takes over the object that a function of Windows creates.
/// @tparam Interface  the interface of the object.
/// @param[in] step    what is tried, for the message.
/// @param[in] create  the function; it gets the address for the object and returns the result.
/// @return the object.
/// @throws std::runtime_error if the function fails.
template<typename Interface>
[[nodiscard]] Object<Interface> objectOf(std::string_view step, const std::invocable<Interface **> auto & create)
{
    Interface * object{};
    require(create(&object), step);
    return Object<Interface>{ object };
}

/// @brief The address that functions of Windows want for an object of any interface.
/// @tparam Interface  the interface of the object.
/// @param[in] object  where the object is to be put.
/// @return the same address.
template<typename Interface>
[[nodiscard]] void ** untyped(Interface ** object) noexcept
{
    return reinterpret_cast<void **>(object); // the signature of every function that creates an object
}

/// @brief The path of a chosen file or folder.
/// @param[in] item  the file or folder.
/// @return the path.
/// @throws std::runtime_error if it is not in the file system.
[[nodiscard]] std::filesystem::path pathOf(IShellItem & item)
{
    wchar_t * name{};
    require(item.GetDisplayName(SIGDN_FILESYSPATH, &name), "GetDisplayName");
    const std::unique_ptr<wchar_t, decltype(&::CoTaskMemFree)> owner{ name, &::CoTaskMemFree };
    return std::filesystem::path{ name };
}

/// @brief The options of the dialog in addition to those Windows sets, which include the question before a file is
/// replaced and, to open, that the files exist.
/// @param[in] dialog  what is to be chosen.
/// @return the options.
[[nodiscard]] FILEOPENDIALOGOPTIONS optionsFor(FileDialog dialog) noexcept
{
    // Only what has a path, and the working directory stays as it is.
    constexpr FILEOPENDIALOGOPTIONS ALWAYS = FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
    switch (dialog)
    {
    case FileDialog::OPEN:
        return ALWAYS | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST;
    case FileDialog::OPEN_FOLDER:
        return ALWAYS | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST;
    case FileDialog::SAVE_AS:
        return ALWAYS | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST;
    }
    std::unreachable();
}

/// @brief Lets the dialog show only the supported files, and add the extension to a name typed without one.
/// @param[in,out] dialog      the dialog.
/// @param[in]     extensions  the extensions, with the dot.
/// @throws std::runtime_error if Windows refuses it.
void setFileTypes(IFileDialog & dialog, const std::vector<std::string> & extensions)
{
    if (extensions.empty())
    {
        return;
    }
    const auto pattern = [](const std::string & extension)
    {
        return L"*" + std::filesystem::path{ extension }.wstring();
    };
    const std::wstring patterns =
        extensions | std::views::transform(pattern) | std::views::join_with(L';') | std::ranges::to<std::wstring>();
    const COMDLG_FILTERSPEC types{ .pszName = L"Libraries and flows", .pszSpec = patterns.c_str() };
    require(dialog.SetFileTypes(1, &types), "SetFileTypes");
    const std::wstring first = std::filesystem::path{ extensions.front() }.wstring().substr(1); // without the dot
    require(dialog.SetDefaultExtension(first.c_str()), "SetDefaultExtension");
}

/// @brief Lets the dialog start in a folder. If there is no such folder, Windows chooses one.
/// @param[in,out] dialog  the dialog.
/// @param[in]     folder  the folder.
void setFolder(IFileDialog & dialog, const std::filesystem::path & folder)
{
    std::error_code error;
    const std::filesystem::path full = std::filesystem::absolute(folder, error).lexically_normal().make_preferred();
    IShellItem * item{};
    if (error || FAILED(::SHCreateItemFromParsingName(full.c_str(), nullptr, IID_IShellItem, untyped(&item))))
    {
        return;
    }
    const Object<IShellItem> owner{ item };
    static_cast<void>(dialog.SetFolder(item));
}

/// @brief The files or the folder chosen in a dialog that opens something.
/// @param[in] dialog  the closed dialog.
/// @return the paths.
/// @throws std::runtime_error if Windows does not tell them.
[[nodiscard]] std::vector<std::filesystem::path> openedPaths(IFileDialog & dialog)
{
    const auto as_open_dialog = [&dialog](IFileOpenDialog ** result)
    {
        return dialog.QueryInterface(IID_IFileOpenDialog, untyped(result));
    };
    const Object<IFileOpenDialog> open = objectOf<IFileOpenDialog>("QueryInterface", as_open_dialog);
    const auto get_results = [&open](IShellItemArray ** result)
    {
        return open->GetResults(result);
    };
    const Object<IShellItemArray> items = objectOf<IShellItemArray>("GetResults", get_results);
    DWORD count{};
    require(items->GetCount(&count), "GetCount");
    std::vector<std::filesystem::path> paths;
    for (const DWORD index : std::views::iota(DWORD{ 0 }, count))
    {
        const auto get_item = [&items, index](IShellItem ** result)
        {
            return items->GetItemAt(index, result);
        };
        paths.push_back(pathOf(*objectOf<IShellItem>("GetItemAt", get_item)));
    }
    return paths;
}

/// @brief Shows the file dialog of Windows and waits until the user closes it (see ShowFileDialog).
/// @param[in] request  what to choose.
/// @return the chosen paths; none if the user cancelled.
/// @throws std::runtime_error if the dialog cannot be shown.
[[nodiscard]] std::vector<std::filesystem::path> showWindowsDialog(const FileRequest & request)
{
    const ComponentThread thread;
    const bool saving = request.dialog == FileDialog::SAVE_AS;
    const auto create = [saving](IFileDialog ** result)
    {
        const CLSID & kind = saving ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
        return ::CoCreateInstance(kind, nullptr, CLSCTX_INPROC_SERVER, IID_IFileDialog, untyped(result));
    };
    const Object<IFileDialog> dialog = objectOf<IFileDialog>("CoCreateInstance", create);

    FILEOPENDIALOGOPTIONS options{};
    require(dialog->GetOptions(&options), "GetOptions");
    require(dialog->SetOptions(options | optionsFor(request.dialog)), "SetOptions");
    if (request.dialog != FileDialog::OPEN_FOLDER)
    {
        setFileTypes(*dialog, request.extensions);
    }
    if (saving)
    {
        require(dialog->SetFileName(std::filesystem::path{ request.file_name }.c_str()), "SetFileName");
    }
    setFolder(*dialog, request.folder);

    // The dialog locks its owner, the editor's window, and stays in front of it.
    const HRESULT shown = dialog->Show(std::bit_cast<HWND>(request.window));
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        return {};
    }
    require(shown, "Show");
    if (!saving)
    {
        return openedPaths(*dialog);
    }
    const auto get_result = [&dialog](IShellItem ** result)
    {
        return dialog->GetResult(result);
    };
    return { pathOf(*objectOf<IShellItem>("GetResult", get_result)) };
}

#endif

export {
    /// @brief The file dialog of the system this program runs on.
    /// @return shows the dialog; empty where GFC uses none of the system.
    [[nodiscard]] ShowFileDialog systemFileDialog()
    {
#ifdef _WIN32
        return showWindowsDialog;
#else
        return {};
#endif
    }

} // export

} // namespace gfc::gui
