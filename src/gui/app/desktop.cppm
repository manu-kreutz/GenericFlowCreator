module;

#include <cstdio>  // std::fputs, stderr (no-throw error output)
#include <cstdlib> // EXIT_SUCCESS, EXIT_FAILURE (macros are not exported by the std module)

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

/// @brief Builds the backends, pushes the editor layer and runs the main loop until the window closes.
/// @param[in] paths    files and folders to open at the start; untrusted input (GUI-006).
/// @param[in] formats  the supported file formats.
void runEditor(std::vector<std::filesystem::path> paths, data::FormatSet formats)
{
    const ui::glfw::Library library;
    ui::glfw::Platform platform{ ui::glfw::WindowSpec{} };
    const std::vector<const char *> extensions = ui::glfw::Platform::vulkanExtensions();
    const auto create_surface = [&platform](auto instance)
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
    application.emplaceLayer<EditorLayer>(std::move(formats), std::move(paths), caption_height, std::move(store));
    application.run(backend);
}

export {
    /// @brief Entry point of the GUI: opens the window with the files and folders given on the command line
    /// and turns any escaping exception into an error exit code.
    /// @param[in] argv     the arguments as passed to `main` (including the program name).
    /// @param[in] formats  the supported file formats.
    /// @return the process exit code.
    [[nodiscard]] int runMain(std::span<char * const> argv, const data::FormatSet & formats) noexcept
    {
        try
        {
            log::info("{} {} started", core::build_info::PROJECT_NAME, core::build_info::VERSION);
            const auto to_path = [](const char * argument)
            {
                return std::filesystem::path{ argument };
            };
            std::vector<std::filesystem::path> paths =
                argv | std::views::drop(1) | std::views::transform(to_path) | std::ranges::to<std::vector>();
            runEditor(std::move(paths), formats);
            log::info("{} stopped", core::build_info::PROJECT_NAME);
            return EXIT_SUCCESS;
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
