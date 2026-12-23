module;

#include "gfc/contracts.hpp"

// Undo and redo for value types: the current value and the changes that lead to it and beyond it.
export module gfc.editor:history;

import std;

export namespace gfc::editor {

/// @brief The difference between two versions of a value, which turns either version into the other.
template<typename C, typename T>
concept ChangeOf = std::movable<C> && requires(const C & change, T & value, const T & version) {
    { C::between(version, version) } -> std::same_as<C>;
    { change.apply(value) } -> std::same_as<void>;
    { change.revert(value) } -> std::same_as<void>;
};

/// The simplest change: both versions, for small values.
/// @tparam T  the value type.
template<std::regular T>
struct Replacement
{
    T before; ///< The older version.
    T after;  ///< The newer version.

    /// @brief Stores two versions.
    /// @param[in] before  the older version.
    /// @param[in] after   the newer version.
    /// @return the change.
    [[nodiscard]] static Replacement between(const T & before, const T & after)
    {
        return { .before = before, .after = after };
    }

    /// @brief Turns the older version into the newer one.
    /// @param[out] value  the older version.
    void apply(T & value) const
    {
        value = after;
    }

    /// @brief Turns the newer version into the older one.
    /// @param[out] value  the newer version.
    void revert(T & value) const
    {
        value = before;
    }
};

/// A bounded undo/redo history of a value.
/// @tparam T       the value type.
/// @tparam Change  how a step is stored; for large values a type that keeps only what differs.
template<std::regular T, ChangeOf<T> Change = Replacement<T>>
class History
{
public:
    static constexpr std::size_t DEFAULT_LIMIT = 200; ///< Undo steps kept unless the owner says otherwise.

    /// @brief Starts a history.
    /// @param[in] initial  the current value.
    /// @param[in] limit    the largest number of undo steps kept; older ones are dropped.
    /// @pre @p limit is positive.
    explicit History(T initial, std::size_t limit = DEFAULT_LIMIT) :
        _current(std::move(initial)),
        _limit(limit)
    {
        GFC_ASSERT(limit > 0); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
    }

    /// @brief The current value.
    /// @return the value at the current position.
    [[nodiscard]] const T & current() const noexcept
    {
        return _current;
    }

    /// @brief Records a new value. Discards the redo steps; ignores a value equal to the current one.
    /// @param[in] value  the new current value.
    /// @return true if the value was recorded.
    bool push(T value)
    {
        if (value == current())
        {
            return false;
        }
        _changes.erase(_changes.begin() + static_cast<std::ptrdiff_t>(_position), _changes.end());
        _changes.push_back(Change::between(_current, value));
        if (_changes.size() > _limit)
        {
            _changes.erase(_changes.begin());
        }
        _position = _changes.size();
        _current = std::move(value);
        return true;
    }

    /// @brief Tells whether a step can be undone.
    /// @return true if an older value exists.
    [[nodiscard]] bool canUndo() const noexcept
    {
        return _position > 0;
    }

    /// @brief Tells whether a step can be redone.
    /// @return true if a newer value exists.
    [[nodiscard]] bool canRedo() const noexcept
    {
        return _position < _changes.size();
    }

    /// @brief Goes back one step.
    /// @return the now current value.
    /// @pre a step can be undone.
    const T & undo()
    {
        GFC_ASSERT(canUndo()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        --_position;
        _changes.at(_position).revert(_current);
        return current();
    }

    /// @brief Goes forward one step.
    /// @return the now current value.
    /// @pre a step can be redone.
    const T & redo()
    {
        GFC_ASSERT(canRedo()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        _changes.at(_position).apply(_current);
        ++_position;
        return current();
    }

    /// @brief Number of steps that can be undone.
    /// @return the undo depth.
    [[nodiscard]] std::size_t undoCount() const noexcept
    {
        return _position;
    }

private:
    T _current;                   ///< The current value.
    std::vector<Change> _changes; ///< All steps, oldest first: those before `_position` can be undone, the others redone.
    std::size_t _position{};      ///< Number of steps that lead to the current value.
    std::size_t _limit;           ///< Largest number of undo steps.
};

} // namespace gfc::editor
