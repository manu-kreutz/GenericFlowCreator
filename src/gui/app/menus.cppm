module;

#include <imgui.h>

// Menus and keyboard shortcuts, generated from the command registry: the main menus, the items of
// context menus and the shortcut handler all show and run the same commands, so a command added to the
// registry appears everywhere at once.
export module gfc.gui.app:menus;

import std;
import gfc.ui;

import :keys;
import :workbench;

export namespace gfc::gui {

/// @brief Shows a command as a menu item - label, current shortcut, check mark for toggles - disabled
/// while it cannot run, and runs it when chosen.
/// @param[in,out] bench    the workbench.
/// @param[in]     command  the command (a copy, so running it may change the registry).
void commandItem(Workbench & bench, const ui::Command<Workbench> & command)
{
    const std::optional<ui::Shortcut> shortcut = bench.commands().shortcut(command.info().id);
    const std::string keys = shortcut.has_value() ? ui::toString(*shortcut, ui::KEYBOARD_NAMES) : std::string{};
    const std::optional<bool> checked = command.checked(bench);
    const bool enabled = command.enabled(bench);
    if (ImGui::MenuItem(command.info().label.c_str(), keys.c_str(), checked.value_or(false), enabled))
    {
        bench.run(command);
    }
}

/// @brief Shows the registered commands with the given ids, e.g. in a context menu; unknown ids are
/// skipped.
/// @param[in,out] bench  the workbench.
/// @param[in]     ids    the command ids, in menu order.
void commandItems(Workbench & bench, std::span<const std::string_view> ids)
{
    for (const std::string_view id : ids)
    {
        const auto found = bench.commands().find(ui::CommandId{ std::string{ id } });
        if (found.has_value())
        {
            const ui::Command<Workbench> & command = *found;
            commandItem(bench, command);
        }
    }
}

/// @brief Draws the items of one main menu, with separators between its sections.
/// @param[in,out] bench  the workbench.
/// @param[in]     menu   the menu name.
void menuItems(Workbench & bench, std::string_view menu)
{
    const auto sections = bench.commands().sections(menu);
    for (const auto [index, section] : std::views::enumerate(sections))
    {
        if (index > 0)
        {
            ImGui::Separator();
        }
        for (const ui::Command<Workbench> & command : section)
        {
            commandItem(bench, command);
        }
    }
}

/// @brief Draws the "Open recent" submenu of the File menu: one item per recently opened path.
/// @param[in,out] bench  the workbench.
void recentMenu(Workbench & bench)
{
    const bool enabled = !bench.recent().empty() && bench.session().idle();
    if (!ImGui::BeginMenu("Open recent", enabled))
    {
        return;
    }
    const std::vector<std::filesystem::path> recent{ std::from_range, bench.recent() }; // opening changes the list
    for (const auto [index, path] : std::views::enumerate(recent))
    {
        // "##" adds the index to the ImGui id only, so that equal names stay distinct.
        const std::string label = std::format("{}##recent{}", path.string(), index);
        if (ImGui::MenuItem(label.c_str()))
        {
            const std::array paths{ path };
            bench.open(paths);
        }
    }
    ImGui::EndMenu();
}

/// @brief Draws every main menu of the registry, in the order of their first command. The File menu
/// also lists the recently opened paths.
/// @param[in,out] bench  the workbench.
void mainMenus(Workbench & bench)
{
    for (const std::string & menu : bench.commands().menus())
    {
        if (!ImGui::BeginMenu(menu.c_str()))
        {
            continue;
        }
        menuItems(bench, menu);
        if (menu == "File")
        {
            ImGui::Separator();
            recentMenu(bench);
        }
        ImGui::EndMenu();
    }
}

/// @brief Runs the commands whose shortcut was pressed this frame. Nothing runs while a text field has
/// the keyboard, a popup (menu, dialog) is open or a new shortcut is being recorded.
/// @param[in,out] bench  the workbench.
void runShortcuts(Workbench & bench)
{
    const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (ImGui::GetIO().WantTextInput || popup_open || bench.capturing().has_value())
    {
        return;
    }
    std::vector<ui::Command<Workbench>> pressed;
    for (const ui::Command<Workbench> & command : bench.commands().commands())
    {
        const std::optional<ui::Shortcut> shortcut = bench.commands().shortcut(command.info().id);
        if (shortcut.has_value() && ImGui::IsKeyChordPressed(chordOf(*shortcut)))
        {
            pressed.push_back(command);
        }
    }
    for (const ui::Command<Workbench> & command : pressed) // run after the loop: running may change the registry
    {
        bench.run(command);
    }
}

} // namespace gfc::gui
