module;

#include "gfc/contracts.hpp"

// The user's GUI settings: theme, recently opened files, visible panels and changed shortcuts. They are
// stored as a document of gfc.data in the user's configuration folder, next to the dock layout of the UI
// library. The settings file is untrusted input (GUI-006): whatever cannot be read is skipped with a
// warning and the rest is used, so a damaged or hand-edited file never stops the application.
export module gfc.gui.settings;

import std;
import gfc.core;
import gfc.data;
import gfc.ui;

export namespace gfc::gui {

/// The user's GUI settings.
struct Settings
{
    static constexpr std::size_t MAX_RECENT = 10; ///< Most recently opened paths kept.

    ui::ThemeKind theme{ ui::ThemeKind::DARK };                                ///< Colour theme.
    std::vector<std::filesystem::path> recent;                                 ///< Opened paths, most recent first.
    std::map<std::string, bool, std::less<>> panels;                           ///< Panel visibility by panel id.
    std::map<std::string, std::optional<ui::Shortcut>, std::less<>> shortcuts; ///< Changed shortcuts by command id; nullopt: none.

    /// @brief Compares all members.
    /// @return true if both are equal.
    [[nodiscard]] bool operator==(const Settings &) const = default;
};

/// @brief Records an opened path as the most recent one: it moves to the front, appears only once, and the
/// list keeps at most Settings::MAX_RECENT paths.
/// @param[in] recent  the paths, most recent first.
/// @param[in] opened  the path just opened.
/// @return the updated list.
[[nodiscard]] std::vector<std::filesystem::path> withRecent(std::vector<std::filesystem::path> recent, const std::filesystem::path & opened)
{
    std::erase(recent, opened);
    recent.insert(recent.begin(), opened);
    if (recent.size() > Settings::MAX_RECENT)
    {
        recent.resize(Settings::MAX_RECENT);
    }
    return recent;
}

/// Settings read from a document, with what had to be skipped.
struct LoadedSettings
{
    Settings settings;                 ///< What could be read; defaults for the rest.
    std::vector<std::string> warnings; ///< One line per skipped entry, e.g. for the log.
};

namespace detail {

inline constexpr int SETTINGS_VERSION = 1;                 ///< Version of the settings document written.
inline constexpr std::size_t MAX_NAME_LENGTH = 64;         ///< Longest panel or command id read.
inline constexpr std::size_t MAX_PATH_LENGTH = 4096;       ///< Longest path read.
inline constexpr std::uintmax_t MAX_FILE_SIZE = 1U << 20U; ///< Largest settings file read (1 MiB): real ones have a few KiB.
inline constexpr std::size_t MAX_ENTRIES = 256;            ///< Most panels or shortcuts read.
inline constexpr std::string_view THEME_DARK = "dark";     ///< Value of "theme" for the dark theme.
inline constexpr std::string_view THEME_LIGHT = "light";   ///< Value of "theme" for the light theme.

/// @brief Checks a name from the settings file.
/// @param[in] name  a panel or command id.
/// @return true if it is short, non-empty UTF-8.
[[nodiscard]] bool validName(std::string_view name) noexcept
{
    return !name.empty() && name.size() <= MAX_NAME_LENGTH && core::isUtf8(name);
}

/// @brief Reads the theme.
/// @param[in]     value     the "theme" member.
/// @param[in,out] loaded    the settings read so far.
void readTheme(const data::Value & value, LoadedSettings & loaded)
{
    const core::OptionalRef<std::string> text = value.asString();
    if (text.has_value() && *text == THEME_DARK)
    {
        loaded.settings.theme = ui::ThemeKind::DARK;
        return;
    }
    if (text.has_value() && *text == THEME_LIGHT)
    {
        loaded.settings.theme = ui::ThemeKind::LIGHT;
        return;
    }
    loaded.warnings.emplace_back(R"(theme: expected "dark" or "light")");
}

/// @brief Reads the recently opened paths.
/// @param[in]     value   the "recent_files" member.
/// @param[in,out] loaded  the settings read so far.
void readRecent(const data::Value & value, LoadedSettings & loaded)
{
    const core::OptionalRef<data::Array> paths = value.asArray();
    if (!paths.has_value())
    {
        loaded.warnings.emplace_back("recent_files: expected an array of paths");
        return;
    }
    for (const data::Value & entry : *paths | std::views::take(Settings::MAX_RECENT))
    {
        const core::OptionalRef<std::string> text = entry.asString();
        const bool valid = text.has_value() && !text->empty() && text->size() <= MAX_PATH_LENGTH && core::isUtf8(*text);
        if (!valid)
        {
            loaded.warnings.emplace_back("recent_files: skipped an entry that is no path");
            continue;
        }
        const std::filesystem::path path{ *text };
        if (!std::ranges::contains(loaded.settings.recent, path))
        {
            loaded.settings.recent.push_back(path);
        }
    }
}

/// @brief Reads the panel visibility.
/// @param[in]     value   the "panels" member.
/// @param[in,out] loaded  the settings read so far.
void readPanels(const data::Value & value, LoadedSettings & loaded)
{
    const core::OptionalRef<data::Object> panels = value.asObject();
    if (!panels.has_value())
    {
        loaded.warnings.emplace_back("panels: expected an object of panel ids and true or false");
        return;
    }
    for (const data::Member & member : *panels | std::views::take(MAX_ENTRIES))
    {
        const std::optional<bool> visible = member.value.asBool();
        if (!validName(member.key) || !visible.has_value())
        {
            loaded.warnings.emplace_back("panels: skipped an entry that is no panel id with true or false");
            continue;
        }
        loaded.settings.panels.insert_or_assign(member.key, *visible);
    }
}

/// @brief Reads one changed shortcut.
/// @param[in] value  the shortcut text, or null for none.
/// @return the shortcut (nullopt: none), or why it cannot be read.
[[nodiscard]] std::expected<std::optional<ui::Shortcut>, std::string> readShortcut(const data::Value & value)
{
    if (value.isNull())
    {
        return std::optional<ui::Shortcut>{};
    }
    const core::OptionalRef<std::string> text = value.asString();
    if (!text.has_value())
    {
        return std::unexpected{ std::string{ "expected a shortcut such as \"Ctrl+S\" or null" } };
    }
    const auto some = [](ui::Shortcut shortcut)
    {
        return std::optional{ shortcut };
    };
    return ui::parseShortcut(*text).transform(some);
}

/// @brief Reads the changed shortcuts.
/// @param[in]     value   the "shortcuts" member.
/// @param[in,out] loaded  the settings read so far.
void readShortcuts(const data::Value & value, LoadedSettings & loaded)
{
    const core::OptionalRef<data::Object> shortcuts = value.asObject();
    if (!shortcuts.has_value())
    {
        loaded.warnings.emplace_back("shortcuts: expected an object of command ids and shortcuts");
        return;
    }
    for (const data::Member & member : *shortcuts | std::views::take(MAX_ENTRIES))
    {
        if (!validName(member.key))
        {
            loaded.warnings.emplace_back("shortcuts: skipped an entry without a valid command id");
            continue;
        }
        auto shortcut = readShortcut(member.value);
        if (!shortcut.has_value())
        {
            loaded.warnings.push_back(std::format("shortcuts.{}: {}", member.key, shortcut.error()));
            continue;
        }
        loaded.settings.shortcuts.insert_or_assign(member.key, *shortcut);
    }
}

/// @brief Checks the version of a settings document.
/// @param[in]     document  the document.
/// @param[in,out] loaded    the settings read so far (a warning for an unknown version).
void checkVersion(const data::Value & document, LoadedSettings & loaded)
{
    const std::optional<double> version = document.find("version").and_then(&data::Value::asNumber);
    if (version != static_cast<double>(SETTINGS_VERSION))
    {
        loaded.warnings.push_back(std::format("version: expected {}; reading what is known", SETTINGS_VERSION));
    }
}

} // namespace detail

/// @brief Reads settings from a document (GUI-006: never fails; see LoadedSettings).
/// @param[in] document  the parsed settings file.
/// @return the settings and what was skipped.
[[nodiscard]] LoadedSettings decodeSettings(const data::Value & document)
{
    LoadedSettings loaded;
    if (!document.asObject().has_value())
    {
        loaded.warnings.emplace_back("expected an object; using the default settings");
        return loaded;
    }
    detail::checkVersion(document, loaded);
    using Reader = void (*)(const data::Value &, LoadedSettings &);
    constexpr std::array<std::pair<std::string_view, Reader>, 4> READERS{
        {
            { "theme", &detail::readTheme },
            { "recent_files", &detail::readRecent },
            { "panels", &detail::readPanels },
            { "shortcuts", &detail::readShortcuts },
        },
    };
    for (const auto & [key, read] : READERS)
    {
        if (const core::OptionalRef<data::Value> member = document.find(key); member.has_value())
        {
            read(*member, loaded);
        }
    }
    return loaded;
}

/// @brief Writes settings into a document.
/// @param[in] settings  the settings.
/// @return the document; decodeSettings reads it back unchanged.
[[nodiscard]] data::Value encodeSettings(const Settings & settings)
{
    const auto path_text = [](const std::filesystem::path & path)
    {
        return data::Value{ path.string() };
    };
    const auto panel = [](const auto & entry)
    {
        return data::Member{ .key = entry.first, .value = data::Value{ entry.second } };
    };
    const auto shortcut_text = [](const std::optional<ui::Shortcut> & shortcut)
    {
        return shortcut.has_value() ? data::Value{ ui::toString(*shortcut) } : data::Value{};
    };
    const auto shortcut = [&shortcut_text](const auto & entry)
    {
        return data::Member{ .key = entry.first, .value = shortcut_text(entry.second) };
    };
    const std::string_view theme = settings.theme == ui::ThemeKind::LIGHT ? detail::THEME_LIGHT : detail::THEME_DARK;
    return data::object({
        { .key = "version", .value = data::Value{ static_cast<double>(detail::SETTINGS_VERSION) } },
        { .key = "theme", .value = data::Value{ std::string{ theme } } },
        {
            .key = "recent_files",
            .value = data::Value{ settings.recent | std::views::transform(path_text) | std::ranges::to<data::Array>() },
        },
        { .key = "panels", .value = data::Value{ settings.panels | std::views::transform(panel) | std::ranges::to<data::Object>() } },
        {
            .key = "shortcuts",
            .value = data::Value{ settings.shortcuts | std::views::transform(shortcut) | std::ranges::to<data::Object>() },
        },
    });
}

/// The environment variables that locate the configuration folder.
struct ConfigEnvironment
{
    std::optional<std::string> config_path;     ///< GFC_CONFIG_PATH: the folder itself (e.g. for tests or portable installs).
    std::optional<std::string> xdg_config_home; ///< XDG_CONFIG_HOME (Linux, BSD).
    std::optional<std::string> app_data;        ///< APPDATA (Windows).
    std::optional<std::string> home;            ///< HOME (Linux, macOS).
};

/// @brief Reads the environment variables that locate the configuration folder.
/// @return their values.
[[nodiscard]] ConfigEnvironment readConfigEnvironment()
{
    const auto read = [](std::string_view name)
    {
        return core::getEnvVariable(core::EnvVarName{ std::string{ name } });
    };
    return {
        .config_path = read("GFC_CONFIG_PATH"),
        .xdg_config_home = read("XDG_CONFIG_HOME"),
        .app_data = read("APPDATA"),
        .home = read("HOME"),
    };
}

/// @brief Finds the folder for the settings: GFC_CONFIG_PATH, else the platform's configuration folder
/// with a subfolder for the application. Empty variables count as unset.
/// @param[in] environment  the environment variables.
/// @return the folder, or std::nullopt if none is known (the settings are then not stored).
[[nodiscard]] std::optional<std::filesystem::path> configDirectory(const ConfigEnvironment & environment)
{
    constexpr std::string_view APPLICATION_FOLDER = core::build_info::PROJECT_NAME;
    const auto set = [](const std::optional<std::string> & value)
    {
        return value.has_value() && !value->empty();
    };
    if (set(environment.config_path))
    {
        return std::filesystem::path{ *environment.config_path };
    }
    if (set(environment.xdg_config_home))
    {
        return std::filesystem::path{ *environment.xdg_config_home } / APPLICATION_FOLDER;
    }
    if (set(environment.app_data))
    {
        return std::filesystem::path{ *environment.app_data } / APPLICATION_FOLDER;
    }
    if (set(environment.home))
    {
        return std::filesystem::path{ *environment.home } / ".config" / APPLICATION_FOLDER;
    }
    return std::nullopt;
}

/// @brief Reads the settings file. A missing file gives the default settings without warnings; a file
/// that cannot be read or parsed, or is larger than detail::MAX_FILE_SIZE, gives the defaults and a
/// warning (GUI-006).
/// @param[in] path     the settings file.
/// @param[in] formats  the supported file formats.
/// @return the settings and what was skipped.
[[nodiscard]] LoadedSettings loadSettings(const std::filesystem::path & path, const data::FormatSet & formats)
{
    std::error_code error;
    if (!std::filesystem::exists(path, error))
    {
        return {};
    }
    const auto format = formats.forPath(path);
    if (!format.has_value() || !std::filesystem::is_regular_file(path, error))
    {
        return { .settings = {}, .warnings = { std::format("{}: cannot be read", path.string()) } };
    }
    if (const std::uintmax_t size = std::filesystem::file_size(path, error); error || size > detail::MAX_FILE_SIZE)
    {
        return { .settings = {}, .warnings = { std::format("{}: larger than {} bytes, not read", path.string(), detail::MAX_FILE_SIZE) } };
    }
    std::ifstream file{ path, std::ios::binary };
    const std::string text{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    const auto document = format->parse(text, path.string());
    if (!document.has_value())
    {
        return { .settings = {}, .warnings = { core::format(document.error()) } };
    }
    return decodeSettings(*document);
}

/// @brief Writes the settings file, creating its folder if needed.
/// @param[in] path      the settings file; its extension selects the format.
/// @param[in] formats   the supported file formats.
/// @param[in] settings  the settings.
/// @return nothing, or why the file could not be written.
[[nodiscard]] std::expected<void, std::string>
    saveSettings(const std::filesystem::path & path, const data::FormatSet & formats, const Settings & settings) GFC_PRE(!path.empty())
{
    const auto format = formats.forPath(path);
    if (!format.has_value())
    {
        return std::unexpected{ std::format("{}: unsupported file extension", path.string()) };
    }
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file{ path, std::ios::binary | std::ios::trunc };
    file << format->write(encodeSettings(settings));
    file.close();
    if (!file)
    {
        return std::unexpected{ std::format("{}: cannot be written", path.string()) };
    }
    return {};
}

} // namespace gfc::gui
