module;

#include <imgui.h>
#include <imgui_internal.h> // DockBuilder: the default layout (part of the docking branch's API)

// The dockspace (GUI-002): the panels are dockable windows in the area between the menu bar and the
// status bar. The user moves, tabs, splits and closes them; ImGui stores the arrangement in its layout
// file. Without a stored arrangement, and on View > Reset layout, the default layout is built from the
// panels' slots.
export module gfc.gui.app:dock;

import std;
import gfc.ui;
import gfc.ui.imgui;

import :widgets;
import :workbench;

export namespace gfc::gui {

/// Width of the left and right columns of the default layout, as a share of the dockspace width.
inline constexpr float SIDE_COLUMN_SHARE = 0.22F;
/// Height of the upper part of a column of the default layout, as a share of the column height.
inline constexpr float UPPER_PART_SHARE = 0.5F;

/// @brief The ImGui window name of a panel: its title, and its id after "###" so that the window (and
/// its place in the layout) stays the same when the title changes.
/// @param[in] panel  the panel.
/// @return e.g. "Problems###problems".
[[nodiscard]] std::string windowName(const PanelInfo & panel)
{
    return std::format("{}###{}", panel.title, panel.id);
}

/// The dock nodes of the default layout, one per slot.
struct DefaultDockNodes
{
    std::array<ImGuiID, DOCK_SLOT_COUNT> nodes{}; ///< By DockSlot.

    /// @brief The node of a slot.
    /// @param[in] slot  the slot.
    /// @return the dock node id.
    [[nodiscard]] ImGuiID of(DockSlot slot) const
    {
        return nodes.at(static_cast<std::size_t>(slot));
    }
};

/// @brief Splits a dockspace into the five slots of the default layout: a left and a right column, each
/// with an upper and a lower part, around the middle.
/// @param[in] dockspace  the dockspace node.
/// @param[in] size       its size in pixels.
/// @return the node of every slot.
[[nodiscard]] DefaultDockNodes splitDefaultLayout(ImGuiID dockspace, ui::Vec2 size)
{
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, ui::imgui::toImVec(size));
    ImGuiID center = dockspace;
    ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, SIDE_COLUMN_SHARE, nullptr, &center);
    // The right column takes the same width as the left one: its share of what is left is
    // SIDE / (1 − SIDE).
    const float right_share = SIDE_COLUMN_SHARE / (1.0F - SIDE_COLUMN_SHARE);
    ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, right_share, nullptr, &center);
    const ImGuiID left_bottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 1.0F - UPPER_PART_SHARE, nullptr, &left);
    const ImGuiID right_bottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 1.0F - UPPER_PART_SHARE, nullptr, &right);
    DefaultDockNodes result;
    result.nodes = { left, left_bottom, center, right, right_bottom };
    return result;
}

/// The dockspace between the menu bar and the status bar.
class Dockspace
{
public:
    static constexpr const char * DOCKSPACE_ID = "gfc_dockspace"; ///< ImGui id of the dockspace.

    /// @brief Asks for the default layout at the next draw.
    void resetLayout() noexcept
    {
        _reset = true;
    }

    /// @brief Draws the dockspace into an area; builds the default layout when none is stored or a reset
    /// was asked for.
    /// @param[in] area    where the dockspace is, in screen coordinates.
    /// @param[in] panels  the panels, for their default places.
    void draw(const ui::Rect & area, std::span<const PanelInfo> panels)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0.0F, 0.0F });
        const FixedWindow host{ "dock_host", area, ImGuiWindowFlags_NoBackground };
        ImGui::PopStyleVar();
        const ImGuiID dockspace = ImGui::GetID(DOCKSPACE_ID);
        if (std::exchange(_reset, false) || ImGui::DockBuilderGetNode(dockspace) == nullptr)
        {
            buildDefaultLayout(dockspace, area.size(), panels);
        }
        ImGui::DockSpace(dockspace, ImVec2{ 0.0F, 0.0F }, ImGuiDockNodeFlags_None);
    }

private:
    /// @brief Builds the default layout and docks every panel into its slot.
    /// @param[in] dockspace  the dockspace node.
    /// @param[in] size       its size in pixels.
    /// @param[in] panels     the panels.
    static void buildDefaultLayout(ImGuiID dockspace, ui::Vec2 size, std::span<const PanelInfo> panels)
    {
        const DefaultDockNodes nodes = splitDefaultLayout(dockspace, size);
        for (const PanelInfo & panel : panels)
        {
            ImGui::DockBuilderDockWindow(windowName(panel).c_str(), nodes.of(panel.slot));
        }
        ImGui::DockBuilderFinish(dockspace);
    }

    bool _reset{}; ///< Build the default layout at the next draw.
};

} // namespace gfc::gui
