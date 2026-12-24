// The command line of the GUI: what the user asked for when starting the program. It is read before any
// window exists, so --help and --version also work without a display or a graphics driver.
export module gfc.gui.app:start_options;

import std;

export namespace gfc::gui {

/// Show the usage text.
struct ShowHelp
{
    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const ShowHelp &) const = default;
};

/// Show the version.
struct ShowVersion
{
    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const ShowVersion &) const = default;
};

/// Open the editor window.
struct OpenEditor
{
    std::vector<std::filesystem::path> paths;       ///< Files and folders to open (untrusted).
    std::optional<int> frame_limit{ std::nullopt }; ///< Quit after this many drawn frames (see FrameLimit); nullopt: run until closed.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const OpenEditor &) const = default;
};

/// What the user asked the program to do.
using StartCommand = std::variant<ShowHelp, ShowVersion, OpenEditor>;

/// Process exit code for a wrong command line, the same as that of gfc-cli.
inline constexpr int USAGE_ERROR_EXIT_CODE = 2;

/// Usage text printed for --help.
inline constexpr std::string_view START_USAGE{
    "Usage: GenericFlowCreator [--quit-after-frames N] [--] [PATH...]\n"
    "       GenericFlowCreator -h | --help | -v | --version\n"
    "\n"
    "Opens the node editor with the given library and flow files (folders are searched).\n"
    "\n"
    "Options:\n"
    "  --quit-after-frames N   Draw N frames, then quit; fails if no flow was opened or a file has errors\n"
    "  --                      Everything after it is a path, even if it starts with '-'\n"
    "\n"
    "Exit codes: 0 = closed normally, 1 = could not start or run, 2 = usage error.\n"
};

/// @brief Reads the number of frames of --quit-after-frames.
/// @param[in] text  the value of the option.
/// @return the number, or std::nullopt if the text is not a positive whole number.
[[nodiscard]] std::optional<int> parseFrameCount(std::string_view text)
{
    int frames{};
    const char * const end = std::to_address(text.end());
    const auto [rest, error] = std::from_chars(std::to_address(text.begin()), end, frames);
    if (error != std::errc{} || rest != end || frames <= 0)
    {
        return std::nullopt;
    }
    return frames;
}

/// @brief Parses the command line arguments. Help and version win over everything after them.
/// @param[in] args  the arguments without the program name.
/// @return what to do, or a description of the wrong argument.
[[nodiscard]] std::expected<StartCommand, std::string> parseStartArguments(std::span<const std::string_view> args)
{
    constexpr std::string_view FRAMES_OPTION = "--quit-after-frames";
    OpenEditor open;
    for (auto rest = args; !rest.empty(); rest = rest.subspan(1))
    {
        const std::string_view argument = rest.front();
        if (argument == "-h" || argument == "--help")
        {
            return ShowHelp{};
        }
        if (argument == "-v" || argument == "--version")
        {
            return ShowVersion{};
        }
        if (argument == "--")
        {
            open.paths.append_range(rest.subspan(1));
            break;
        }
        if (argument == FRAMES_OPTION)
        {
            rest = rest.subspan(1);
            open.frame_limit = rest.empty() ? std::nullopt : parseFrameCount(rest.front());
            if (!open.frame_limit.has_value())
            {
                return std::unexpected{ std::format("'{}' needs a positive number", FRAMES_OPTION) };
            }
            continue;
        }
        if (argument.starts_with('-'))
        {
            return std::unexpected{ std::format("unknown option '{}'", argument) };
        }
        open.paths.emplace_back(argument);
    }
    return open;
}

} // namespace gfc::gui
