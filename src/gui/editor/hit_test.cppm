module;

#include "gfc/contracts.hpp"

// Geometry of the drawn flow: link curves and what lies under a point or inside a rectangle.
export module gfc.editor:hit_test;

import std;
import gfc.core;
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
[[nodiscard]] ui::Bezier linkCurve(ui::Vec2 from, ui::Vec2 to) noexcept
{
    constexpr float MIN_HANDLE = 40.0F; // keeps a visible S-curve when the pins are almost above each other
    // The control points lie horizontally next to the pins, so the link leaves the output to the right and
    // enters the input from the left; their distance (the handle) grows with the horizontal gap:
    //   handle = max(MIN_HANDLE, |to.x − from.x| / 2),  P₁ = from + (handle, 0),  P₂ = to − (handle, 0).
    const float handle = std::max(MIN_HANDLE, std::abs(to.x - from.x) * 0.5F);
    return { from, from + ui::Vec2{ .x = handle, .y = 0.0F }, to - ui::Vec2{ .x = handle, .y = 0.0F }, to };
}

/// @brief Evaluates a cubic Bézier curve.
/// @param[in] points  start, two control points and end.
/// @param[in] t       the curve parameter in [0, 1].
/// @return the point at @p t.
/// @pre 0 ≤ @p t ≤ 1.
[[nodiscard]] ui::Vec2 bezierPoint(const ui::Bezier & points, float t) GFC_PRE(t >= 0.0F && t <= 1.0F)
{
    // Bernstein form of a cubic Bézier curve, with u = 1 − t:
    //   B(t) = u³·P₀ + 3u²t·P₁ + 3ut²·P₂ + t³·P₃
    constexpr float INNER_WEIGHT = 3.0F; // binomial coefficient C(3, 1) = C(3, 2) = 3 of the inner control points
    const float u = 1.0F - t;
    const float w0 = u * u * u;
    const float w1 = INNER_WEIGHT * u * u * t;
    const float w2 = INNER_WEIGHT * u * t * t;
    const float w3 = t * t * t;
    const auto & [start, start_control, end_control, end] = points;
    return (start * w0) + (start_control * w1) + (end_control * w2) + (end * w3);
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
    if (length_squared <= 0.0F)
    {
        return ui::length(point - a); // the segment is a single point
    }
    // Project the point onto the line through a and b, and clamp the projection to the segment:
    //   t = ((point − a) · (b − a)) / |b − a|²,  t ∈ [0, 1];  closest point = a + t · (b − a)
    const ui::Vec2 relative = point - a;
    const float dot = (relative.x * segment.x) + (relative.y * segment.y);
    const float t = std::clamp(dot / length_squared, 0.0F, 1.0F);
    return ui::length(point - (a + (segment * t)));
}

/// @brief Computes the distance from a point to a Bézier curve, approximated by line segments.
/// @param[in] points  the curve.
/// @param[in] point   the point.
/// @return the approximate shortest distance.
[[nodiscard]] float curveDistance(const ui::Bezier & points, ui::Vec2 point)
{
    // The curve is sampled at t = k / SEGMENTS (k = 0 … SEGMENTS) and the distance is the smallest distance
    // to the polyline through the samples; 24 segments are accurate to well under a pixel for link curves.
    constexpr int SEGMENTS = 24;
    float best = std::numeric_limits<float>::max();
    ui::Vec2 previous = points.front();
    for (int step = 1; step <= SEGMENTS; ++step)
    {
        const ui::Vec2 next = bezierPoint(points, static_cast<float>(step) / static_cast<float>(SEGMENTS));
        best = std::min(best, segmentDistance(point, previous, next));
        previous = next;
    }
    return best;
}

/// @brief The smallest rectangle around the four points of a Bézier curve. The curve never leaves it, because
/// every point of the curve is a weighted mean of the four points.
/// @param[in] points  start, two control points and end.
/// @return the rectangle.
[[nodiscard]] ui::Rect curveBounds(const ui::Bezier & points)
{
    const auto [left, right] = std::ranges::minmax(points | std::views::transform(&ui::Vec2::x));
    const auto [top, bottom] = std::ranges::minmax(points | std::views::transform(&ui::Vec2::y));
    return { .min = { .x = left, .y = top }, .max = { .x = right, .y = bottom } };
}

/// Where a pin is drawn, found once so that drawing does not search for it in every frame.
struct PinPlace
{
    std::size_t node{}; ///< The index of the node view.
    ui::Vec2 offset;    ///< The pin centre relative to the node's corner.
};

/// Where both ends of a link are drawn.
struct LinkEnds
{
    PinPlace from; ///< The output pin.
    PinPlace to;   ///< The input pin.
};

/// The ends of every link of a flow; std::nullopt for a link to a node or pin that does not exist.
using AllLinkEnds = std::vector<std::optional<LinkEnds>>;

/// @brief Finds the pins of all links in the node views.
/// @param[in] views  the node views.
/// @param[in] links  the links.
/// @return the ends, in the order of @p links.
[[nodiscard]] AllLinkEnds linkEnds(std::span<const NodeView> views, std::span<const model::Link> links)
{
    const core::PositionIndex<std::string_view> index_of{ views, &NodeView::id };
    const auto place_of = [&](const model::PinRef & ref) -> std::optional<PinPlace>
    {
        const auto node = index_of.find(ref.node);
        if (!node.has_value())
        {
            return std::nullopt;
        }
        const auto place = [&node](const PinView & pin)
        {
            return PinPlace{ .node = *node, .offset = pin.offset };
        };
        return findPin(views.at(*node), ref).transform(place);
    };
    const auto ends_of = [&](const model::Link & link) -> std::optional<LinkEnds>
    {
        const auto from = place_of(link.from);
        const auto to = place_of(link.to);
        if (!from.has_value() || !to.has_value())
        {
            return std::nullopt;
        }
        return LinkEnds{ .from = *from, .to = *to };
    };
    return links | std::views::transform(ends_of) | std::ranges::to<AllLinkEnds>();
}

/// @brief Lists the corners of all nodes in the order of their views.
/// @param[in] views      the node views.
/// @param[in] positions  the positions by node id.
/// @return the top-left corner per view; the origin for a node without a position.
[[nodiscard]] std::vector<ui::Vec2> cornersOf(std::span<const NodeView> views, const Positions & positions)
{
    const auto corner_of = [&positions](const NodeView & view)
    {
        const auto position = positions.find(view.id);
        return position == positions.end() ? ui::Vec2{} : position->second;
    };
    return views | std::views::transform(corner_of) | std::ranges::to<std::vector>();
}

/// The drawn flow, as needed for hit testing and painting. A view of the document (D-18): it is built
/// per frame and never outlives the document it views.
struct Scene
{
    std::span<const NodeView> views;                    ///< Node views, in the order of `flow.nodes`.
    std::vector<ui::Vec2> corners;                      ///< The top-left corner of every node (cornersOf).
    std::span<const model::Link> links;                 ///< The links of the flow.
    std::span<const std::optional<LinkEnds>> link_ends; ///< Where the links are drawn, in the order of `links` (linkEnds).
    std::span<const LinkView> link_views;               ///< Labels and states of the links, in the order of `links`.

    /// @brief Finds a link.
    /// @param[in] to  the input pin of the link.
    /// @return the index of the link, or std::nullopt.
    [[nodiscard]] std::optional<std::size_t> findLink(const model::PinRef & to) const
    {
        const auto found = std::ranges::find(links, to, &model::Link::to);
        return found == links.end() ? std::nullopt : std::optional{ static_cast<std::size_t>(found - links.begin()) };
    }

    /// @brief The view of a link.
    /// @param[in] link  the index of the link.
    /// @return the view, or std::nullopt if the link has none.
    [[nodiscard]] core::OptionalRef<LinkView> linkView(std::size_t link) const
    {
        if (link >= link_views.size())
        {
            return std::nullopt;
        }
        return link_views.at(link);
    }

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
    /// @pre @p index is a valid view index.
    [[nodiscard]] ui::Rect rect(std::size_t index) const GFC_PRE(index < views.size())
    {
        return ui::Rect::fromSize(corners.at(index), views.at(index).size);
    }

    /// @brief Finds the view of a pin.
    /// @param[in] ref  the pin.
    /// @return the pin view, or std::nullopt if the node or the pin does not exist.
    [[nodiscard]] core::OptionalRef<PinView> pin(const model::PinRef & ref) const
    {
        const auto view_of = [this](std::size_t index) -> const NodeView &
        {
            return views.at(index);
        };
        return find(ref.node).transform(view_of).and_then(
            [&ref](const NodeView & view)
            {
                return findPin(view, ref);
            });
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
        const NodeView & view = views.at(*index);
        const auto centre_of = [&](const PinView & pin)
        {
            return rect(*index).min + pin.offset; // pin offsets are relative to the node's corner
        };
        return findPin(view, ref).transform(centre_of);
    }

    /// @brief The curve of a link that need not be one of `links`; searches its pins. Right after an edit,
    /// when `link_ends` still belong to the flow before it, this one is to be used.
    /// @param[in] link  the link.
    /// @return the curve, or std::nullopt if a pin of the link does not exist.
    [[nodiscard]] std::optional<ui::Bezier> curve(const model::Link & link) const
    {
        const auto from = pinCenter(link.from);
        const auto to = pinCenter(link.to);
        if (!from.has_value() || !to.has_value())
        {
            return std::nullopt;
        }
        return linkCurve(*from, *to);
    }

    /// @brief The curve of a link.
    /// @param[in] link  the index of the link.
    /// @return the curve, or std::nullopt if a pin of the link does not exist.
    /// @pre @p link is a valid link index.
    [[nodiscard]] std::optional<ui::Bezier> curve(std::size_t link) const GFC_PRE(link < link_ends.size())
    {
        const auto curve_between = [this](const LinkEnds & ends)
        {
            return linkCurve(corners.at(ends.from.node) + ends.from.offset, corners.at(ends.to.node) + ends.to.offset);
        };
        return link_ends.at(link).transform(curve_between);
    }

    /// @brief The pill of a link's label, centred on the middle B(½) of its curve.
    /// @param[in] link  the index of the link.
    /// @return the rectangle in canvas coordinates, or std::nullopt if the link has no label or no curve.
    /// @pre @p link is a valid link index.
    [[nodiscard]] std::optional<ui::Rect> labelRect(std::size_t link) const GFC_PRE(link < link_ends.size())
    {
        const auto view = linkView(link);
        const auto points = curve(link);
        if (!view.has_value() || view->label.empty() || !points.has_value())
        {
            return std::nullopt;
        }
        const ui::Vec2 centre = bezierPoint(*points, 0.5F);
        const ui::Vec2 half = view->label_size * 0.5F;
        return ui::Rect::fromCorners(centre - half, centre + half);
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
    const auto unselected = [&](std::size_t index)
    {
        return !selection.contains(views.at(index).id);
    };
    std::ranges::stable_partition(order, unselected);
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

/// @brief Finds the pin closest to a point within a radius. Pins lie on the edges of their nodes, so only
/// nodes near the point are searched.
/// @param[in] scene   the drawn flow.
/// @param[in] point   the canvas point.
/// @param[in] radius  the largest distance in canvas units.
/// @return the pin, or std::nullopt.
/// @pre @p radius is not negative.
[[nodiscard]] std::optional<model::PinRef> pinAt(const Scene & scene, ui::Vec2 point, float radius) GFC_PRE(radius >= 0.0F)
{
    // Squared distances are compared with radius², which orders the same way as the distances but needs no
    // square root per pin.
    std::optional<model::PinRef> best;
    float best_distance = radius * radius;
    for (const auto & [index, view] : std::views::enumerate(scene.views))
    {
        const ui::Rect rect = scene.rect(static_cast<std::size_t>(index));
        if (!rect.expanded(radius).contains(point))
        {
            continue;
        }
        for (const PinView & pin : view.pins)
        {
            const float distance = ui::lengthSquared(rect.min + pin.offset - point);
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
/// @pre @p tolerance is not negative.
[[nodiscard]] std::optional<std::size_t> linkAt(const Scene & scene, ui::Vec2 point, float tolerance) GFC_PRE(tolerance >= 0.0F)
{
    std::optional<std::size_t> best;
    float best_distance = tolerance;
    for (std::size_t index = 0; index < scene.links.size(); ++index)
    {
        const auto curve = scene.curve(index);
        if (!curve.has_value() || !curveBounds(*curve).expanded(tolerance).contains(point))
        {
            continue;
        }
        const float distance = curveDistance(*curve, point);
        if (distance <= best_distance)
        {
            best_distance = distance;
            best = index;
        }
    }
    return best;
}

/// @brief Finds the topmost link label under a point (labels are drawn in link order, so the last one is
/// on top).
/// @param[in] scene  the drawn flow.
/// @param[in] point  the canvas point.
/// @return the index of the link, or std::nullopt.
[[nodiscard]] std::optional<std::size_t> linkLabelAt(const Scene & scene, ui::Vec2 point)
{
    for (const std::size_t index : std::views::iota(std::size_t{ 0 }, scene.links.size()) | std::views::reverse)
    {
        const auto rect = scene.labelRect(index);
        if (rect.has_value() && rect->contains(point))
        {
            return index;
        }
    }
    return std::nullopt;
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
