// The difference between two versions of a flow, so that an undo step stores what an edit changed and not the
// whole flow again.
export module gfc.editor:flow_change;

import std;
import gfc.data;
import gfc.model;
import :history;
import :layout;

export namespace gfc::editor {

/// The difference between two versions of a list, as the pieces that differ. Applying it to one version gives
/// exactly the other one.
/// @tparam T  the element type.
template<std::regular T>
class ListChange
{
public:
    /// @brief Compares two versions of a list.
    ///
    /// Equal elements are skipped in pairs. At a difference, elements of the longer rest are taken until both
    /// rests are equally long, then elements of both. That finds the smallest difference for what an edit does
    /// (only adding, only removing or only replacing elements), and a correct one for everything else.
    /// @param[in] before  the older version.
    /// @param[in] after   the newer version.
    /// @return the difference.
    [[nodiscard]] static ListChange between(std::span<const T> before, std::span<const T> after)
    {
        ListChange change;
        std::size_t old_position = 0;
        std::size_t new_position = 0;
        bool in_piece = false;
        while (old_position < before.size() || new_position < after.size())
        {
            const std::size_t old_rest = before.size() - old_position;
            const std::size_t new_rest = after.size() - new_position;
            if (old_rest > 0 && new_rest > 0 && before.at(old_position) == after.at(new_position))
            {
                ++old_position;
                ++new_position;
                in_piece = false;
                continue;
            }
            if (!in_piece)
            {
                change._pieces.push_back({ .before = { old_position, {} }, .after = { new_position, {} } });
                in_piece = true;
            }
            Piece & piece = change._pieces.back();
            if (old_rest >= new_rest)
            {
                piece.before.elements.push_back(before.at(old_position));
                ++old_position;
            }
            if (new_rest >= old_rest)
            {
                piece.after.elements.push_back(after.at(new_position));
                ++new_position;
            }
        }
        return change;
    }

    /// @brief Turns the older version into the newer one.
    /// @param[in,out] list  the older version.
    void apply(std::vector<T> & list) const
    {
        exchange(list, Direction::TO_NEWER);
    }

    /// @brief Turns the newer version into the older one.
    /// @param[in,out] list  the newer version.
    void revert(std::vector<T> & list) const
    {
        exchange(list, Direction::TO_OLDER);
    }

private:
    /// Which version a list is turned into.
    enum class Direction : std::uint8_t
    {
        TO_NEWER,
        TO_OLDER,
    };

    /// A run of elements of one version.
    struct Run
    {
        std::size_t position{};  ///< Index of the first element.
        std::vector<T> elements; ///< The elements; none if the other version only has more.
    };

    /// A place where the versions differ.
    struct Piece
    {
        Run before; ///< The elements of the older version.
        Run after;  ///< What the newer version has instead.
    };

    /// @brief Replaces the elements of one version by those of the other.
    /// @param[in,out] list   one version; becomes the other.
    /// @param[in] direction  which version it becomes.
    void exchange(std::vector<T> & list, Direction direction) const
    {
        if (_pieces.empty())
        {
            return;
        }
        std::vector<T> result;
        result.reserve(list.size());
        auto kept = list.begin(); // first element of `list` that is not dealt with yet
        for (const Piece & piece : _pieces)
        {
            const Run & old_run = direction == Direction::TO_NEWER ? piece.before : piece.after;
            const Run & new_run = direction == Direction::TO_NEWER ? piece.after : piece.before;
            const auto start = list.begin() + static_cast<std::ptrdiff_t>(old_run.position);
            std::ranges::move(kept, start, std::back_inserter(result));
            result.append_range(new_run.elements);
            kept = start + static_cast<std::ptrdiff_t>(old_run.elements.size());
        }
        std::ranges::move(kept, list.end(), std::back_inserter(result));
        list = std::move(result);
    }

    std::vector<Piece> _pieces; ///< The differences, front to back.
};

/// The difference between two versions of a flow's layout member. The node positions make up nearly all of it
/// and an edit moves few of them, so they are compared one by one; the rest is stored whole if it differs.
class LayoutChange
{
public:
    /// @brief Compares two versions of a layout member.
    /// @param[in] before  the older version.
    /// @param[in] after   the newer version.
    /// @return the difference.
    [[nodiscard]] static LayoutChange between(const data::Value & before, const data::Value & after)
    {
        const data::Object none;
        LayoutChange change;
        change._positions =
            ListChange<data::Member>::between(storedPositions(before).value_or(none), storedPositions(after).value_or(none));
        data::Value old_frame = withoutPositions(before);
        data::Value new_frame = withoutPositions(after);
        if (old_frame != new_frame)
        {
            change._frame.emplace(std::move(old_frame), std::move(new_frame));
        }
        return change;
    }

    /// @brief Turns the older version into the newer one.
    /// @param[in,out] layout  the older version.
    void apply(data::Value & layout) const
    {
        data::Object positions = takePositions(layout);
        _positions.apply(positions);
        if (_frame.has_value())
        {
            layout = _frame->second;
        }
        putPositions(layout, std::move(positions));
    }

    /// @brief Turns the newer version into the older one.
    /// @param[in,out] layout  the newer version.
    void revert(data::Value & layout) const
    {
        data::Object positions = takePositions(layout);
        _positions.revert(positions);
        if (_frame.has_value())
        {
            layout = _frame->first;
        }
        putPositions(layout, std::move(positions));
    }

private:
    /// @brief Moves the node positions out of a layout member.
    /// @param[in,out] layout  the layout member; its positions are empty afterwards.
    /// @return the positions; none if it has no object of positions.
    [[nodiscard]] static data::Object takePositions(data::Value & layout)
    {
        const auto stored = storedPositions(layout);
        return stored.has_value() ? std::exchange(*stored, {}) : data::Object{};
    }

    /// @brief Moves node positions into a layout member.
    /// @param[in,out] layout  the layout member; without an object of positions it had none in this version.
    /// @param[in] positions   the positions.
    static void putPositions(data::Value & layout, data::Object positions)
    {
        if (const auto stored = storedPositions(layout); stored.has_value())
        {
            *stored = std::move(positions);
        }
    }

    ListChange<data::Member> _positions;                       ///< The positions that differ.
    std::optional<std::pair<data::Value, data::Value>> _frame; ///< Both versions of the layout without its positions, if they differ.
};

/// The difference between two versions of a flow. Its size grows with the edit, not with the flow.
class FlowChange
{
public:
    /// @brief Compares two versions of a flow.
    /// @param[in] before  the older version.
    /// @param[in] after   the newer version.
    /// @return the difference.
    [[nodiscard]] static FlowChange between(const model::Flow & before, const model::Flow & after)
    {
        FlowChange change;
        if (before.schema != after.schema)
        {
            change._schema.emplace(before.schema, after.schema);
        }
        change._libraries = ListChange<std::string>::between(before.libraries, after.libraries);
        change._nodes = ListChange<model::Node>::between(before.nodes, after.nodes);
        change._links = ListChange<model::Link>::between(before.links, after.links);
        change._checks = ListChange<model::FlowCheck>::between(before.checks, after.checks);
        change._layout = LayoutChange::between(before.layout, after.layout);
        return change;
    }

    /// @brief Turns the older version into the newer one.
    /// @param[in,out] flow  the older version.
    void apply(model::Flow & flow) const
    {
        if (_schema.has_value())
        {
            flow.schema = _schema->second;
        }
        _libraries.apply(flow.libraries);
        _nodes.apply(flow.nodes);
        _links.apply(flow.links);
        _checks.apply(flow.checks);
        _layout.apply(flow.layout);
    }

    /// @brief Turns the newer version into the older one.
    /// @param[in,out] flow  the newer version.
    void revert(model::Flow & flow) const
    {
        if (_schema.has_value())
        {
            flow.schema = _schema->first;
        }
        _libraries.revert(flow.libraries);
        _nodes.revert(flow.nodes);
        _links.revert(flow.links);
        _checks.revert(flow.checks);
        _layout.revert(flow.layout);
    }

private:
    std::optional<std::pair<std::string, std::string>> _schema; ///< Both schema addresses, if they differ.
    ListChange<std::string> _libraries;                         ///< The libraries that differ.
    ListChange<model::Node> _nodes;                             ///< The nodes that differ.
    ListChange<model::Link> _links;                             ///< The links that differ.
    ListChange<model::FlowCheck> _checks;                       ///< The checks that differ.
    LayoutChange _layout;                                       ///< The layout data that differs.
};

/// The undo history of a flow; a step stores only what the edit changed.
using FlowHistory = History<model::Flow, FlowChange>;

} // namespace gfc::editor
