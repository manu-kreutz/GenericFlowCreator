module;

#include "gfc/windows.hpp"

#include <cstdio>  // std::fputs, stderr (no-throw error output)
#include <cstdlib> // EXIT_SUCCESS, EXIT_FAILURE (macros are not exported by the std module)

#ifdef _WIN32
#    include <io.h> // _fileno
#else
#    include <unistd.h> // isatty
#endif

// The desktop application: wires the editor layer of gfc.gui.app to the GLFW + Vulkan backends
// (ARC-005, GUI-007) and to the files in the user's configuration folder, then runs the main loop.
// Part of the executable only: it needs a window and a GPU, so it is not unit-tested and not counted
// by the coverage gate; everything it calls is.
export module gfc.gui.desktop;

import std;
import gfc.core;
import gfc.data;
import gfc.gui.app;
import gfc.gui.settings;
import gfc.gui.system_file_dialog;
import gfc.ui;
import gfc.ui.glfw;
import gfc.ui.imgui;
import gfc.ui.vulkan;

namespace gfc::gui {

/// Where the GUI keeps the user's settings and its panel layout.
struct ConfigFiles
{
    std::optional<std::filesystem::path> settings; ///< The settings file; nullopt: not stored.
    std::filesystem::path layout;                  ///< ImGui's layout file; empty: not stored.
    std::optional<std::filesystem::path> recovery; ///< Folder for unsaved changes; nullopt: not stored.
};

/// @brief Finds the configuration files in the user's configuration folder (see configDirectory).
/// @return the files; none if no configuration folder is known.
[[nodiscard]] ConfigFiles configFiles()
{
    const auto directory = configDirectory(readConfigEnvironment());
    if (!directory.has_value())
    {
        log::warn("no configuration folder known: settings, layout and unsaved changes are not stored");
        return {};
    }
    std::error_code error;
    std::filesystem::create_directories(*directory, error); // ImGui writes the layout file but no folder
    return { .settings = *directory / "settings.json", .layout = *directory / "layout.ini", .recovery = *directory / "recovery" };
}

/// @brief Reads the user's settings, logging what had to be skipped, and names the folder for unsaved changes.
/// @param[in] files    the configuration files.
/// @param[in] formats  the supported file formats.
/// @return the settings and where to write them.
[[nodiscard]] SettingsStore readSettings(const ConfigFiles & files, const data::FormatSet & formats)
{
    if (!files.settings.has_value())
    {
        return {};
    }
    LoadedSettings loaded = loadSettings(*files.settings, formats);
    for (const std::string & warning : loaded.warnings)
    {
        log::warn("settings: {}", warning);
    }
    return { .settings = std::move(loaded.settings), .file = files.settings, .recovery = files.recovery };
}

/// @brief Runs the main loop until the window closes.
/// @param[in,out] application  the application with the editor layer.
/// @param[in,out] backend      the backend.
/// @param[in,out] editor       the editor layer, whose unsaved changes are stored if an error ends the loop.
/// @throws std::runtime_error if an error ends the loop; its message tells what became of the unsaved changes.
void runMainLoop(ui::Application & application, ui::imgui::GlfwVulkanBackend & backend, EditorLayer & editor)
{
    try
    {
        application.run(backend);
    }
    catch (const std::exception & error)
    {
        throw std::runtime_error{ unexpectedEndMessage(error.what(), editor.storeChanges()) };
    }
}

/// @brief Builds the backends, pushes the editor layer and runs the main loop until the window closes.
/// @param[in] start    files and folders to open, untrusted input (GUI-006), and when to quit.
/// @param[in] formats  the supported file formats.
/// @throws std::runtime_error if the window or the renderer cannot be created, or if a run with a frame limit
/// did not open the files.
void runEditor(OpenEditor start, data::FormatSet formats)
{
    const ui::glfw::Library library;
    ui::glfw::Platform platform{ ui::glfw::WindowSpec{} };
    const std::vector<const char *> extensions = ui::glfw::Platform::vulkanExtensions();
    const auto create_surface = [&platform](auto instance) // the renderer keeps it, but not longer than the platform lives
    {
        return platform.createSurface(instance);
    };
    const ui::vulkan::RendererSpec renderer_spec{};
    ui::vulkan::Renderer renderer{ extensions, create_surface, platform.framebufferSize(), renderer_spec };
    const ConfigFiles files = configFiles();
    const ui::imgui::BackendSpec backend_spec{ .settings_file = files.layout };
    ui::imgui::GlfwVulkanBackend backend{ platform, renderer, backend_spec };
    log::info("GUI backend: {}", backend.description());

    ui::Application application{ backend };
    SettingsStore store = readSettings(files, formats);
    // The custom title bar is as tall as the chrome metrics say, in pixels of the current display scale.
    const float caption_height = backend.chrome().caption_height * backend.scale();
    auto & editor = application.emplaceLayer<EditorLayer>(std::move(formats), std::move(start.paths), caption_height, std::move(store));
    editor.useSystemDialog(systemFileDialog());
    if (!start.frame_limit.has_value())
    {
        runMainLoop(application, backend, editor);
        return;
    }
    application.emplaceOverlay<FrameLimit>(*start.frame_limit);
    runMainLoop(application, backend, editor);
    if (const auto result = checkOpened(editor.session().document()); !result.has_value())
    {
        throw std::runtime_error{ result.error() };
    }
}

/// @brief Connects the outputs to the terminal in which the program was started. Needed only on Windows, where a
/// program of the desktop starts without them; an output that was redirected to a file or a pipe stays as it is.
void connectToTerminal()
{
#ifdef _WIN32
    const auto missing = [](std::FILE * stream)
    {
        return ::_fileno(stream) < 0;
    };
    if ((!missing(stdout) && !missing(stderr)) || ::AttachConsole(ATTACH_PARENT_PROCESS) == 0)
    {
        return;
    }
    for (std::FILE * const stream : { stdout, stderr })
    {
        if (missing(stream))
        {
            static_cast<void>(std::freopen("CONOUT$", "w", stream));
        }
    }
#endif
}

/// @brief Tells whether an error needs a dialog: there is a desktop, but no terminal to read the error in.
/// @return true if the program was probably started from the desktop.
[[nodiscard]] bool startedFromDesktop()
{
#ifdef _WIN32
    return ::_fileno(stderr) < 0; // see connectToTerminal
#elifdef __APPLE__
    // Every Mac has a desktop. A program started from a terminal gets TERM, also if its output is redirected.
    return ::isatty(STDERR_FILENO) == 0 && !core::getEnvVariable(core::EnvVarName{ "TERM" }).has_value();
#else
    const core::EnvVarName x11_display{ "DISPLAY" };
    const core::EnvVarName wayland_display{ "WAYLAND_DISPLAY" };
    const bool desktop = core::getEnvVariable(x11_display).has_value() || core::getEnvVariable(wayland_display).has_value();
    return desktop && ::isatty(STDERR_FILENO) == 0;
#endif
}

/// @brief Shows an error in a dialog and waits until the user closes it.
/// @param[in] title    the title of the dialog.
/// @param[in] message  the message as plain text.
void showErrorDialog(const std::string & title, const std::string & message)
{
#ifdef _WIN32
    const auto wide = [](const std::string & text)
    {
        const int size = static_cast<int>(text.size());
        std::wstring result(static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0)), L'\0');
        static_cast<void>(::MultiByteToWideChar(CP_UTF8, 0, text.data(), size, result.data(), static_cast<int>(result.size())));
        return result;
    };
    ::MessageBoxW(nullptr, wide(message).c_str(), wide(title).c_str(), MB_OK | MB_ICONERROR);
#else
    runFirstInstalled(errorDialogCalls(title, message));
#endif
}

/// @brief Reports why the program ends: in the log, on the error output and, if nobody sees that, in a dialog.
/// @param[in] reason      the reason as plain text.
/// @param[in] unattended  true for a run without a user, in which a dialog would wait forever.
void reportFatalError(const std::string & reason, bool unattended)
{
    const std::string program{ core::build_info::PROJECT_NAME };
    log::error("fatal error: {}", reason);
    std::println(std::cerr, "{}: fatal error: {}", program, reason);
    if (!unattended && startedFromDesktop())
    {
        showErrorDialog(program, reason);
    }
}

/// @brief Opens the editor and reports the error if one ends it.
/// @param[in] start    what to open.
/// @param[in] formats  the supported file formats.
/// @return the process exit code.
[[nodiscard]] int openEditor(const OpenEditor & start, const data::FormatSet & formats)
{
    log::info("{} {} started", core::build_info::PROJECT_NAME, core::build_info::VERSION);
    try
    {
        runEditor(start, formats);
    }
    catch (const std::exception & exception)
    {
        reportFatalError(exception.what(), start.frame_limit.has_value());
        return EXIT_FAILURE;
    }
    log::info("{} stopped", core::build_info::PROJECT_NAME);
    return EXIT_SUCCESS;
}

/// @brief Carries out what the command line asks for.
/// @param[in] args     the arguments without the program name.
/// @param[in] formats  the supported file formats.
/// @return the process exit code.
[[nodiscard]] int runCommand(std::span<const std::string_view> args, const data::FormatSet & formats)
{
    const auto command = parseStartArguments(args);
    if (!command.has_value())
    {
        std::print(std::cerr, "{}: {}\n\n{}", core::build_info::PROJECT_NAME, command.error(), START_USAGE);
        return USAGE_ERROR_EXIT_CODE;
    }
    if (std::holds_alternative<ShowHelp>(*command))
    {
        std::print(std::cout, "{}", START_USAGE);
        return EXIT_SUCCESS;
    }
    if (std::holds_alternative<ShowVersion>(*command))
    {
        std::println(std::cout, "{} {}", core::build_info::PROJECT_NAME, core::build_info::VERSION);
        return EXIT_SUCCESS;
    }
    return openEditor(std::get<OpenEditor>(*command), formats);
}

export {
    /// @brief Entry point of the GUI: carries out the command line, which normally opens the window, and turns
    /// any escaping exception into an error exit code.
    /// @param[in] argv     the arguments as passed to `main` (including the program name).
    /// @param[in] formats  the supported file formats.
    /// @return the process exit code.
    [[nodiscard]] int runMain(std::span<char * const> argv, const data::FormatSet & formats) noexcept
    {
        try
        {
            connectToTerminal();
            const auto to_view = [](const char * argument)
            {
                return std::string_view{ argument };
            };
            const auto args = argv | std::views::drop(1) | std::views::transform(to_view) | std::ranges::to<std::vector>();
            return runCommand(args, formats);
        }
        catch (const std::exception & exception)
        {
            static_cast<void>(std::fputs("fatal error: ", stderr));
            static_cast<void>(std::fputs(exception.what(), stderr));
            static_cast<void>(std::fputs("\n", stderr));
        }
        catch (...)
        {
            static_cast<void>(std::fputs("fatal error: unknown exception\n", stderr));
        }
        return EXIT_FAILURE;
    }

} // export

} // namespace gfc::gui
