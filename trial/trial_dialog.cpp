// Trial only: opens the file dialogs of Windows from the module, operates them with messages and checks the answers.
#include "gfc/windows.hpp"

#ifdef STUB
#    include "stub.hpp"
#else
import std;
import gfc.gui.app;
import gfc.gui.system_file_dialog;
#endif

namespace {
using gfc::gui::FileDialog;
using gfc::gui::FileRequest;
namespace fs = std::filesystem;

int failures = 0;

void check(bool ok, const std::string & what)
{
    std::cout << (ok ? "ok      " : "FAILED  ") << what << std::endl;
    failures += ok ? 0 : 1;
}

struct Windows
{
    std::vector<HWND> all;
};

BOOL CALLBACK collect(HWND window, LPARAM target)
{
    DWORD process = 0;
    ::GetWindowThreadProcessId(window, &process);
    char name[64]{};
    ::GetClassNameA(window, name, 64);
    if (process == ::GetCurrentProcessId() && ::IsWindowVisible(window) && std::string{ name } == "#32770")
    {
        reinterpret_cast<Windows *>(target)->all.push_back(window);
    }
    return TRUE;
}

std::vector<HWND> dialogs()
{
    Windows found;
    ::EnumWindows(collect, reinterpret_cast<LPARAM>(&found));
    return found.all;
}

BOOL CALLBACK findEdit(HWND window, LPARAM target)
{
    char name[64]{};
    ::GetClassNameA(window, name, 64);
    const int id = ::GetDlgCtrlID(::GetParent(window));
    const int own = ::GetDlgCtrlID(window);
    if (std::string{ name } == "Edit" && ::IsWindowVisible(window) && (id == 1148 || own == 1148 || own == 1001))
    {
        *reinterpret_cast<HWND *>(target) = window;
        return FALSE;
    }
    return TRUE;
}

struct Outcome
{
    std::optional<std::vector<fs::path>> paths;
    std::string error;
    bool owner_locked{};
    int frames{};
    std::size_t most_dialogs{};
};

// Shows the dialog in a thread, as the editor does, and works on the messages of the owner in this one.
Outcome run(FileRequest request, HWND owner, std::function<void(HWND, int, Outcome &)> act)
{
    request.window = std::bit_cast<std::uintptr_t>(owner);
    std::packaged_task<std::vector<fs::path>()> task{ [request]
                                                      {
                                                          return gfc::gui::systemFileDialog()(request);
                                                      } };
    auto answer = task.get_future();
    std::thread{ std::move(task) }.detach();
    Outcome outcome;
    int step = 0;
    const auto start = std::chrono::steady_clock::now();
    auto next = start + std::chrono::seconds{ 2 };
    while (answer.wait_for(std::chrono::milliseconds{ 10 }) != std::future_status::ready)
    {
        MSG message;
        while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            ::TranslateMessage(&message);
            ::DispatchMessageW(&message);
        }
        ++outcome.frames;
        const std::vector<HWND> open = dialogs();
        outcome.most_dialogs = std::max(outcome.most_dialogs, open.size());
        const auto now = std::chrono::steady_clock::now();
        if (!open.empty() && now > next)
        {
            outcome.owner_locked = outcome.owner_locked || ::IsWindowEnabled(owner) == 0;
            act(open.front(), step++, outcome);
            next = now + std::chrono::seconds{ 2 };
        }
        if (now - start > std::chrono::seconds{ 25 })
        {
            outcome.error = "timeout, dialogs open: " + std::to_string(open.size());
            for (int attempt = 0; attempt < 100 && !dialogs().empty(); ++attempt)
            {
                for (HWND window : dialogs())
                {
                    ::PostMessageW(window, WM_CLOSE, 0, 0);
                }
                while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
                {
                    ::DispatchMessageW(&message);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
            }
            return outcome;
        }
    }
    try
    {
        outcome.paths = answer.get();
    }
    catch (const std::exception & exception)
    {
        outcome.error = exception.what();
    }
    return outcome;
}

void press(HWND dialog, int button)
{
    ::PostMessageW(dialog, WM_COMMAND, static_cast<WPARAM>(button), 0);
}

BOOL CALLBACK describe(HWND window, LPARAM)
{
    char name[64]{};
    char title[128]{};
    ::GetClassNameA(window, name, 64);
    ::GetWindowTextA(window, title, 128);
    std::cout << "        " << name << " id " << ::GetDlgCtrlID(window) << " '" << title << "'" << std::endl;
    return TRUE;
}

BOOL CALLBACK pressPushButton(HWND window, LPARAM title)
{
    wchar_t text[128]{};
    wchar_t name[64]{};
    ::GetClassNameW(window, name, 64);
    ::GetWindowTextW(window, text, 128);
    if (std::wstring{ name } == L"Button" && std::wstring{ text } == reinterpret_cast<const wchar_t *>(title))
    {
        ::PostMessageW(window, BM_CLICK, 0, 0);
        return FALSE;
    }
    return TRUE;
}

// The question before a file is replaced is a dialog that belongs to the file dialog.
HWND question()
{
    for (HWND window : dialogs())
    {
        char owner[64]{};
        ::GetClassNameA(::GetWindow(window, GW_OWNER), owner, 64);
        if (std::string{ owner } == "#32770")
        {
            return window;
        }
    }
    return nullptr;
}

// Presses OK, answers the question with the button of the given title, and then cancels the file dialog.
void replace(HWND dialog, int step, const wchar_t * title)
{
    HWND asked = question();
    if (asked != nullptr)
    {
        if (step == 1)
        {
            std::cout << "        the question:" << std::endl;
            describe(asked, 0);
            ::EnumChildWindows(asked, describe, 0);
        }
        ::EnumChildWindows(asked, pressPushButton, reinterpret_cast<LPARAM>(title));
        return;
    }
    press(dialog, step == 0 ? IDOK : IDCANCEL);
}

void type(HWND dialog, const std::wstring & text)
{
    HWND edit = nullptr;
    ::EnumChildWindows(dialog, findEdit, reinterpret_cast<LPARAM>(&edit));
    if (edit == nullptr)
    {
        std::cout << "        no field for the name found" << std::endl;
        ::EnumChildWindows(dialog, describe, 0);
        return;
    }
    ::SendMessageW(edit, EM_SETSEL, 0, -1); // replaces the whole name, key by key
    for (const wchar_t character : text)
    {
        ::SendMessageW(edit, WM_CHAR, static_cast<WPARAM>(character), 1);
    }
}

std::string text(const Outcome & outcome)
{
    std::string result = " -> ";
    if (!outcome.paths.has_value())
    {
        return result + "error: " + outcome.error;
    }
    for (const fs::path & path : *outcome.paths)
    {
        result += "[" + path.string() + "]";
    }
    return result + " frames " + std::to_string(outcome.frames) + ", owner locked " + std::to_string(outcome.owner_locked) + ", dialogs "
           + std::to_string(outcome.most_dialogs);
}

bool is(const Outcome & outcome, const std::vector<fs::path> & expected)
{
    return outcome.paths == expected;
}
} // namespace

int main()
{
    ::SetConsoleOutputCP(CP_UTF8);
    const fs::path base = fs::canonical(fs::temp_directory_path()) / "gfc_trial";
    fs::remove_all(base);
    const fs::path folder = base / fs::path{ L"F\u00e4hre \u0416\u6f22" }; // names in other languages
    fs::create_directories(folder / "inner");
    const fs::path one = folder / fs::path{ L"b\u00fchne.json" };
    const fs::path two = folder / fs::path{ L"\u0437\u0430\u043b.json" };
    std::ofstream{ one } << "{}";
    std::ofstream{ two } << "{}";
    const fs::path before = fs::current_path();
    HWND owner =
        ::CreateWindowExW(0, L"STATIC", L"owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 900, 600, nullptr, nullptr, nullptr, nullptr);
    const FileRequest open{ .dialog = FileDialog::OPEN, .folder = folder, .file_name = "", .extensions = { ".json" }, .window = 0 };
    FileRequest pick = open;
    pick.dialog = FileDialog::OPEN_FOLDER;
    FileRequest save = open;
    save.dialog = FileDialog::SAVE_AS;

    const auto ok = [](HWND dialog, int, Outcome &)
    {
        press(dialog, IDOK);
    };
    const auto cancel = [](HWND dialog, int, Outcome &)
    {
        press(dialog, IDCANCEL);
    };

    Outcome result = run(open, owner, cancel);
    check(is(result, {}) && result.owner_locked, "open, cancelled" + text(result));
    check(::IsWindowEnabled(owner) != 0, "the owner can be used again");

    result = run(open,
                 owner,
                 [&](HWND dialog, int, Outcome &)
                 {
                     type(dialog, one.filename().wstring());
                     press(dialog, IDOK);
                 });
    check(is(result, { one }), "open one file" + text(result));

    result = run(open,
                 owner,
                 [&](HWND dialog, int, Outcome &)
                 {
                     type(dialog, L"\"" + one.filename().wstring() + L"\" \"" + two.filename().wstring() + L"\"");
                     press(dialog, IDOK);
                 });
    check(is(result, { one, two }) || is(result, { two, one }), "open two files" + text(result));

    result = run(pick, owner, ok);
    check(is(result, { folder }), "open the folder" + text(result));

    save.file_name = std::string{ reinterpret_cast<const char *>(u8"plan ü.json") };
    result = run(save, owner, ok);
    check(is(result, { folder / fs::path{ L"plan \u00fc.json" } }), "save under a new name" + text(result));

    result = run(save,
                 owner,
                 [&](HWND dialog, int, Outcome &)
                 {
                     type(dialog, L"without");
                     press(dialog, IDOK);
                 });
    check(is(result, { folder / "without.json" }), "save adds the extension" + text(result));

    save.file_name = "suggested";
    result = run(save, owner, ok);
    check(is(result, { folder / "suggested.json" }), "a suggested name without extension gets it" + text(result));

    save.file_name = std::string{ reinterpret_cast<const char *>(u8"b\u00fchne") };
    result = run(save,
                 owner,
                 [&](HWND dialog, int step, Outcome &)
                 {
                     replace(dialog, step, L"&Yes");
                 });
    check(result.most_dialogs == 2 && is(result, { one }), "asks when the name with the extension exists" + text(result));

    save.file_name = one.filename().string();
    result = run(save,
                 owner,
                 [&](HWND dialog, int step, Outcome &)
                 {
                     replace(dialog, step, L"&Yes");
                 });
    check(result.most_dialogs == 2 && is(result, { one }), "save asks before replacing: Yes" + text(result));

    result = run(save,
                 owner,
                 [&](HWND dialog, int step, Outcome &)
                 {
                     replace(dialog, step, L"&No");
                 });
    check(result.most_dialogs == 2 && is(result, {}), "save asks before replacing: No, then cancelled" + text(result));

    save.file_name = std::string{ reinterpret_cast<const char *>(u8"plan ü.json") };
    save.folder = base / "missing";
    result = run(save, owner, cancel);
    check(is(result, {}), "a folder that does not exist" + text(result));
    check(fs::current_path() == before, "the working directory stays");

    std::cout << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}
