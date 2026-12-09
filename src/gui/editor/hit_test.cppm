/// Geometry of the drawn flow: link curves and what lies under a point or inside a rectangle.
export module gfc.editor:hit_test;

import std;
import gfc.model;
import gfc.ui;
import :layout;
import :node_view;
import :state;

export namespace gfc::editor {

/// @brief The Bézier curve of a link from an output pin to an input pin, leaving and entering horizontally.
/// @param[in] from  the output pin centre.
/// @param[in] to    the input pin centre.
/// @return start, two control points and end.
[[nodiscard]] std::array<ui::Vec2, 4> linkCurve(ui::Vec2 from, ui::Vec2 to) noexcept
{
    const float handle = std::max(40.0F, std::abs(to.x - from.x) * 0.5F);
    return { from, from + ui::Vec2{ .x = handle, .y = 0.0F }, to - ui::Vec2{ .x = handle, .y = 0.0F }, to };
}

/// @brief Evaluates a cubic Bézier curve.
/// @param[in] points  start, two control points and end.
/// @param[in] t       the curve parameter in [0, 1].
/// @return the point at @p t.
[[nodiscard]] constexpr ui::Vec2 bezierPoint(const std::array<ui::Vec2, 4> & points, float t) noexcept
{
    const float u = 1.0F - t;
    return (points[0] * (u * u * u)) + (points[1] * (3.0F * u * u * t)) + (points[2] * (3.0F * u * t * t)) + (points[3] * (t * t * t));
}

/// @brief Computes the distance from a point to a line segment.
/// @param[in] point  the point.
/// @param[in] a      the segment start.
/// @param[in] b      the segment end.
/// @return the shortest distance.
[[nodiscard]] float segmentDistance(ui::Vec2 point, ui::Vec2 a, ui::Vec2 b) noexcept
{
    const ui::Vec2 segment = b - a;
    const float length_squared = ui::lengthSquared(segment);
    const float t = length_squared <= 0.0F
                        ? 0.0F
                        : std::clamp((((point.x - a.x) * segment.x) + ((point.y - a.y) * segment.y)) / length_squared, 0.0F, 1.0F);
    return ui::length(point - (a + (segment * t)));
}

/// @brief Computes the distance from a point to a Bézier curve, approximated by line segments.
/// @param[in] points  the curve.
/// @param[in] point   the point.
/// @return the approximate shortest distance.
[[nodiscard]] float curveDistance(const std::array<ui::Vec2, 4> & points, ui::Vec2 point) noexcept
{
    constexpr int SEGMENTS = 24;
    float best = std::numeric_limits<float>::max();
    ui::Vec2 previous = points[0];
    for (int step = 1; step <= SEGMENTS; ++step)
    {
        const ui::Vec2 next = bezierPoint(points, static_cast<float>(step) / static_cast<float>(SEGMENTS));
        best = std::min(best, segmentDistance(point, previous, next));
        previous = next;
    }
    return best;
}

/// The drawn flow, as needed for hit testing and painting.
struct Scene
{
    std::span<const NodeView> views;                   ///< Node views, in the order of `flow.nodes`.
    std::reference_wrapper<const Positions> positions; ///< Position of every node.
    std::span<const model::Link> links;                ///< The links of the flow.

    /// @brief Finds the view of a node.
    /// @param[in] id  the node id.
    /// @return the index of the view, or std::nullopt.
    [[nodiscard]] std::optional<std::size_t> find(std::string_view id) const
    {
        const auto found = std::ranges::find(views, id, &NodeView::id);
        return found == views.end() ? std::nullopt : std::optional{ static_cast<std::size_t>(found - views.begin()) };
    }

    /// @brief The canvas rectangle of a node.
    /// @param[in] index  the index of the view.
    /// @return the rectangle, or an empty rectangle at the origin if the node has no position.
    [[nodiscard]] ui::Rect rect(std::size_t index) const
    {
        const NodeView & view = views[index];
        const auto position = positions.get().find(view.id);
        return ui::Rect::fromSize(position == positions.get().end() ? ui::Vec2{} : position->second, view.size);
    }

    /// @brief The canvas position of a pin centre.
    /// @param[in] ref  the pin.
    /// @return the centre, or std::nullopt if the node or the pin does not exist.
    [[nodiscard]] std::optional<ui::Vec2> pinCenter(const model::PinRef & ref) const
    {
        const auto index = find(ref.node);
        if (!index.has_value())
        {
            return std::nullopt;
        }
        return findPin(views[*index], ref)
            .transform(
                [&](const PinView & pin)
                {
                    return rect(*index).min + pin.offset;
                });
    }

    /// @brief The curve of a link.
    /// @param[in] link  the link.
    /// @return the curve, or std::nullopt if a pin of the link does not exist.
    [[nodiscard]] std::optional<std::array<ui::Vec2, 4>> curve(const model::Link & link) const
    {
        const auto from = pinCenter(link.from);
        const auto to = pinCenter(link.to);
        if (!from.has_value() || !to.has_value())
        {
            return std::nullopt;
        }
        return linkCurve(*from, *to);
    }
};

/// @brief Computes the drawing order: selected nodes last, so they are on top.
/// @param[in] views      the node views.
/// @param[in] selection  the selection.
/// @return indices into @p views, bottom first.
[[nodiscard]] std::vector<std::size_t> drawOrder(std::span<const NodeView> views, const Selection & selection)
{
    std::vector<std::size_t> order(views.size());
    std::ranges::iota(order, std::size_t{ 0 });
    std::ranges::stable_partition(order,
                                  [&](std::size_t index)
                                  {
                                      return !selection.contains(views[index].id);
                                  });
    return order;
}

/// @brief Finds the topmost node under a point.
/// @param[in] scene  the drawn flow.
/// @param[in] order  the drawing order (indices into scene.views, bottom first).
/// @param[in] point  the canvas point.
/// @return the index of the node view, or std::nullopt.
[[nodiscard]] std::optional<std::size_t> nodeAt(const Scene & scene, std::span<const std::size_t> order, ui::Vec2 point)
{
    for (const std::size_t index : order | std::views::reverse)
    {
        if (index < scene.views.size() && scene.rect(index).contains(point))
        {
            return index;
        }
    }
    return std::nullopt;
}

/// @brief Finds the pin closest to a point within a radius.
/// @param[in] scene   the drawn flow.
/// @param[in] point   the canvas point.
/// @param[in] radius  the largest distance in canvas units.
/// @return the pin, or std::nullopt.
[[nodiscard]] std::optional<model::PinRef> pinAt(const Scene & scene, ui::Vec2 point, float radius)
{
    std::optional<model::PinRef> best;
    float best_distance = radius * radius;
    for (const auto & [index, view] : std::views::enumerate(scene.views))
    {
        const ui::Vec2 origin = scene.rect(static_cast<std::size_t>(index)).min;
        for (const PinView & pin : view.pins)
        {
            const float distance = ui::lengthSquared(origin + pin.offset - point);
            if (distance <= best_distance)
            {
                best_distance = distance;
                best = pin.ref;
            }
        }
    }
    return best;
}

/// @brief Finds the link closest to a point within a tolerance.
/// @param[in] scene      the drawn flow.
/// @param[in] point      the canvas point.
/// @param[in] tolerance  the largest distance in canvas units.
/// @return the index of the link, or std::nullopt.
[[nodiscard]] std::optional<std::size_t> linkAt(const Scene & scene, ui::Vec2 point, float tolerance)
{
    std::optional<std::size_t> best;
    float best_distance = tolerance;
    for (const auto & [index, link] : std::views::enumerate(scene.links))
    {
        const auto curve = scene.curve(link);
        if (!curve.has_value())
        {
            continue;
        }
        const float distance = curveDistance(*curve, point);
        if (distance <= best_distance)
        {
            best_distance = distance;
            best = static_cast<std::size_t>(index);
        }
    }
    return best;
}

/// @brief Finds all nodes that overlap a rectangle.
/// @param[in] scene  the drawn flow.
/// @param[in] area   the canvas rectangle.
/// @return the ids of the nodes.
[[nodiscard]] std::vector<std::string> nodesIn(const Scene & scene, const ui::Rect & area)
{
    std::vector<std::string> found;
    for (const auto & [index, view] : std::views::enumerate(scene.views))
    {
        if (scene.rect(static_cast<std::size_t>(index)).overlaps(area))
        {
            found.push_back(view.id);
        }
    }
    return found;
}

} // namespace gfc::editor
