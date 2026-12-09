/// Node positions: an automatic layered layout, and reading/writing positions in the flow's `layout`
/// member. The layout member comes from user files, so reading it accepts anything (GUI-006).
export module gfc.editor:layout;

import std;
import gfc.data;
import gfc.model;
import gfc.ui;
import :node_view;

export namespace gfc::editor {

/// Position (top-left corner, canvas units) of every node, by node id.
using Positions = std::map<std::string, ui::Vec2, std::less<>>;

/// Largest coordinate accepted from a file; keeps the canvas maths finite.
inline constexpr float MAX_COORDINATE = 1.0e6F;

/// Distances of the automatic layout.
struct LayoutStyle
{
    float column_gap{ 90.0F }; ///< Horizontal space between columns.
    float row_gap{ 16.0F };    ///< Vertical space between nodes of a column.
};

namespace detail {

/// @brief Finds the index of a node.
/// @param[in] flow  the flow.
/// @param[in] id    the node id.
/// @return the index into `flow.nodes`, or std::nullopt.
[[nodiscard]] std::optional<std::size_t> nodeIndex(const model::Flow & flow, std::string_view id)
{
    const auto found = std::ranges::find(flow.nodes, id, &model::Node::id);
    return found == flow.nodes.end() ? std::nullopt : std::optional{ static_cast<std::size_t>(found - flow.nodes.begin()) };
}

/// @brief Lists, for every node, the distinct other nodes linked into its inputs.
/// @param[in] flow  the flow.
/// @return per node (in the order of `flow.nodes`) the indices of the nodes that feed it.
[[nodiscard]] std::vector<std::vector<std::size_t>> feeders(const model::Flow & flow)
{
    std::vector<std::vector<std::size_t>> result(flow.nodes.size());
    for (const model::Link & link : flow.links)
    {
        const auto from = nodeIndex(flow, link.from.node);
        const auto to = nodeIndex(flow, link.to.node);
        if (from.has_value() && to.has_value() && *from != *to && !std::ranges::contains(result.at(*to), *from))
        {
            result.at(*to).push_back(*from);
        }
    }
    return result;
}

/// @brief Moves every node right of its feeders, once.
/// @param[in]     feeding  per node the indices of its feeders.
/// @param[in,out] columns  the column per node.
/// @return true if a column changed.
bool relaxColumns(const std::vector<std::vector<std::size_t>> & feeding, std::vector<std::size_t> & columns)
{
    bool changed = false;
    const std::size_t limit = columns.size(); // no path is longer than the node count, even with cycles
    for (const auto & [node, sources] : std::views::enumerate(feeding))
    {
        std::size_t & column = columns.at(static_cast<std::size_t>(node));
        for (const std::size_t source : sources)
        {
            if (columns.at(source) + 1 > column && columns.at(source) + 1 < limit)
            {
                column = columns.at(source) + 1;
                changed = true;
            }
        }
    }
    return changed;
}

} // namespace detail

/// @brief Computes the column of every node: sources (nodes whose inputs are not linked) in column 0,
/// every other node one column right of the rightmost node that feeds it. Columns stay below the node
/// count, so cycles cannot make this loop forever.
/// @param[in] flow  the flow.
/// @return the column per node, in the order of `flow.nodes`.
[[nodiscard]] std::vector<std::size_t> layoutColumns(const model::Flow & flow)
{
    const auto feeding = detail::feeders(flow);
    std::vector<std::size_t> columns(flow.nodes.size(), 0);
    for (std::size_t round = 0; round < columns.size() && detail::relaxColumns(feeding, columns); ++round)
    {
    }
    return columns;
}

namespace detail {

/// @brief Sorts the nodes of every column, right to left: a node follows the rank of the node it feeds,
/// then the index of the pin it feeds, so links do not cross where avoidable. Unlinked nodes go last.
/// @param[in] flow     the flow.
/// @param[in] columns  the column per node (layoutColumns).
/// @return per column the node indices, top first.
[[nodiscard]] std::vector<std::vector<std::size_t>> columnOrder(const model::Flow & flow, std::span<const std::size_t> columns)
{
    const std::size_t column_count = columns.empty() ? 0 : std::ranges::max(columns) + 1;
    std::vector<std::vector<std::size_t>> order(column_count);
    std::vector<double> rank(flow.nodes.size(), 0.0);
    const auto sort_key = [&](std::size_t node)
    {
        const auto link = std::ranges::find(flow.links,
                                            flow.nodes.at(node).id,
                                            [](const model::Link & candidate)
                                            {
                                                return candidate.from.node;
                                            });
        const auto target = link == flow.links.end() ? std::nullopt : nodeIndex(flow, link->to.node);
        return target.has_value() ? (rank.at(*target) * 1000.0) + static_cast<double>(link->to.index) : 1.0e9 + static_cast<double>(node);
    };
    for (std::size_t column = column_count; column-- > 0;)
    {
        for (std::size_t node = 0; node < flow.nodes.size(); ++node)
        {
            if (columns[node] == column)
            {
                rank.at(node) = sort_key(node);
                order.at(column).push_back(node);
            }
        }
        std::ranges::stable_sort(order.at(column),
                                 {},
                                 [&](std::size_t node)
                                 {
                                     return rank.at(node);
                                 });
        for (const auto & [position, node] : std::views::enumerate(order.at(column)))
        {
            rank.at(node) = static_cast<double>(position);
        }
    }
    return order;
}

/// @brief Places the sorted columns from left to right. A node is centred on the nodes that feed it, unless
/// that would overlap the node above it.
/// @param[in] flow   the flow.
/// @param[in] sizes  the size of every node, in the order of `flow.nodes`.
/// @param[in] order  per column the node indices, top first.
/// @param[in] style  the distances.
/// @return the position of every node.
[[nodiscard]] Positions placeColumns(const model::Flow & flow,
                                     std::span<const ui::Vec2> sizes,
                                     const std::vector<std::vector<std::size_t>> & order,
                                     const LayoutStyle & style)
{
    Positions positions;
    const auto feeder_centre = [&](std::size_t node) -> std::optional<float>
    {
        float sum = 0.0F;
        std::size_t count = 0;
        for (const model::Link & link : flow.links
                                            | std::views::filter(
                                                [&](const model::Link & candidate)
                                                {
                                                    return candidate.to.node == flow.nodes.at(node).id;
                                                }))
        {
            const auto feeder = nodeIndex(flow, link.from.node);
            if (const auto placed = positions.find(link.from.node); feeder.has_value() && placed != positions.end())
            {
                sum += placed->second.y + (sizes[*feeder].y * 0.5F);
                ++count;
            }
        }
        return count == 0 ? std::nullopt : std::optional{ sum / static_cast<float>(count) };
    };
    float x = 0.0F;
    for (const std::vector<std::size_t> & column : order)
    {
        float next_free = 0.0F;
        float widest = 0.0F;
        for (const std::size_t node : column)
        {
            const float wanted = feeder_centre(node)
                                     .transform(
                                         [&](float centre)
                                         {
                                             return centre - (sizes[node].y * 0.5F);
                                         })
                                     .value_or(next_free);
            const float y = std::max(wanted, next_free);
            positions.insert_or_assign(flow.nodes.at(node).id, ui::Vec2{ .x = x, .y = y });
            next_free = y + sizes[node].y + style.row_gap;
            widest = std::max(widest, sizes[node].x);
        }
        x += widest + style.column_gap;
    }
    return positions;
}

} // namespace detail

/// @brief Arranges all nodes in columns from the sources on the left to the sinks on the right
/// (layoutColumns, then detail::columnOrder, then detail::placeColumns).
/// @param[in] flow   the flow.
/// @param[in] views  the node views (for the sizes), in the order of `flow.nodes`.
/// @param[in] style  the distances.
/// @return the position of every node.
[[nodiscard]] Positions autoLayout(const model::Flow & flow, std::span<const NodeView> views, const LayoutStyle & style = {})
{
    constexpr ui::Vec2 FALLBACK_SIZE{ .x = 200.0F, .y = 80.0F };
    const std::vector<ui::Vec2> sizes = std::views::iota(std::size_t{ 0 }, flow.nodes.size())
                                        | std::views::transform(
                                            [&](std::size_t node)
                                            {
                                                return node < views.size() ? views[node].size : FALLBACK_SIZE;
                                            })
                                        | std::ranges::to<std::vector>();
    const std::vector<std::size_t> columns = layoutColumns(flow);
    return detail::placeColumns(flow, sizes, detail::columnOrder(flow, columns), style);
}

/// @brief Reads node positions from a flow's layout member: `{"nodes": {"<id>": {"x": 1, "y": 2}}}`.
/// Malformed entries, non-finite numbers and coordinates beyond MAX_COORDINATE are skipped.
/// @param[in] layout  the layout member.
/// @return the valid positions found.
[[nodiscard]] Positions readPositions(const data::Value & layout)
{
    Positions positions;
    const auto nodes = layout.find("nodes").and_then(&data::Value::asObject);
    if (!nodes.has_value())
    {
        return positions;
    }
    const auto coordinate = [](const data::Value & entry, std::string_view key) -> std::optional<float>
    {
        const auto number = entry.find(key).and_then(&data::Value::asNumber);
        if (!number.has_value() || !std::isfinite(*number) || std::abs(*number) > static_cast<double>(MAX_COORDINATE))
        {
            return std::nullopt;
        }
        return static_cast<float>(*number);
    };
    for (const data::Member & member : *nodes)
    {
        const auto x = coordinate(member.value, "x");
        const auto y = coordinate(member.value, "y");
        if (x.has_value() && y.has_value())
        {
            positions.insert_or_assign(member.key, ui::Vec2{ .x = *x, .y = *y });
        }
    }
    return positions;
}

/// @brief Writes node positions into a layout member, keeping its other members.
/// @param[in] layout     the current layout member (any value; a non-object is replaced).
/// @param[in] positions  the positions; coordinates are rounded to whole units.
/// @return the new layout member.
[[nodiscard]] data::Value writePositions(const data::Value & layout, const Positions & positions)
{
    data::Object nodes;
    nodes.reserve(positions.size());
    for (const auto & [id, position] : positions)
    {
        nodes.push_back({ .key = id,
                          .value = data::object({ { .key = "x", .value = { static_cast<double>(std::round(position.x)) } },
                                                  { .key = "y", .value = { static_cast<double>(std::round(position.y)) } } }) });
    }
    data::Object members = layout.asObject().value_or(data::Object{});
    std::erase_if(members,
                  [](const data::Member & member)
                  {
                      return member.key == "nodes";
                  });
    members.push_back({ .key = "nodes", .value = { std::move(nodes) } });
    return data::Value{ std::move(members) };
}

/// @brief Gives every node a position: stored positions where valid, the automatic layout otherwise.
/// @param[in] flow    the flow.
/// @param[in] views   the node views, in the order of `flow.nodes`.
/// @param[in] stored  the positions read from the flow.
/// @return a position for every node and none for nodes that do not exist.
[[nodiscard]] Positions completePositions(const model::Flow & flow, std::span<const NodeView> views, const Positions & stored)
{
    const bool all_stored = std::ranges::all_of(flow.nodes,
                                                [&](const model::Node & node)
                                                {
                                                    return stored.contains(node.id);
                                                });
    Positions automatic = all_stored ? Positions{} : autoLayout(flow, views);
    Positions positions;
    for (const model::Node & node : flow.nodes)
    {
        const auto found = stored.find(node.id);
        positions.insert_or_assign(node.id, found != stored.end() ? found->second : automatic.at(node.id));
    }
    return positions;
}

/// @brief Computes the canvas area covered by all nodes.
/// @param[in] views      the node views.
/// @param[in] positions  their positions.
/// @return the bounding rectangle, or std::nullopt if there are no nodes.
[[nodiscard]] std::optional<ui::Rect> bounds(std::span<const NodeView> views, const Positions & positions)
{
    std::optional<ui::Rect> result;
    for (const NodeView & view : views)
    {
        const auto position = positions.find(view.id);
        if (position == positions.end())
        {
            continue;
        }
        const ui::Rect rect = ui::Rect::fromSize(position->second, view.size);
        result = result.has_value() ? ui::unite(*result, rect) : rect;
    }
    return result;
}

} // namespace gfc::editor
