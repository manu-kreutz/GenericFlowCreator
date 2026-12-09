module;

#include "gfc/contracts.hpp"

/// Points, sizes and rectangles in pixels or canvas units: the vocabulary of every GUI module.
export module gfc.ui:geometry;

import std;

export namespace gfc::ui {

/// A 2D vector: a point, a size or a displacement.
struct Vec2
{
    float x{}; ///< Horizontal component (grows to the right).
    float y{}; ///< Vertical component (grows downwards).

    /// @brief Adds two vectors.
    /// @param[in] other  the vector to add.
    /// @return the component-wise sum.
    [[nodiscard]] constexpr Vec2 operator+(Vec2 other) const noexcept
    {
        return { .x = x + other.x, .y = y + other.y };
    }

    /// @brief Subtracts two vectors.
    /// @param[in] other  the vector to subtract.
    /// @return the component-wise difference.
    [[nodiscard]] constexpr Vec2 operator-(Vec2 other) const noexcept
    {
        return { .x = x - other.x, .y = y - other.y };
    }

    /// @brief Scales the vector.
    /// @param[in] factor  the scale factor.
    /// @return both components multiplied by @p factor.
    [[nodiscard]] constexpr Vec2 operator*(float factor) const noexcept
    {
        return { .x = x * factor, .y = y * factor };
    }

    /// @brief Divides the vector.
    /// @param[in] divisor  the divisor.
    /// @return both components divided by @p divisor.
    /// @pre @p divisor is neither zero nor NaN.
    [[nodiscard]] constexpr Vec2 operator/(float divisor) const GFC_PRE(divisor < 0.0F || divisor > 0.0F)
    {
        return { .x = x / divisor, .y = y / divisor };
    }

    /// @brief Adds a vector in place.
    /// @param[in] other  the vector to add.
    /// @return this vector.
    constexpr Vec2 & operator+=(Vec2 other) noexcept
    {
        x += other.x;
        y += other.y;
        return *this;
    }

    /// @brief Compares both components exactly.
    /// @return true if both vectors are equal.
    [[nodiscard]] constexpr bool operator==(const Vec2 &) const = default;
};

/// @brief Tells whether both components are finite numbers (no infinity, no NaN).
/// @param[in] vector  the vector.
/// @return true if x and y are finite.
[[nodiscard]] constexpr bool isFinite(Vec2 vector) noexcept
{
    return std::isfinite(vector.x) && std::isfinite(vector.y);
}

/// @brief Computes the squared length of a vector (cheap, for comparisons).
/// @param[in] vector  the vector.
/// @return x² + y².
[[nodiscard]] constexpr float lengthSquared(Vec2 vector) noexcept
{
    return (vector.x * vector.x) + (vector.y * vector.y);
}

/// @brief Computes the length of a vector.
/// @param[in] vector  the vector.
/// @return its Euclidean length.
[[nodiscard]] float length(Vec2 vector) noexcept
{
    return std::hypot(vector.x, vector.y);
}

/// @brief Interpolates linearly between two points.
/// @param[in] from  the point at @p t = 0.
/// @param[in] to    the point at @p t = 1.
/// @param[in] t     the interpolation parameter.
/// @return from + (to - from) · t.
[[nodiscard]] constexpr Vec2 lerp(Vec2 from, Vec2 to, float t) noexcept
{
    return from + ((to - from) * t);
}

/// An axis-aligned rectangle; `min` is the top-left and `max` the bottom-right corner.
struct Rect
{
    Vec2 min; ///< Top-left corner.
    Vec2 max; ///< Bottom-right corner.

    /// @brief Builds a rectangle from a position and a size.
    /// @param[in] position  the top-left corner.
    /// @param[in] size      the width and height.
    /// @return the rectangle.
    /// @pre the size is not negative (and not NaN), so that min is the top-left corner.
    [[nodiscard]] static constexpr Rect fromSize(Vec2 position, Vec2 size) GFC_PRE(size.x >= 0.0F && size.y >= 0.0F)
    {
        return { .min = position, .max = position + size };
    }

    /// @brief Builds the rectangle spanned by two corners in any order (e.g. a selection box).
    /// @param[in] a  one corner.
    /// @param[in] b  the opposite corner.
    /// @return the normalised rectangle.
    [[nodiscard]] static constexpr Rect fromCorners(Vec2 a, Vec2 b) noexcept
    {
        return { .min = { .x = std::min(a.x, b.x), .y = std::min(a.y, b.y) }, .max = { .x = std::max(a.x, b.x), .y = std::max(a.y, b.y) } };
    }

    /// @brief Width of the rectangle.
    /// @return max.x - min.x.
    [[nodiscard]] constexpr float width() const noexcept
    {
        return max.x - min.x;
    }

    /// @brief Height of the rectangle.
    /// @return max.y - min.y.
    [[nodiscard]] constexpr float height() const noexcept
    {
        return max.y - min.y;
    }

    /// @brief Size of the rectangle.
    /// @return width and height.
    [[nodiscard]] constexpr Vec2 size() const noexcept
    {
        return max - min;
    }

    /// @brief Centre of the rectangle.
    /// @return the midpoint of both corners.
    [[nodiscard]] constexpr Vec2 center() const noexcept
    {
        return (min + max) * 0.5F;
    }

    /// @brief Tests whether a point lies inside (edges included).
    /// @param[in] point  the point.
    /// @return true if @p point is inside the rectangle.
    [[nodiscard]] constexpr bool contains(Vec2 point) const noexcept
    {
        return point.x >= min.x && point.x <= max.x && point.y >= min.y && point.y <= max.y;
    }

    /// @brief Tests whether two rectangles overlap (touching edges count).
    /// @param[in] other  the other rectangle.
    /// @return true if both rectangles share at least one point.
    [[nodiscard]] constexpr bool overlaps(const Rect & other) const noexcept
    {
        // Two intervals [a₀, a₁] and [b₀, b₁] overlap iff a₀ ≤ b₁ and b₀ ≤ a₁; two rectangles overlap iff
        // their x intervals and their y intervals both overlap (separating axis test).
        return min.x <= other.max.x && other.min.x <= max.x && min.y <= other.max.y && other.min.y <= max.y;
    }

    /// @brief Grows (or, with a negative amount, shrinks) the rectangle on all sides.
    /// @param[in] amount  the distance added to every side.
    /// @return the expanded rectangle.
    [[nodiscard]] constexpr Rect expanded(float amount) const noexcept
    {
        const Vec2 margin{ .x = amount, .y = amount };
        return { .min = min - margin, .max = max + margin };
    }

    /// @brief Moves the rectangle.
    /// @param[in] offset  the displacement.
    /// @return the moved rectangle.
    [[nodiscard]] constexpr Rect translated(Vec2 offset) const noexcept
    {
        return { .min = min + offset, .max = max + offset };
    }

    /// @brief Compares both corners exactly.
    /// @return true if both rectangles are equal.
    [[nodiscard]] constexpr bool operator==(const Rect &) const = default;
};

/// @brief Tells whether both corners are finite.
/// @param[in] rect  the rectangle.
/// @return true if all coordinates are finite numbers.
[[nodiscard]] constexpr bool isFinite(const Rect & rect) noexcept
{
    return isFinite(rect.min) && isFinite(rect.max);
}

/// @brief Computes the smallest rectangle containing two rectangles.
/// @param[in] a  the first rectangle.
/// @param[in] b  the second rectangle.
/// @return the bounding rectangle of @p a and @p b.
[[nodiscard]] constexpr Rect unite(const Rect & a, const Rect & b) noexcept
{
    return {
        .min = { .x = std::min(a.min.x, b.min.x), .y = std::min(a.min.y, b.min.y) },
        .max = { .x = std::max(a.max.x, b.max.x), .y = std::max(a.max.y, b.max.y) },
    };
}

/// A circle.
struct Circle
{
    Vec2 center;    ///< Centre.
    float radius{}; ///< Radius.

    /// @brief Compares centre and radius exactly.
    /// @return true if both circles are equal.
    [[nodiscard]] constexpr bool operator==(const Circle &) const = default;
};

/// A cubic Bézier curve by its four control points: start, two inner control points, end.
using Bezier = std::array<Vec2, 4>;

/// The size of a framebuffer or window in whole pixels.
struct Extent
{
    int width{};  ///< Width in pixels.
    int height{}; ///< Height in pixels.

    /// @brief Tells whether nothing can be drawn (e.g. a minimised window).
    /// @return true if the width or the height is not positive.
    [[nodiscard]] constexpr bool empty() const noexcept
    {
        return width <= 0 || height <= 0;
    }

    /// @brief Compares width and height.
    /// @return true if both extents are equal.
    [[nodiscard]] constexpr bool operator==(const Extent &) const = default;
};

} // namespace gfc::ui
