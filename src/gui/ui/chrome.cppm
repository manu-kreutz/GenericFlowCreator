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

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers): each default is named by its field
/// Sizes of the window chrome in window coordinates.
struct ChromeMetrics
{
    float border{ 6.0F };          ///< Width of the invisible resize border.
    float caption_height{ 40.0F }; ///< Height of the title bar.
};
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)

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
/// @pre @p border is not negative.
[[nodiscard]] constexpr ChromeRegion borderRegion(Vec2 window_size, Vec2 cursor, float border) GFC_PRE(border >= 0.0F)
{
    using enum ChromeRegion;
    // Bands along one axis, used as indices into GRID.
    constexpr std::size_t NEAR_EDGE = 0;
    constexpr std::size_t INSIDE = 1;
    constexpr std::size_t FAR_EDGE = 2;
    constexpr std::size_t BANDS = 3;
    constexpr std::array<std::array<ChromeRegion, BANDS>, BANDS> GRID{
        {
            { TOP_LEFT, TOP, TOP_RIGHT },
            { LEFT, CLIENT, RIGHT },
            { BOTTOM_LEFT, BOTTOM, BOTTOM_RIGHT },
        },
    };
    // Along one axis of length `size`, a position falls into the near edge band in [0, border), the far edge
    // band in [size − border, size] and the inside band in between; the row (y band) and column (x band) pick
    // the region.
    const auto band = [border](float position, float size) -> std::size_t
    {
        if (position < border)
        {
            return NEAR_EDGE;
        }
        if (position >= size - border)
        {
            return FAR_EDGE;
        }
        return INSIDE;
    };
    return GRID.at(band(cursor.y, window_size.y)).at(band(cursor.x, window_size.x));
}

/// Where the cursor is, for finding the chrome region under it.
struct ChromeQuery
{
    Vec2 window_size;        ///< The size of the window.
    Vec2 cursor;             ///< The cursor position relative to the window's top-left corner.
    bool over_interactive{}; ///< The cursor is over a title bar control (menu, button), which belongs to the client.
    bool maximized{};        ///< The window is maximised; maximised windows have no resize border.
};

/// @brief Finds the region under the cursor.
/// @param[in] query    window size, cursor and window state.
/// @param[in] metrics  the chrome sizes.
/// @return the region under the cursor; CLIENT outside the window.
/// @pre the window size is not negative.
[[nodiscard]] constexpr ChromeRegion hitTest(const ChromeQuery & query, const ChromeMetrics & metrics)
    GFC_PRE(query.window_size.x >= 0.0F && query.window_size.y >= 0.0F)
{
    if (!Rect::fromSize({}, query.window_size).contains(query.cursor))
    {
        return ChromeRegion::CLIENT;
    }
    const ChromeRegion border = borderRegion(query.window_size, query.cursor, metrics.border);
    if (!query.maximized && border != ChromeRegion::CLIENT)
    {
        return border;
    }
    const bool in_caption = query.cursor.y < metrics.caption_height && !query.over_interactive;
    return in_caption ? ChromeRegion::CAPTION : ChromeRegion::CLIENT;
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
    // Each dragged edge follows the cursor, but stops where the window would get smaller than min_size:
    //   left   = min(start.left + Δx,  start.right − min_width)    right  = max(start.right + Δx,  start.left + min_width)
    //   top    = min(start.top + Δy,   start.bottom − min_height)  bottom = max(start.bottom + Δy, start.top + min_height)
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
