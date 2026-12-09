module;

#include "gfc/contracts.hpp"

/// Undo and redo for value types: a flow is a value, so the history is simply a list of flows.
export module gfc.editor:history;

import std;

export namespace gfc::editor {

/// A bounded undo/redo history of values.
/// @tparam T  the stored value type.
template<std::regular T>
class History
{
public:
    static constexpr std::size_t DEFAULT_LIMIT = 200; ///< Undo steps kept unless the owner says otherwise.

    /// @brief Starts a history.
    /// @param[in] initial  the current value.
    /// @param[in] limit    the largest number of undo steps kept; older ones are dropped.
    /// @pre @p limit is positive.
    explicit History(T initial, std::size_t limit = DEFAULT_LIMIT) :
        _limit(limit)
    {
        GFC_ASSERT(limit > 0); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        _states.push_back(std::move(initial));
    }

    /// @brief The current value.
    /// @return the value at the current position.
    [[nodiscard]] const T & current() const noexcept
    {
        return _states.at(_position);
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
        _states.erase(_states.begin() + static_cast<std::ptrdiff_t>(_position) + 1, _states.end());
        _states.push_back(std::move(value));
        if (_states.size() > _limit + 1)
        {
            _states.erase(_states.begin());
        }
        _position = _states.size() - 1;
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
        return _position + 1 < _states.size();
    }

    /// @brief Goes back one step.
    /// @return the now current value.
    /// @pre a step can be undone.
    const T & undo()
    {
        GFC_ASSERT(canUndo()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        --_position;
        return current();
    }

    /// @brief Goes forward one step.
    /// @return the now current value.
    /// @pre a step can be redone.
    const T & redo()
    {
        GFC_ASSERT(canRedo()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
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
    std::vector<T> _states;  ///< All values, oldest first.
    std::size_t _position{}; ///< Index of the current value.
    std::size_t _limit;      ///< Largest number of undo steps.
};

} // namespace gfc::editor
