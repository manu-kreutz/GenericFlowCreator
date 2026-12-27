module;

#include <imgui.h>

// The keyboard shortcuts panel: every command with its shortcut, generated from the command registry.
// Clicking a shortcut records a new one from the next key the user presses (see recordShortcut); the
// change is kept in the settings.
export module gfc.gui.app:shortcuts_panel;

import std;
import gfc.ui;
import gfc.ui.imgui;

import :keys;
import :panel;
import :widgets;
import :workbench;

export namespace gfc::gui {

/// The keyboard shortcuts panel.
class ShortcutsPanel
{
public:
    /// @brief The presentation.
    /// @return "Keyboard shortcuts", hidden until chosen in the View menu.
    [[nodiscard]] static PanelInfo info()
    {
        return {
            .id = "shortcuts",
            .title = "Keyboard shortcuts",
            .slot = DockSlot::RIGHT,
            .start = PanelStart::HIDDEN,
            .padding = PanelPadding::NORMAL,
        };
    }

    /// @brief Lists the commands with their shortcuts.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours.
    static void draw(Workbench & bench, const ui::Palette & palette)
    {
        if (ImGui::Button("Reset all"))
        {
            bench.resetShortcuts();
        }
        if (!bench.captureError().empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::imgui::toVec4(palette.error));
            wrappedText(bench.captureError());
            ImGui::PopStyleColor();
        }
        constexpr int COLUMNS = 3;
        if (!ImGui::BeginTable("shortcuts", COLUMNS, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        {
            return;
        }
        const std::vector<ui::Command<Workbench>> commands{ std::from_range, bench.commands().commands() };
        for (const ui::Command<Workbench> & command : commands)
        {
            row(bench, command.info());
        }
        ImGui::EndTable();
    }

private:
    /// @brief Shows one command: label, shortcut button and a button to remove the shortcut.
    /// @param[in,out] bench  the workbench.
    /// @param[in]     info   the command.
    static void row(Workbench & bench, const ui::CommandInfo & info)
    {
        ImGui::PushID(info.id.get().c_str());
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(info.label.c_str());
        itemTooltip(std::format("{} ({})", info.id.get(), info.menu.empty() ? "no menu" : info.menu));
        ImGui::TableNextColumn();
        const bool waiting = bench.capturing() == info.id;
        const std::optional<ui::Shortcut> shortcut = bench.commands().shortcut(info.id);
        const auto text_of = [](ui::Shortcut keys)
        {
            return ui::toString(keys, ui::KEYBOARD_NAMES);
        };
        const std::string label = waiting ? std::string{ "Press keys (Esc: cancel)" } : shortcut.transform(text_of).value_or("-");
        if (ImGui::Button(label.c_str()) && !waiting)
        {
            bench.startCapture(info.id);
        }
        ImGui::TableNextColumn();
        ImGui::BeginDisabled(!shortcut.has_value());
        if (ImGui::SmallButton("Clear"))
        {
            static_cast<void>(bench.bindShortcut(info.id, std::nullopt)); // removing a shortcut never clashes
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
};

static_assert(Panel<ShortcutsPanel>);

/// @brief Records the keys pressed this frame as the new shortcut of the command waiting for one (see
/// Workbench::recordCapture). Runs every frame, whether the shortcuts panel is in front or not.
/// @param[in,out] bench  the workbench.
/// @return true if a command was waiting for keys: the keys of this frame are taken, no shortcut may run.
bool recordShortcut(Workbench & bench)
{
    if (!bench.capturing().has_value())
    {
        return false;
    }
    if (const std::optional<ui::Shortcut> pressed = pressedShortcut(); pressed.has_value())
    {
        bench.recordCapture(*pressed);
    }
    return true;
}

} // namespace gfc::gui
