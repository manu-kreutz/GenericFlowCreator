#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.data;
import gfc.gui.settings;
import gfc.io.json;
import gfc.ui;

namespace {

using gfc::data::Value;
using gfc::gui::ConfigEnvironment;
using gfc::gui::Settings;

/// @brief The supported file formats, as in the GUI's main.cpp.
/// @return JSON only.
[[nodiscard]] gfc::data::FormatSet formats()
{
    return gfc::data::FormatSet{ { gfc::io::json::format() } };
}

/// @brief Parses a JSON text.
/// @param[in] text  the JSON text.
/// @return the document.
[[nodiscard]] Value json(std::string_view text)
{
    return gfc::io::json::format().parse(text, "test").value();
}

/// @brief Settings that differ from the defaults in every member.
/// @return the settings.
[[nodiscard]] Settings changedSettings()
{
    Settings settings;
    settings.theme = gfc::ui::ThemeKind::LIGHT;
    settings.recent = { "/data/b.json", "/data/a" };
    settings.panels = { { "flows", false }, { "inspector", true } };
    const gfc::ui::Shortcut redo{ .key = gfc::ui::Key::Z, .modifiers = { .ctrl = true, .shift = true, .alt = false } };
    settings.shortcuts = { { "edit.redo", redo }, { "edit.delete", std::nullopt } };
    return settings;
}

/// A fresh temporary folder named after the running test, removed at the end of the test.
class TemporaryFolder
{
public:
    /// @brief Creates the folder (empty).
    TemporaryFolder() :
        _path(std::filesystem::temp_directory_path()
              / std::format("gfc_settings_test_{}", ::testing::UnitTest::GetInstance()->current_test_info()->name()))
    {
        std::filesystem::remove_all(_path);
        std::filesystem::create_directories(_path);
    }

    TemporaryFolder(const TemporaryFolder &) = delete ("owns the folder");
    TemporaryFolder(TemporaryFolder &&) = delete ("owns the folder");
    TemporaryFolder & operator=(const TemporaryFolder &) = delete ("owns the folder");
    TemporaryFolder & operator=(TemporaryFolder &&) = delete ("owns the folder");

    /// @brief Removes the folder.
    ~TemporaryFolder()
    {
        std::error_code ignored;
        std::filesystem::remove_all(_path, ignored);
    }

    /// @brief The folder.
    /// @return its path.
    [[nodiscard]] const std::filesystem::path & path() const noexcept
    {
        return _path;
    }

private:
    std::filesystem::path _path; ///< The folder.
};

TEST(Settings, KeepsTheMostRecentPathsFirstAndOnce)
{
    std::vector<std::filesystem::path> recent{ "a", "b" };

    recent = gfc::gui::withRecent(recent, "b");
    EXPECT_EQ(recent, (std::vector<std::filesystem::path>{ "b", "a" }));

    for (std::size_t index = 0; index < Settings::MAX_RECENT + 2; ++index)
    {
        recent = gfc::gui::withRecent(recent, std::format("file_{}", index));
    }
    EXPECT_EQ(recent.size(), Settings::MAX_RECENT);
    EXPECT_EQ(recent.front(), std::format("file_{}", Settings::MAX_RECENT + 1));
}

TEST(Settings, RoundTripThroughADocument)
{
    const Settings settings = changedSettings();

    const gfc::gui::LoadedSettings loaded = gfc::gui::decodeSettings(gfc::gui::encodeSettings(settings));

    EXPECT_EQ(loaded.settings, settings);
    EXPECT_TRUE(loaded.warnings.empty());
}

TEST(Settings, AreDefaultsForAnEmptyDocument)
{
    const gfc::gui::LoadedSettings loaded = gfc::gui::decodeSettings(json(R"({ "version": 1 })"));

    EXPECT_EQ(loaded.settings, Settings{});
    EXPECT_TRUE(loaded.warnings.empty());
}

TEST(Settings, SkipWhatCannotBeReadAndKeepTheRest)
{
    const Value document = json(R"({
        "version": 7,
        "theme": "purple",
        "recent_files": [ "/ok", 3, "", "/ok" ],
        "panels": { "flows": false, "problems": "yes", "": true },
        "shortcuts": { "edit.undo": "Ctrl+U", "edit.redo": "Hyper+Z", "edit.delete": null, "file.save": 5 }
    })");

    const gfc::gui::LoadedSettings loaded = gfc::gui::decodeSettings(document);

    EXPECT_EQ(loaded.settings.theme, gfc::ui::ThemeKind::DARK);
    EXPECT_EQ(loaded.settings.recent, std::vector<std::filesystem::path>{ "/ok" });
    EXPECT_EQ(loaded.settings.panels, (std::map<std::string, bool, std::less<>>{ { "flows", false } }));
    ASSERT_EQ(loaded.settings.shortcuts.size(), 2U);
    EXPECT_EQ(loaded.settings.shortcuts.at("edit.undo"), gfc::ui::parseShortcut("Ctrl+U").value());
    EXPECT_EQ(loaded.settings.shortcuts.at("edit.delete"), std::nullopt);
    EXPECT_EQ(loaded.warnings.size(), 8U);
}

TEST(Settings, SkipNamesAndPathsThatAreTooLongOrNoUtf8)
{
    const std::string not_utf8{ "\xFF" };
    const std::string long_name(gfc::gui::detail::MAX_NAME_LENGTH + 1, 'p');
    const std::string long_path(gfc::gui::detail::MAX_PATH_LENGTH + 1, 'f');
    const gfc::data::Array recent{ Value{ long_path }, Value{ not_utf8 }, Value{ std::string{ "/ok" } } };
    const Value document = gfc::data::object({
        { .key = "version", .value = Value{ 1.0 } },
        { .key = "recent_files", .value = Value{ recent } },
        {
            .key = "panels",
            .value = gfc::data::object({ { .key = long_name, .value = Value{ true } }, { .key = not_utf8, .value = Value{ true } } }),
        },
    });

    const gfc::gui::LoadedSettings loaded = gfc::gui::decodeSettings(document);

    EXPECT_EQ(loaded.settings.recent, std::vector<std::filesystem::path>{ "/ok" });
    EXPECT_TRUE(loaded.settings.panels.empty());
    EXPECT_EQ(loaded.warnings.size(), 4U);
}

TEST(Settings, IgnoreMembersOfTheWrongType)
{
    const Value document = json(R"({ "version": 1, "recent_files": {}, "panels": [], "shortcuts": "none" })");

    const gfc::gui::LoadedSettings loaded = gfc::gui::decodeSettings(document);

    EXPECT_EQ(loaded.settings, Settings{});
    EXPECT_EQ(loaded.warnings.size(), 3U);
    EXPECT_EQ(gfc::gui::decodeSettings(json("[]")).warnings.size(), 1U);
}

TEST(Settings, FindTheConfigurationFolder)
{
    const std::string app{ gfc::core::build_info::PROJECT_NAME };
    ConfigEnvironment environment{ .config_path = "/portable", .xdg_config_home = "/xdg", .app_data = "/roaming", .home = "/home/user" };

    EXPECT_EQ(gfc::gui::configDirectory(environment), std::filesystem::path{ "/portable" });
    environment.config_path = "";
    EXPECT_EQ(gfc::gui::configDirectory(environment), std::filesystem::path{ "/xdg" } / app);
    environment.xdg_config_home.reset();
    EXPECT_EQ(gfc::gui::configDirectory(environment), std::filesystem::path{ "/roaming" } / app);
    environment.app_data.reset();
    EXPECT_EQ(gfc::gui::configDirectory(environment), std::filesystem::path{ "/home/user/.config" } / app);
    environment.home.reset();
    EXPECT_EQ(gfc::gui::configDirectory(environment), std::nullopt);
    EXPECT_NO_FATAL_FAILURE(static_cast<void>(gfc::gui::readConfigEnvironment()));
}

TEST(Settings, AreSavedAndLoadedAgain)
{
    const TemporaryFolder folder;
    const std::filesystem::path file = folder.path() / "nested" / "settings.json";

    ASSERT_TRUE(gfc::gui::saveSettings(file, formats(), changedSettings()).has_value());
    const gfc::gui::LoadedSettings loaded = gfc::gui::loadSettings(file, formats());

    EXPECT_EQ(loaded.settings, changedSettings());
    EXPECT_TRUE(loaded.warnings.empty());
}

TEST(Settings, StartFromTheDefaultsWithoutAFile)
{
    const TemporaryFolder folder;

    const gfc::gui::LoadedSettings loaded = gfc::gui::loadSettings(folder.path() / "settings.json", formats());

    EXPECT_EQ(loaded.settings, Settings{});
    EXPECT_TRUE(loaded.warnings.empty());
}

TEST(Settings, ReportFilesThatCannotBeReadOrWritten)
{
    const TemporaryFolder folder;
    const std::filesystem::path broken = folder.path() / "settings.json";
    std::ofstream{ broken } << "{ not json";
    const std::filesystem::path unknown = folder.path() / "settings.ini";
    std::ofstream{ unknown } << "theme=dark";
    std::filesystem::create_directory(folder.path() / "folder.json");

    EXPECT_EQ(gfc::gui::loadSettings(broken, formats()).warnings.size(), 1U);
    EXPECT_EQ(gfc::gui::loadSettings(unknown, formats()).warnings.size(), 1U);
    EXPECT_EQ(gfc::gui::loadSettings(folder.path() / "folder.json", formats()).warnings.size(), 1U);
    EXPECT_FALSE(gfc::gui::saveSettings(unknown, formats(), {}).has_value());
    EXPECT_FALSE(gfc::gui::saveSettings(folder.path() / "settings.json" / "x.json", formats(), {}).has_value());
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::gui::saveSettings({}, formats(), {})));
}

TEST(Settings, SkipFilesThatAreTooLarge)
{
    const TemporaryFolder folder;
    const std::filesystem::path huge = folder.path() / "settings.json";
    std::ofstream{ huge } << R"({ "version": 1, "theme": "light" })" << std::string(gfc::gui::detail::MAX_FILE_SIZE, ' ');

    const gfc::gui::LoadedSettings loaded = gfc::gui::loadSettings(huge, formats());

    EXPECT_EQ(loaded.settings, Settings{});
    ASSERT_EQ(loaded.warnings.size(), 1U);
    EXPECT_TRUE(loaded.warnings.front().contains("larger than"));
}

} // namespace
