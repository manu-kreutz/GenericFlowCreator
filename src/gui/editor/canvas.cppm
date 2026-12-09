module;

#include "gfc/contracts.hpp"

/// The view onto the infinite node canvas: pan and zoom (GUI-003).
export module gfc.editor:canvas;

import std;
import gfc.ui;

export namespace gfc::editor {

/// Maps canvas coordinates (where nodes live) to view coordinates (pixels from the top-left corner of the
/// editor panel): `view = canvas · zoom + offset`.
class Canvas
{
public:
    static constexpr float MIN_ZOOM = 0.2F; ///< Smallest zoom factor.
    static constexpr float MAX_ZOOM = 3.0F; ///< Largest zoom factor.

    /// @brief Converts a canvas point into view coordinates.
    /// @param[in] point  the point on the canvas.
    /// @return the point in the view.
    [[nodiscard]] constexpr ui::Vec2 toView(ui::Vec2 point) const noexcept
    {
        return (point * _zoom) + _offset;
    }

    /// @brief Converts a view point into canvas coordinates.
    /// @param[in] point  the point in the view.
    /// @return the point on the canvas.
    [[nodiscard]] constexpr ui::Vec2 toCanvas(ui::Vec2 point) const noexcept
    {
        return (point - _offset) / _zoom;
    }

    /// @brief Converts a canvas rectangle into view coordinates.
    /// @param[in] rect  the rectangle on the canvas.
    /// @return the rectangle in the view.
    [[nodiscard]] constexpr ui::Rect toView(const ui::Rect & rect) const noexcept
    {
        return { .min = toView(rect.min), .max = toView(rect.max) };
    }

    /// @brief Maps a cubic Bézier curve to view coordinates.
    /// @param[in] curve  start, two control points and end in canvas coordinates.
    /// @return the curve in view coordinates.
    [[nodiscard]] constexpr std::array<ui::Vec2, 4> toView(const std::array<ui::Vec2, 4> & curve) const noexcept
    {
        std::array<ui::Vec2, 4> view{};
        std::ranges::transform(curve,
                               view.begin(),
                               [this](ui::Vec2 point)
                               {
                                   return toView(point);
                               });
        return view;
    }

    /// @brief The part of the canvas that a view of the given size shows.
    /// @param[in] view_size  the size of the view.
    /// @return the visible canvas rectangle.
    [[nodiscard]] constexpr ui::Rect visible(ui::Vec2 view_size) const noexcept
    {
        return { .min = toCanvas({}), .max = toCanvas(view_size) };
    }

    /// @brief Moves the view.
    /// @param[in] delta  the movement in view pixels.
    constexpr void pan(ui::Vec2 delta) noexcept
    {
        _offset += delta;
    }

    /// @brief Zooms while keeping one view point fixed (the point under the cursor).
    /// @param[in] anchor  the fixed point in view coordinates.
    /// @param[in] factor  the zoom multiplier (> 1 zooms in); the result is clamped to [MIN_ZOOM, MAX_ZOOM].
    void zoomAt(ui::Vec2 anchor, float factor) GFC_PRE(factor > 0.0F) GFC_POST(zoom() >= MIN_ZOOM && zoom() <= MAX_ZOOM)
    {
        const ui::Vec2 fixed = toCanvas(anchor);
        _zoom = std::clamp(_zoom * factor, MIN_ZOOM, MAX_ZOOM);
        _offset = anchor - (fixed * _zoom);
    }

    /// @brief Shows a canvas rectangle centred in the view, zoomed out if needed but never beyond 100 %.
    /// @param[in] bounds     the canvas rectangle to show.
    /// @param[in] view_size  the size of the view.
    /// @param[in] margin     free space around @p bounds in view pixels.
    void fit(const ui::Rect & bounds, ui::Vec2 view_size, float margin) GFC_PRE(margin >= 0.0F)
        GFC_POST(zoom() >= MIN_ZOOM && zoom() <= 1.0F)
    {
        const ui::Vec2 room{ .x = std::max(view_size.x - (2.0F * margin), 1.0F), .y = std::max(view_size.y - (2.0F * margin), 1.0F) };
        const float width = std::max(bounds.width(), 1.0F);
        const float height = std::max(bounds.height(), 1.0F);
        _zoom = std::clamp(std::min({ room.x / width, room.y / height, 1.0F }), MIN_ZOOM, MAX_ZOOM);
        _offset = (view_size * 0.5F) - (bounds.center() * _zoom);
    }

    /// @brief Moves the view so that a canvas point is in the centre, keeping the zoom.
    /// @param[in] point      the canvas point.
    /// @param[in] view_size  the size of the view.
    constexpr void centerOn(ui::Vec2 point, ui::Vec2 view_size) noexcept
    {
        _offset = (view_size * 0.5F) - (point * _zoom);
    }

    /// @brief Resets pan and zoom.
    constexpr void reset() noexcept
    {
        _offset = {};
        _zoom = 1.0F;
    }

    /// @brief The zoom factor.
    /// @return view pixels per canvas unit.
    [[nodiscard]] constexpr float zoom() const noexcept
    {
        return _zoom;
    }

    /// @brief The pan offset.
    /// @return the view position of the canvas origin.
    [[nodiscard]] constexpr ui::Vec2 offset() const noexcept
    {
        return _offset;
    }

private:
    ui::Vec2 _offset{};  ///< View position of the canvas origin.
    float _zoom{ 1.0F }; ///< View pixels per canvas unit.
};

} // namespace gfc::editor
