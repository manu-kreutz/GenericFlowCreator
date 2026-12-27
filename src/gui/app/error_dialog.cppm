module;

#include "gfc/contracts.hpp"

#ifndef _WIN32
#    include <spawn.h>
#    include <sys/wait.h>
#    include <unistd.h>
#endif

#ifdef __APPLE__
#    include <crt_externs.h> // _NSGetEnviron: unistd.h of macOS does not declare environ
#endif

// An error message for somebody who started the program from the desktop and sees no terminal. The editor
// cannot draw the message itself, because it is needed exactly when there is no window or no graphics
// driver; so it is shown by a small program that desktops bring along. Windows has a function for it, which
// gfc.gui.desktop calls.
export module gfc.gui.app:error_dialog;

import std;

export namespace gfc::gui {

/// A program with its arguments; the first element is the program's name.
using ProgramCall = std::vector<std::string>;

/// @brief Builds a call from its parts.
/// @param[in] parts  the program's name and its arguments.
/// @return the call, which owns its texts.
[[nodiscard]] ProgramCall programCall(std::initializer_list<std::string_view> parts)
{
    return parts | std::ranges::to<ProgramCall>();
}

/// @brief The programs that can show an error message, in the order in which they are tried: the dialogs of
/// macOS, GNOME and KDE, a desktop notification, and the plain dialog of X11.
/// @param[in] title    the title of the dialog.
/// @param[in] message  the message as plain text.
/// @return the calls to try until one of the programs is installed.
[[nodiscard]] std::vector<ProgramCall> errorDialogCalls(const std::string & title, const std::string & message)
{
    const std::string title_option = "--title=" + title;
    const std::string text_option = "--text=" + message;
    const std::string one_text = title + ": " + message;
    // The texts are arguments of the script and not part of it, so nothing in them is run as code.
    constexpr std::string_view MACOS_DIALOG = "on run {heading, body}\ndisplay alert heading message body as critical\nend run";
    std::vector<ProgramCall> calls;
    calls.push_back(programCall({ "osascript", "-e", MACOS_DIALOG, title, message }));
    calls.push_back(programCall({ "zenity", "--error", "--no-markup", title_option, text_option }));
    calls.push_back(programCall({ "kdialog", "--title", title, "--error", message }));
    calls.push_back(programCall({ "notify-send", "--urgency=critical", title, message }));
    calls.push_back(programCall({ "xmessage", "-center", one_text }));
    return calls;
}

/// @brief Runs a program, found through PATH and without a shell, and waits until it ends.
/// @param[in] call  the program and its arguments.
/// @pre @p call is not empty.
/// @return true if the program was started; false if it is not installed or programs cannot be started here.
[[nodiscard]] bool runProgram(ProgramCall call) GFC_PRE(!call.empty())
{
#ifdef _WIN32
    static_cast<void>(call);
    return false;
#else
    const auto to_pointer = [](std::string & argument)
    {
        return argument.data();
    };
    std::vector<char *> arguments = call | std::views::transform(to_pointer) | std::ranges::to<std::vector>();
    arguments.push_back(nullptr); // the C interface takes a null-terminated array
#    ifdef __APPLE__
    char ** const environment = *::_NSGetEnviron();
#    else
    char ** const environment = ::environ;
#    endif
    pid_t process{};
    if (::posix_spawnp(&process, arguments.front(), nullptr, nullptr, arguments.data(), environment) != 0)
    {
        return false;
    }
    int status{}; // not used: whether the user closed the dialog or pressed OK makes no difference
    static_cast<void>(::waitpid(process, &status, 0));
    return true;
#endif
}

/// @brief Runs the first of the programs that is installed, and waits until it ends.
/// @param[in] calls  the calls in the order in which they are tried.
/// @return true if one of the programs was started.
bool runFirstInstalled(const std::vector<ProgramCall> & calls)
{
    return std::ranges::any_of(calls, runProgram);
}

} // namespace gfc::gui
