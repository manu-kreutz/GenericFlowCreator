module;

#include <imgui.h>

// The fixed panels around the editor view: the sidebar with the loaded flows and the problems, and the
// status bar.
export module gfc.gui.app:panels;

import std;
import gfc.core;
import gfc.editor;
import gfc.ui;
import gfc.ui.imgui;

export namespace gfc::gui {

/// Where the panels are, in screen coordinates.
struct PanelLayout
{
    ui::Rect sidebar;    ///< The sidebar on the left.
    ui::Rect canvas;     ///< The editor view.
    ui::Rect status_bar; ///< The status bar at the bottom.
};

/// Sizes of the panels.
struct PanelSizes
{
    float sidebar_width{};     ///< Width of the sidebar.
    float status_bar_height{}; ///< Height of the status bar.
};

/// @brief Splits the work area into sidebar, editor view and status bar.
/// @param[in] work   the area below the menu bar.
/// @param[in] sizes  the panel sizes; each is cut down to the work area.
/// @return the panel rectangles; they cover @p work without overlapping.
[[nodiscard]] PanelLayout panelLayout(const ui::Rect & work, PanelSizes sizes)
{
    const float status_height = std::clamp(sizes.status_bar_height, 0.0F, work.height());
    const float sidebar_width = std::clamp(sizes.sidebar_width, 0.0F, work.width());
    const float status_top = work.max.y - status_height;
    const float sidebar_right = work.min.x + sidebar_width;
    return {
        .sidebar = ui::Rect::fromCorners(work.min, { .x = sidebar_right, .y = status_top }),
        .canvas = ui::Rect::fromCorners({ .x = sidebar_right, .y = work.min.y }, { .x = work.max.x, .y = status_top }),
        .status_bar = ui::Rect::fromCorners({ .x = work.min.x, .y = status_top }, work.max),
    };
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
                                           | ImGuiWindowFlags_NoBringToFrontOnFocus;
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

/// @brief Lists the loaded flows; choosing one activates it.
/// @param[in,out] session  the editor session.
void flowList(editor::Session & session)
{
    ImGui::SeparatorText("Flows");
    const auto & flows = session.document().workspace().flows;
    if (flows.empty())
    {
        mutedText("No flow loaded");
        return;
    }
    const std::size_t active = session.document().activeIndex();
    for (const auto [index, flow] : std::views::enumerate(flows))
    {
        const auto position = static_cast<std::size_t>(index);
        // "##" appends the index to the ImGui id only, so that equal file names stay distinct.
        const std::string label = std::format("{}##flow{}", flow.first.filename().string(), position);
        if (ImGui::Selectable(label.c_str(), position == active) && position != active)
        {
            session.activateFlow(position);
        }
    }
}

/// @brief Lists one problem; choosing a problem of a node selects the node and moves the view to it.
/// @param[in,out] session  the editor session.
/// @param[in]     problem  the problem.
/// @param[in]     palette  the colours.
void problemRow(editor::Session & session, const editor::Problem & problem, const ui::Palette & palette)
{
    const std::string label = std::format("{}: {}", problem.source, problem.message);
    ImGui::PushStyleColor(ImGuiCol_Text, ui::imgui::toVec4(severityColor(problem.severity, palette)));
    ImGui::PushTextWrapPos(0.0F); // wrap at the right edge of the sidebar
    const bool chosen = ImGui::Selectable(label.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    if (chosen && problem.node.has_value())
    {
        session.focus(*problem.node);
    }
}

/// @brief Lists the problems of loading and evaluating.
/// @param[in,out] session  the editor session.
/// @param[in]     palette  the colours.
void problemList(editor::Session & session, const ui::Palette & palette)
{
    const std::vector<editor::Problem> problems = session.document().problems();
    const std::string heading = std::format("Problems ({})", problems.size());
    ImGui::SeparatorText(heading.c_str());
    if (problems.empty())
    {
        mutedText("None");
        return;
    }
    for (const auto [index, problem] : std::views::enumerate(problems))
    {
        ImGui::PushID(static_cast<int>(index));
        problemRow(session, problem, palette);
        ImGui::PopID();
    }
}

/// @brief Draws the sidebar.
/// @param[in,out] session  the editor session.
/// @param[in]     area     where the sidebar is.
/// @param[in]     palette  the colours.
void sidebar(editor::Session & session, const ui::Rect & area, const ui::Palette & palette)
{
    const FixedWindow window{ "sidebar", area };
    if (!window.visible())
    {
        return;
    }
    flowList(session);
    ImGui::Spacing();
    problemList(session, palette);
}

/// @brief Draws the status bar: the last notice on the left, zoom and frame rate on the right.
/// @param[in] session  the editor session.
/// @param[in] area     where the status bar is.
/// @param[in] context  the application services (frame rate).
/// @param[in] palette  the colours.
void statusBar(const editor::Session & session, const ui::Rect & area, const ui::AppContext & context, const ui::Palette & palette)
{
    const FixedWindow window{ "status_bar", area };
    if (!window.visible())
    {
        return;
    }
    const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    if (const auto & notice = session.notice(); notice.has_value())
    {
        const ImVec4 color = ui::imgui::toVec4(severityColor(notice->severity, palette));
        coloredText(notice->text, color);
    }
    constexpr float PERCENT = 100.0F;
    const float zoom = session.document().state().canvas.zoom() * PERCENT;
    const std::string figures = std::format("{:.0f} %   {:.0f} fps", zoom, context.framesPerSecond());
    const float width = ImGui::CalcTextSize(figures.c_str()).x;
    ImGui::SameLine(right_edge - width);
    mutedText(figures);
}

} // namespace gfc::gui
