module;

#include "gfc/contracts.hpp"

// When the main loop tries to replace a lost graphics device, and when it gives up (GUI-013). Like the frame
// scheduler, this is free of any backend, so the limits are tested without a graphics driver.
export module gfc.ui:graphics_recovery;

import std;
import :frames;

export namespace gfc::ui {

/// Decides about the attempts to replace a lost graphics device. A driver that restarts, e.g. during its update,
/// needs some seconds, so failed attempts are repeated for a while. A device that is lost again and again would
/// keep the user from working, so there is also a limit for the losses.
class GraphicsRecovery
{
public:
    static constexpr std::chrono::seconds RETRY_DELAY{ 1 };  ///< Time between two attempts.
    static constexpr std::chrono::seconds TIME_LIMIT{ 30 };  ///< Longest time from a loss to the last attempt.
    static constexpr std::chrono::seconds LOSS_PERIOD{ 60 }; ///< Losses within this time are counted together.
    static constexpr std::size_t MAX_LOSSES = 3;             ///< This many losses within the period are too many.

    /// @brief Tells whether a lost device waits for its replacement; until then nothing can be drawn.
    /// @return true from a loss until restored().
    [[nodiscard]] bool active() const noexcept
    {
        return _next_attempt.has_value();
    }

    /// @brief Records that the device was lost. The first attempt to replace it is due at once.
    /// @param[in] now  the current time.
    /// @return false if this was one loss too many: then the application gives up.
    /// @pre no lost device waits for its replacement.
    [[nodiscard]] bool lost(FrameClock::time_point now) GFC_PRE(!active()) GFC_POST(active())
    {
        const auto outdated = [now](FrameClock::time_point loss)
        {
            return now - loss > LOSS_PERIOD;
        };
        std::erase_if(_losses, outdated);
        _losses.push_back(now);
        _next_attempt = now;
        return _losses.size() < MAX_LOSSES;
    }

    /// @brief The time until the next attempt.
    /// @param[in] now  the current time.
    /// @return the time; zero if the attempt is due.
    /// @pre a lost device waits for its replacement.
    [[nodiscard]] FrameClock::duration attemptIn(FrameClock::time_point now) const GFC_PRE(active())
    {
        return std::max(*_next_attempt - now, FrameClock::duration::zero());
    }

    /// @brief Records a failed attempt.
    /// @param[in] now  the time at its end.
    /// @return true if there will be another one; false if the time limit is reached: then the application gives up.
    /// @pre a lost device waits for its replacement.
    [[nodiscard]] bool failed(FrameClock::time_point now) GFC_PRE(active())
    {
        _next_attempt = now + RETRY_DELAY;
        return *_next_attempt - _losses.back() <= TIME_LIMIT;
    }

    /// @brief Records that the device was replaced.
    /// @pre a lost device waits for its replacement.
    void restored() GFC_PRE(active()) GFC_POST(!active())
    {
        _next_attempt.reset();
    }

private:
    std::vector<FrameClock::time_point> _losses;         ///< When devices were lost, oldest first.
    std::optional<FrameClock::time_point> _next_attempt; ///< When the next attempt is due; std::nullopt: none is needed.
};

} // namespace gfc::ui
