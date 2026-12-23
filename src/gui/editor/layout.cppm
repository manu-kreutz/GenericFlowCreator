module;

#include "gfc/contracts.hpp"

// Node positions: an automatic layered layout, and reading/writing positions in the flow's `layout`
// member. The layout member comes from user files, so reading it accepts anything (GUI-006).
export module gfc.editor:layout;

import std;
import gfc.core;
import gfc.data;
import gfc.model;
import gfc.ui;
import :node_view;

export namespace gfc::editor {

/// Position (top-left corner, canvas units) of every node, by node id.
using Positions = std::map<std::string, ui::Vec2, std::less<>>;

/// Largest coordinate accepted from a file; keeps the canvas maths finite.
inline constexpr float MAX_COORDINATE = 1.0e6F;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers): each default is named by its field
/// Distances of the automatic layout.
struct LayoutStyle
{
    float column_gap{ 90.0F }; ///< Horizontal space between columns.
    float row_gap{ 16.0F };    ///< Vertical space between nodes of a column.
};
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)

namespace detail {

/// @brief Tells whether all positions are finite.
/// @param[in] positions  the positions.
/// @return true if no coordinate is infinite or NaN.
[[nodiscard]] bool allFinite(const Positions & positions) noexcept
{
    const auto finite = [](ui::Vec2 position)
    {
        return ui::isFinite(position);
    };
    return std::ranges::all_of(positions | std::views::values, finite);
}

} // namespace detail

/// The automatic layout: a simplified layered (Sugiyama-style) layout in three phases.
///  1. Columns: every node is one column right of the rightmost node that feeds it (longest path).
///  2. Order: the nodes of each column are sorted so that links cross as little as possible.
///  3. Placement: columns go left to right; a node is centred on the nodes that feed it.
class LayeredLayout
{
public:
    /// The node sizes used where no node view is given.
    static constexpr ui::Vec2 FALLBACK_SIZE{ .x = 200.0F, .y = 80.0F };

    /// @brief Prepares the layout of a flow; everything the phases need is copied out of it (LNG-011).
    /// @param[in] flow   the flow.
    /// @param[in] views  the node views (for the sizes), in the order of `flow.nodes`; missing views get
    ///                   FALLBACK_SIZE.
    /// @param[in] style  the distances.
    LayeredLayout(const model::Flow & flow, std::span<const NodeView> views, const LayoutStyle & style) :
        _style(style),
        _sizes(sizesOf(flow, views)),
        _index(indexOf(flow)),
        _ids(idsOf(flow)),
        _feeders(feedersOf(flow, _index)),
        _targets(firstTargetsOf(flow, _index))
    {}

    /// @brief Phase 1: the column of every node. Sources (no linked inputs) are in column 0.
    /// @return the column per node, in the order of `flow.nodes`; every column is below the node count.
    [[nodiscard]] std::vector<std::size_t> columns() const
    {
        std::vector<std::size_t> columns(nodeCount(), 0);
        // Each round can only push columns right, and no column exceeds the node count, so at most
        // nodeCount() rounds are needed, also for cycles.
        for (std::size_t round = 0; round < nodeCount() && relaxColumns(columns); ++round)
        {
        }
        return columns;
    }

    /// @brief Runs all three phases.
    /// @return the position (top-left corner) of every node.
    [[nodiscard]] Positions positions() const GFC_POST(result : detail::allFinite(result))
    {
        return place(order(columns()));
    }

private:
    /// Per column the node indices, top first.
    using Columns = std::vector<std::vector<std::size_t>>;

    /// The node index per node id.
    using NodeIndex = std::map<std::string, std::size_t, std::less<>>;

    /// Where the first link that leaves a node ends.
    struct LinkTarget
    {
        std::size_t node{};      ///< Index of the fed node.
        std::size_t pin_index{}; ///< Index of the fed pin within its group.
    };

    /// @brief The ids of the nodes.
    /// @param[in] flow  the flow.
    /// @return the id per node, in the order of `flow.nodes`.
    [[nodiscard]] static std::vector<std::string> idsOf(const model::Flow & flow)
    {
        return flow.nodes | std::views::transform(&model::Node::id) | std::ranges::to<std::vector>();
    }

    /// @brief Finds, for every node, where the first link that leaves it ends.
    /// @param[in] flow   the flow.
    /// @param[in] index  the node index (indexOf).
    /// @return per node the target of its first outgoing link, or std::nullopt if it has none or the
    ///         link ends at an unknown node.
    [[nodiscard]] static std::vector<std::optional<LinkTarget>> firstTargetsOf(const model::Flow & flow, const NodeIndex & index)
    {
        const auto first_target = [&](const model::Node & node) -> std::optional<LinkTarget>
        {
            const core::OptionalRef<model::Link> link = core::findFirst(flow.links, node.id, &sourceNode);
            const auto target = link.has_value() ? index.find(link->to.node) : index.end();
            if (target == index.end())
            {
                return std::nullopt;
            }
            return LinkTarget{ .node = target->second, .pin_index = link->to.index };
        };
        return flow.nodes | std::views::transform(first_target) | std::ranges::to<std::vector>();
    }

    /// @brief The sizes of the nodes.
    /// @param[in] flow   the flow.
    /// @param[in] views  the node views, in the order of `flow.nodes`.
    /// @return the size per node; FALLBACK_SIZE where no view exists.
    [[nodiscard]] static std::vector<ui::Vec2> sizesOf(const model::Flow & flow, std::span<const NodeView> views)
    {
        std::vector<ui::Vec2> sizes(flow.nodes.size(), FALLBACK_SIZE);
        for (std::size_t node = 0; node < std::min(sizes.size(), views.size()); ++node)
        {
            sizes.at(node) = views.at(node).size;
        }
        return sizes;
    }

    /// @brief Indexes the nodes by id.
    /// @param[in] flow  the flow.
    /// @return the index into `flow.nodes` per node id (the first node of a duplicated id wins).
    [[nodiscard]] static NodeIndex indexOf(const model::Flow & flow)
    {
        NodeIndex index;
        for (const auto & [position, node] : std::views::enumerate(flow.nodes))
        {
            index.try_emplace(node.id, static_cast<std::size_t>(position));
        }
        return index;
    }

    /// @brief Lists, for every node, the distinct other nodes linked into its inputs.
    /// @param[in] flow   the flow.
    /// @param[in] index  the node index (indexOf).
    /// @return per node the indices of the nodes that feed it; links to unknown nodes and self-links are skipped.
    [[nodiscard]] static Columns feedersOf(const model::Flow & flow, const NodeIndex & index)
    {
        Columns feeders(flow.nodes.size());
        for (const model::Link & link : flow.links)
        {
            const auto from = index.find(link.from.node);
            const auto to = index.find(link.to.node);
            if (from == index.end() || to == index.end() || from->second == to->second)
            {
                continue;
            }
            std::vector<std::size_t> & sources = feeders.at(to->second);
            if (!std::ranges::contains(sources, from->second))
            {
                sources.push_back(from->second);
            }
        }
        return feeders;
    }

    /// @brief The number of nodes.
    /// @return the node count of the flow.
    [[nodiscard]] std::size_t nodeCount() const noexcept
    {
        return _sizes.size();
    }

    /// @brief One relaxation round of phase 1: column(v) = max(column(v), column(u) + 1) for every feeder u
    /// of v, but never at or beyond the node count (a longest path has fewer edges than nodes; only a
    /// cycle would push further).
    /// @param[in,out] columns  the column per node.
    /// @return true if a column changed.
    bool relaxColumns(std::vector<std::size_t> & columns) const
    {
        bool changed = false;
        for (std::size_t node = 0; node < nodeCount(); ++node)
        {
            for (const std::size_t source : _feeders.at(node))
            {
                const std::size_t right_of_source = columns.at(source) + 1;
                if (right_of_source > columns.at(node) && right_of_source < nodeCount())
                {
                    columns.at(node) = right_of_source;
                    changed = true;
                }
            }
        }
        return changed;
    }

    /// @brief Phase 2: sorts the nodes of every column, from the rightmost column to the left, so that a
    /// node sits at the height of the node it feeds.
    /// @param[in] columns  the column per node (phase 1).
    /// @return per column the node indices, top first.
    [[nodiscard]] Columns order(const std::vector<std::size_t> & columns) const
    {
        const std::size_t column_count = columns.empty() ? 0 : std::ranges::max(columns) + 1;
        Columns order(column_count);
        std::vector<double> rank(nodeCount(), 0.0); // position of a node within its sorted column
        for (std::size_t column = column_count; column-- > 0;)
        {
            order.at(column) = sortedColumn(columns, column, rank);
            for (const auto & [position, node] : std::views::enumerate(order.at(column)))
            {
                rank.at(node) = static_cast<double>(position);
            }
        }
        return order;
    }

    /// @brief Sorts the nodes of one column by their sort keys.
    /// @param[in] columns  the column per node.
    /// @param[in] column   the column to sort.
    /// @param[in] rank     the ranks of the nodes in the columns to the right (already sorted).
    /// @return the node indices of the column, top first; equal keys keep the order of `flow.nodes`.
    [[nodiscard]] std::vector<std::size_t>
        sortedColumn(const std::vector<std::size_t> & columns, std::size_t column, std::span<const double> rank) const
    {
        std::vector<std::pair<double, std::size_t>> keyed; // (sort key, node)
        for (std::size_t node = 0; node < nodeCount(); ++node)
        {
            if (columns.at(node) == column)
            {
                keyed.emplace_back(sortKey(node, rank), node);
            }
        }
        std::ranges::stable_sort(keyed, {}, &std::pair<double, std::size_t>::first);
        return keyed | std::views::values | std::ranges::to<std::vector>();
    }

    /// @brief The node a link starts at.
    /// @param[in] link  the link.
    /// @return the id of the link's output node.
    [[nodiscard]] static const std::string & sourceNode(const model::Link & link) noexcept
    {
        return link.from.node;
    }

    /// @brief The sort key of a node in phase 2.
    /// @param[in] node  the node index.
    /// @param[in] rank  the ranks of the nodes in the columns to the right.
    /// @return the key; smaller keys go higher up.
    [[nodiscard]] double sortKey(std::size_t node, std::span<const double> rank) const
    {
        constexpr double PIN_SLOTS = 1000.0; // more input pins than this per node do not occur
        constexpr double UNLINKED = 1.0e9;   // beyond every key of a linked node
        // A node follows the first node it feeds: key = rank(target) · PIN_SLOTS + target pin index, so
        // nodes feeding the same target are ordered like the target's input pins. Nodes that feed nothing
        // go last, in the order of `flow.nodes`: key = UNLINKED + node index.
        const std::optional<LinkTarget> & target = _targets.at(node);
        if (!target.has_value())
        {
            return UNLINKED + static_cast<double>(node);
        }
        return (rank.at(target->node) * PIN_SLOTS) + static_cast<double>(target->pin_index);
    }

    /// @brief Phase 3: places the sorted columns from left to right.
    /// @param[in] order  per column the node indices, top first (phase 2).
    /// @return the position of every node.
    [[nodiscard]] Positions place(const Columns & order) const
    {
        Positions positions;
        float x = 0.0F;
        for (const std::vector<std::size_t> & column : order)
        {
            // The next column starts right of the widest node of this one: x' = x + widest + column_gap.
            const float widest = placeColumn(column, x, positions);
            x += widest + _style.column_gap;
        }
        return positions;
    }

    /// @brief Places the nodes of one column, top to bottom: each node wants to be centred on its feeders
    /// and moves down as far as needed to stay below the node above it.
    /// @param[in]     column     the node indices, top first.
    /// @param[in]     x          the left edge of the column.
    /// @param[in,out] positions  the positions so far; the column's nodes are added.
    /// @return the width of the widest node of the column.
    float placeColumn(std::span<const std::size_t> column, float x, Positions & positions) const
    {
        float next_free = 0.0F; // top of the free space below the last placed node
        float widest = 0.0F;
        for (const std::size_t node : column)
        {
            const ui::Vec2 size = _sizes.at(node);
            // Centring on the feeders: top = centre − height / 2.
            const auto top_of_centred = [size](float centre)
            {
                return centre - (size.y * 0.5F);
            };
            const float wanted = feederCentre(node, positions).transform(top_of_centred).value_or(next_free);
            const float y = std::max(wanted, next_free);
            positions.insert_or_assign(_ids.at(node), ui::Vec2{ .x = x, .y = y });
            next_free = y + size.y + _style.row_gap;
            widest = std::max(widest, size.x);
        }
        return widest;
    }

    /// @brief The mean vertical centre of the already placed nodes that feed a node.
    /// @param[in] node       the node index.
    /// @param[in] positions  the positions so far.
    /// @return (Σ (top_u + height_u / 2)) / k over the k placed feeders u, or nothing if none is placed.
    [[nodiscard]] std::optional<float> feederCentre(std::size_t node, const Positions & positions) const
    {
        float sum = 0.0F;
        std::size_t count = 0;
        for (const std::size_t feeder : _feeders.at(node))
        {
            const auto placed = positions.find(_ids.at(feeder));
            if (placed != positions.end())
            {
                sum += placed->second.y + (_sizes.at(feeder).y * 0.5F);
                ++count;
            }
        }
        if (count == 0)
        {
            return std::nullopt;
        }
        return sum / static_cast<float>(count);
    }

    LayoutStyle _style;                              ///< The distances.
    std::vector<ui::Vec2> _sizes;                    ///< Size per node.
    NodeIndex _index;                                ///< Node index per id.
    std::vector<std::string> _ids;                   ///< Id per node.
    Columns _feeders;                                ///< Feeding nodes per node.
    std::vector<std::optional<LinkTarget>> _targets; ///< Target of the first outgoing link per node.
};

/// @brief Computes the column of every node (phase 1 of LayeredLayout).
/// @param[in] flow  the flow.
/// @return the column per node, in the order of `flow.nodes`.
[[nodiscard]] std::vector<std::size_t> layoutColumns(const model::Flow & flow)
{
    return LayeredLayout{ flow, {}, {} }.columns();
}

/// @brief Arranges all nodes in columns from the sources on the left to the sinks on the right.
/// @param[in] flow   the flow.
/// @param[in] views  the node views (for the sizes), in the order of `flow.nodes`.
/// @param[in] style  the distances.
/// @return the position of every node.
[[nodiscard]] Positions autoLayout(const model::Flow & flow, std::span<const NodeView> views, const LayoutStyle & style = {})
{
    return LayeredLayout{ flow, views, style }.positions();
}

namespace detail {

/// @brief Reads one coordinate of a stored position.
/// @param[in] entry  the stored position, e.g. `{"x": 1, "y": 2}`.
/// @param[in] key    "x" or "y".
/// @return the coordinate, or nothing if it is missing, not a number, not finite or beyond MAX_COORDINATE.
[[nodiscard]] std::optional<float> readCoordinate(const data::Value & entry, std::string_view key)
{
    const auto number = entry.find(key).and_then(&data::Value::asNumber);
    if (!number.has_value() || !std::isfinite(*number) || std::abs(*number) > static_cast<double>(MAX_COORDINATE))
    {
        return std::nullopt;
    }
    return static_cast<float>(*number);
}

/// @brief Writes one position, rounded to whole canvas units so that saved files stay readable and stable.
/// @param[in] position  the position.
/// @return `{"x": round(x), "y": round(y)}`.
[[nodiscard]] data::Value positionValue(ui::Vec2 position)
{
    const data::Value x{ static_cast<double>(std::round(position.x)) };
    const data::Value y{ static_cast<double>(std::round(position.y)) };
    return data::object({ { .key = "x", .value = x }, { .key = "y", .value = y } });
}

} // namespace detail

/// The member of a flow's layout member that holds the node positions.
inline constexpr std::string_view POSITIONS_KEY = "nodes";

/// @brief Finds the stored node positions of a flow's layout member.
/// @param[in] layout  the layout member.
/// @return one member per node, or std::nullopt if there is no object of positions.
[[nodiscard]] core::OptionalRef<data::Object> storedPositions(const data::Value & layout)
{
    return layout.find(POSITIONS_KEY).and_then(&data::Value::asObject);
}

/// @brief Finds the stored node positions of a flow's layout member, to change them.
/// @param[in] layout  the layout member.
/// @return one member per node, or std::nullopt if there is no object of positions.
[[nodiscard]] std::optional<data::Object &> storedPositions(data::Value & layout)
{
    if (!std::holds_alternative<data::Object>(layout.content))
    {
        return std::nullopt;
    }
    auto & members = std::get<data::Object>(layout.content);
    const auto nodes = std::ranges::find(members, POSITIONS_KEY, &data::Member::key);
    if (nodes == members.end() || !std::holds_alternative<data::Object>(nodes->value.content))
    {
        return std::nullopt;
    }
    return std::get<data::Object>(nodes->value.content);
}

/// @brief Copies a flow's layout member without the node positions.
/// @param[in] layout  the layout member.
/// @return the copy; an object of positions is empty in it.
[[nodiscard]] data::Value withoutPositions(const data::Value & layout)
{
    if (!storedPositions(layout).has_value())
    {
        return layout;
    }
    const auto without = [](const data::Member & member)
    {
        return member.key == POSITIONS_KEY ? data::Member{ .key = member.key, .value = { data::Object{} } } : member;
    };
    return data::Value{ *layout.asObject() | std::views::transform(without) | std::ranges::to<data::Object>() };
}

/// @brief Reads node positions from a flow's layout member: `{"nodes": {"<id>": {"x": 1, "y": 2}}}`.
/// Malformed entries, non-finite numbers and coordinates beyond MAX_COORDINATE are skipped.
/// @param[in] layout  the layout member.
/// @return the valid positions found.
[[nodiscard]] Positions readPositions(const data::Value & layout) GFC_POST(result : detail::allFinite(result))
{
    Positions positions;
    const auto nodes = storedPositions(layout);
    if (!nodes.has_value())
    {
        return positions;
    }
    for (const data::Member & member : *nodes)
    {
        const auto x = detail::readCoordinate(member.value, "x");
        const auto y = detail::readCoordinate(member.value, "y");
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
        nodes.push_back({ .key = id, .value = detail::positionValue(position) });
    }
    data::Object members = layout.asObject().value_or(data::Object{});
    const auto is_nodes = [](const data::Member & member)
    {
        return member.key == POSITIONS_KEY;
    };
    std::erase_if(members, is_nodes);
    members.push_back({ .key = std::string{ POSITIONS_KEY }, .value = { std::move(nodes) } });
    return data::Value{ std::move(members) };
}

/// @brief Gives every node a position: stored positions where valid, the automatic layout otherwise.
/// @param[in] flow    the flow.
/// @param[in] views   the node views, in the order of `flow.nodes`.
/// @param[in] stored  the positions read from the flow.
/// @return a position for every node and none for nodes that do not exist.
[[nodiscard]] Positions completePositions(const model::Flow & flow, std::span<const NodeView> views, const Positions & stored)
{
    const auto is_stored = [&stored](const model::Node & node)
    {
        return stored.contains(node.id);
    };
    const bool all_stored = std::ranges::all_of(flow.nodes, is_stored);
    Positions automatic = all_stored ? Positions{} : autoLayout(flow, views);
    Positions positions;
    for (const model::Node & node : flow.nodes)
    {
        const auto found = stored.find(node.id);
        positions.insert_or_assign(node.id, found != stored.end() ? found->second : automatic.at(node.id));
    }
    return positions;
}

/// @brief Computes the canvas area covered by all nodes: the union of their rectangles.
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
