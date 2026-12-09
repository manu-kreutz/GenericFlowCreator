module;

#include "gfc/contracts.hpp"

/// Window chrome of a window with a custom title bar (GUI-002): which part of the window the cursor is
/// over, and how a move or resize changes the window. Pure geometry, shared by every platform backend.
export module gfc.ui:chrome;

import std;
import :geometry;

export namespace gfc::ui {

/// A part of the window frame.
enum class ChromeRegion : std::uint8_t
{
    CLIENT,       ///< The content: the UI handles the pointer.
    CAPTION,      ///< The empty part of the title bar: dragging moves the window.
    LEFT,         ///< Left border: resizes horizontally.
    RIGHT,        ///< Right border.
    TOP,          ///< Top border.
    BOTTOM,       ///< Bottom border.
    TOP_LEFT,     ///< Top-left corner: resizes both ways.
    TOP_RIGHT,    ///< Top-right corner.
    BOTTOM_LEFT,  ///< Bottom-left corner.
    BOTTOM_RIGHT, ///< Bottom-right corner.
};

/// Sizes of the window chrome in window coordinates.
struct ChromeMetrics
{
    float border{ 6.0F };          ///< Width of the invisible resize border.
    float caption_height{ 40.0F }; ///< Height of the title bar.
};

/// The window edges a region moves when dragged.
struct Edges
{
    bool left{};   ///< Moves the left edge.
    bool right{};  ///< Moves the right edge.
    bool top{};    ///< Moves the top edge.
    bool bottom{}; ///< Moves the bottom edge.

    /// @brief Compares all edges.
    /// @return true if both are equal.
    [[nodiscard]] constexpr bool operator==(const Edges &) const = default;
};

/// @brief The edges a region moves.
/// @param[in] region  the region.
/// @return the moved edges; none for CLIENT and CAPTION.
[[nodiscard]] constexpr Edges edgesOf(ChromeRegion region) noexcept
{
    const bool left = region == ChromeRegion::LEFT || region == ChromeRegion::TOP_LEFT || region == ChromeRegion::BOTTOM_LEFT;
    const bool right = region == ChromeRegion::RIGHT || region == ChromeRegion::TOP_RIGHT || region == ChromeRegion::BOTTOM_RIGHT;
    const bool top = region == ChromeRegion::TOP || region == ChromeRegion::TOP_LEFT || region == ChromeRegion::TOP_RIGHT;
    const bool bottom = region == ChromeRegion::BOTTOM || region == ChromeRegion::BOTTOM_LEFT || region == ChromeRegion::BOTTOM_RIGHT;
    return { .left = left, .right = right, .top = top, .bottom = bottom };
}

/// @brief Tells whether a region resizes the window.
/// @param[in] region  the region.
/// @return true for borders and corners.
[[nodiscard]] constexpr bool isResize(ChromeRegion region) noexcept
{
    return edgesOf(region) != Edges{};
}

/// @brief Finds the resize region at a point: the 3×3 grid of corners, borders and the inside.
/// @param[in] window_size  the size of the window.
/// @param[in] cursor       the cursor position relative to the window.
/// @param[in] border       the width of the resize border.
/// @return a border or corner region, or CLIENT inside the border.
[[nodiscard]] constexpr ChromeRegion borderRegion(Vec2 window_size, Vec2 cursor, float border) noexcept
{
    using enum ChromeRegion;
    constexpr std::array<std::array<ChromeRegion, 3>, 3> GRID{ {
        { TOP_LEFT, TOP, TOP_RIGHT },
        { LEFT, CLIENT, RIGHT },
        { BOTTOM_LEFT, BOTTOM, BOTTOM_RIGHT },
    } };
    const auto band = [border](float position, float size) -> std::size_t
    {
        return position < border ? 0 : (position >= size - border ? 2 : 1);
    };
    return GRID.at(band(cursor.y, window_size.y)).at(band(cursor.x, window_size.x));
}

/// @brief Finds the region under the cursor.
/// @param[in] window_size       the size of the window.
/// @param[in] cursor            the cursor position relative to the window's top-left corner.
/// @param[in] metrics           the chrome sizes.
/// @param[in] over_interactive  whether the cursor is over a title bar control (menu, button), which then
///                              belongs to the client; also used by platforms that only look for borders.
/// @param[in] maximized         whether the window is maximised; maximised windows have no resize border.
/// @return the region under @p cursor.
[[nodiscard]] constexpr ChromeRegion
    hitTest(Vec2 window_size, Vec2 cursor, const ChromeMetrics & metrics, bool over_interactive, bool maximized) noexcept
{
    if (!Rect::fromSize({}, window_size).contains(cursor))
    {
        return ChromeRegion::CLIENT;
    }
    if (const ChromeRegion border = borderRegion(window_size, cursor, metrics.border); !maximized && border != ChromeRegion::CLIENT)
    {
        return border;
    }
    return cursor.y < metrics.caption_height && !over_interactive ? ChromeRegion::CAPTION : ChromeRegion::CLIENT;
}

/// @brief Computes the window rectangle after dragging a region (for platforms where GFC moves and resizes
/// the window itself instead of the window manager).
/// @param[in] start     the window rectangle in screen coordinates when the drag began.
/// @param[in] region    the dragged region.
/// @param[in] delta     the cursor movement since the drag began, in screen coordinates.
/// @param[in] min_size  the smallest allowed window size; must fit into @p start.
/// @return the new window rectangle: @p start for CLIENT, moved for CAPTION, resized otherwise.
[[nodiscard]] constexpr Rect dragWindow(const Rect & start, const ChromeRegion region, const Vec2 delta, const Vec2 min_size)
    GFC_PRE(min_size.x <= start.width() && min_size.y <= start.height())
        GFC_POST(result : region == ChromeRegion::CLIENT || region == ChromeRegion::CAPTION
                 || (result.width() >= min_size.x && result.height() >= min_size.y))
{
    if (region == ChromeRegion::CAPTION)
    {
        return start.translated(delta);
    }
    const Edges edges = edgesOf(region);
    Rect result = start;
    if (edges.left)
    {
        result.min.x = std::min(start.min.x + delta.x, start.max.x - min_size.x);
    }
    if (edges.right)
    {
        result.max.x = std::max(start.max.x + delta.x, start.min.x + min_size.x);
    }
    if (edges.top)
    {
        result.min.y = std::min(start.min.y + delta.y, start.max.y - min_size.y);
    }
    if (edges.bottom)
    {
        result.max.y = std::max(start.max.y + delta.y, start.min.y + min_size.y);
    }
    return result;
}

} // namespace gfc::ui
