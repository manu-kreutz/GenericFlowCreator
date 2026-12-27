module;

#include <imgui.h>

// Small type-safe helpers around Dear ImGui that several panels use.
export module gfc.gui.app:widgets;

import std;
import gfc.core;
import gfc.ui;
import gfc.ui.imgui;

export namespace gfc::gui {

/// @brief Shows text in a colour (the type-safe form of ImGui::TextColored, which takes a format string).
/// @param[in] text   the UTF-8 text.
/// @param[in] color  the colour.
void coloredText(std::string_view text, const ImVec4 & color)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(ui::imgui::beginOf(text), ui::imgui::endOf(text));
    ImGui::PopStyleColor();
}

/// @brief Shows secondary text in the style's disabled colour (the type-safe form of ImGui::TextDisabled).
/// @param[in] text  the UTF-8 text.
void mutedText(std::string_view text)
{
    coloredText(text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
}

/// @brief Shows wrapped text (the type-safe form of ImGui::TextWrapped).
/// @param[in] text  the UTF-8 text.
void wrappedText(std::string_view text)
{
    ImGui::PushTextWrapPos(0.0F); // wrap at the right edge of the window
    ImGui::TextUnformatted(ui::imgui::beginOf(text), ui::imgui::endOf(text));
    ImGui::PopTextWrapPos();
}

/// @brief Shows wrapped secondary text in the style's disabled colour.
/// @param[in] text  the UTF-8 text.
void wrappedMutedText(std::string_view text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    wrappedText(text);
    ImGui::PopStyleColor();
}

/// @brief Shows text that can be chosen, wrapped at the right edge of the window (ImGui::Selectable draws one line).
/// @param[in] id    the ImGui id; "##" starts an id that is not shown.
/// @param[in] text  the UTF-8 text, in the style's text colour; every line of it can be clicked.
/// @return true if the text was chosen in this frame.
[[nodiscard]] bool wrappedSelectable(const char * id, std::string_view text)
{
    const char * const begin = ui::imgui::beginOf(text);
    const char * const end = ui::imgui::endOf(text);
    const ImVec2 position = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ImGui::CalcTextSize(begin, end, false, width).y;
    const bool chosen = ImGui::Selectable(id, false, ImGuiSelectableFlags_None, { 0.0F, height }); // 0: the full width
    // Drawn after the selectable, whose highlight would cover the text otherwise.
    const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), position, color, begin, end, width);
    return chosen;
}

/// @brief Shows a tooltip with wrapped text while the last item is hovered.
/// @param[in] text  the UTF-8 text; nothing is shown if it is empty.
void itemTooltip(std::string_view text)
{
    if (text.empty() || !ImGui::BeginItemTooltip())
    {
        return;
    }
    constexpr float WIDTH_IN_EMS = 24.0F;
    ImGui::PushTextWrapPos(WIDTH_IN_EMS * ImGui::GetFontSize());
    ImGui::TextUnformatted(ui::imgui::beginOf(text), ui::imgui::endOf(text));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

/// @brief The colour of a severity.
/// @param[in] severity  the severity.
/// @param[in] palette   the colours.
/// @return muted text for INFO, the warning or error colour otherwise.
[[nodiscard]] constexpr ui::Color severityColor(core::Severity severity, const ui::Palette & palette) noexcept
{
    switch (severity)
    {
    case core::Severity::INFO:
        return palette.text_muted;
    case core::Severity::WARNING:
        return palette.warning;
    case core::Severity::ERROR:
        return palette.error;
    }
    std::unreachable();
}

/// An ImGui window fixed to a rectangle, without title, border or saved settings; ended when destroyed.
class FixedWindow
{
public:
    /// @brief Begins the window.
    /// @param[in] id     the ImGui window id.
    /// @param[in] area   where the window is, in screen coordinates.
    /// @param[in] extra  flags in addition to the fixed-window flags.
    FixedWindow(const char * id, const ui::Rect & area, ImGuiWindowFlags extra = ImGuiWindowFlags_None)
    {
        constexpr ImGuiWindowFlags FIXED = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
                                           | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking;
        ImGui::SetNextWindowPos(ui::imgui::toImVec(area.min));
        ImGui::SetNextWindowSize(ui::imgui::toImVec(area.size()));
        _visible = ImGui::Begin(id, nullptr, FIXED | extra);
    }

    FixedWindow(const FixedWindow &) = delete ("ends exactly one ImGui window");
    FixedWindow(FixedWindow &&) = delete ("ends exactly one ImGui window");
    FixedWindow & operator=(const FixedWindow &) = delete ("ends exactly one ImGui window");
    FixedWindow & operator=(FixedWindow &&) = delete ("ends exactly one ImGui window");

    /// @brief Ends the window (ImGui needs End even when Begin returned false).
    ~FixedWindow()
    {
        ImGui::End();
    }

    /// @brief Tells whether the window's content is drawn.
    /// @return false if ImGui skips the window (e.g. it is collapsed or clipped).
    [[nodiscard]] bool visible() const noexcept
    {
        return _visible;
    }

private:
    bool _visible{}; ///< Result of ImGui::Begin.
};

/// @brief Begins a dialog that asks the user a question and blocks the rest of the window, opening it if needed.
/// @param[in] id  the title and ImGui id of the dialog.
/// @return true if the dialog is drawn; then ImGui::EndPopup must follow.
[[nodiscard]] bool beginQuestion(const char * id)
{
    if (!ImGui::IsPopupOpen(id))
    {
        ImGui::OpenPopup(id);
    }
    constexpr ImGuiWindowFlags FLAGS = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    return ImGui::BeginPopupModal(id, nullptr, FLAGS);
}

} // namespace gfc::gui
