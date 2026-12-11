#include <cstdio>  // std::fputs, stderr (no-throw error output)
#include <cstdlib> // EXIT_SUCCESS, EXIT_FAILURE (macros are not exported by the std module)

import std;
import gfc.core;
import gfc.data;
import gfc.gui.app;
import gfc.gui.settings;
import gfc.io.json;
import gfc.ui;
import gfc.ui.glfw;
import gfc.ui.imgui;
import gfc.ui.vulkan;

namespace {

/// @brief The paths given on the command line (everything after the program name).
/// @param[in] arguments  the command line arguments.
/// @return the paths to open; untrusted input (GUI-006).
[[nodiscard]] std::vector<std::filesystem::path> pathsOf(std::span<char *> arguments)
{
    const auto to_path = [](const char * argument)
    {
        return std::filesystem::path{ argument };
    };
    return arguments | std::views::drop(1) | std::views::transform(to_path) | std::ranges::to<std::vector>();
}

/// Where the GUI keeps the user's settings and its panel layout.
struct ConfigFiles
{
    std::optional<std::filesystem::path> settings; ///< The settings file; nullopt: not stored.
    std::filesystem::path layout;                  ///< ImGui's layout file; empty: not stored.
};

/// @brief Finds the configuration files in the user's configuration folder (see gfc::gui::configDirectory).
/// @return the files; none if no configuration folder is known.
[[nodiscard]] ConfigFiles configFiles()
{
    const auto directory = gfc::gui::configDirectory(gfc::gui::readConfigEnvironment());
    if (!directory.has_value())
    {
        gfc::log::warn("no configuration folder known: settings and layout are not stored");
        return {};
    }
    std::error_code error;
    std::filesystem::create_directories(*directory, error); // ImGui writes the layout file but no folder
    return { .settings = *directory / "settings.json", .layout = *directory / "layout.ini" };
}

/// @brief Reads the user's settings, logging what had to be skipped.
/// @param[in] files    the configuration files.
/// @param[in] formats  the supported file formats.
/// @return the settings and where to write them.
[[nodiscard]] gfc::gui::SettingsStore readSettings(const ConfigFiles & files, const gfc::data::FormatSet & formats)
{
    if (!files.settings.has_value())
    {
        return {};
    }
    gfc::gui::LoadedSettings loaded = gfc::gui::loadSettings(*files.settings, formats);
    for (const std::string & warning : loaded.warnings)
    {
        gfc::log::warn("settings: {}", warning);
    }
    return { .settings = std::move(loaded.settings), .file = files.settings };
}

/// @brief Builds the backends, pushes the editor layer and runs the main loop until the window closes.
/// @param[in] paths  files and folders to open at the start.
void runGui(std::vector<std::filesystem::path> paths)
{
    namespace ui = gfc::ui;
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
    ui::imgui::GlfwVulkanBackend backend{ platform, renderer, ui::imgui::BackendSpec{ .settings_file = files.layout } };
    gfc::log::info("GUI backend: {}", backend.description());

    ui::Application application{ backend };
    gfc::data::FormatSet formats{ { gfc::io::json::format() } };
    gfc::gui::SettingsStore store = readSettings(files, formats);
    // The custom title bar is as tall as the chrome metrics say, in pixels of the current display scale.
    const float caption_height = backend.chrome().caption_height * backend.scale();
    application.emplaceLayer<gfc::gui::EditorLayer>(std::move(formats), std::move(paths), caption_height, std::move(store));
    application.run(backend);
}

} // namespace

/// @brief Entry point and composition root of the GUI: backends and file formats are chosen here (ARC-008).
/// @param[in] argc  number of command line arguments, including the program name.
/// @param[in] argv  the command line arguments: files and folders to open.
/// @return the process exit code.
int main(int argc, char * argv[])
{
    try
    {
        namespace build_info = gfc::core::build_info;
        gfc::log::info("{} {} started", build_info::PROJECT_NAME, build_info::VERSION);
        const std::span arguments{ argv, static_cast<std::size_t>(argc) };
        runGui(pathsOf(arguments));
        gfc::log::info("{} stopped", build_info::PROJECT_NAME);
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
