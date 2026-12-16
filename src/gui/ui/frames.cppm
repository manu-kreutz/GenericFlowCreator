// When the main loop draws the next frame (GUI-009): at once, after a delay, or only on the next input.
// The decision lives here, free of any backend, so it is tested without a window; the backend only
// sleeps for the time it is told and reports whether input arrived (ARC-004, ARC-005).
export module gfc.ui:frames;

import std;

export namespace gfc::ui {

/// The clock of the main loop.
using FrameClock = std::chrono::steady_clock;

/// How long the main loop may sleep before it draws the next frame; input always ends the sleep.
/// Zero: draw at once. A duration: draw at the latest after it. std::nullopt: draw on the next input only.
using FrameWait = std::optional<FrameClock::duration>;

/// Decides when the next frame is drawn. A frame is drawn when something can change what is shown:
/// after input (plus a few frames, for hover and layout of an immediate-mode UI to settle), when a layer
/// or the UI toolkit asks for one, or when a requested delay ends. Otherwise the main loop sleeps.
class FrameScheduler
{
public:
    /// Frames drawn after input, the input's own frame included: an immediate-mode UI needs about 2–3
    /// frames until hover, focus and layout reflect the input.
    static constexpr int SETTLE_FRAMES = 3;

    /// @brief Records that the window system reported input (pointer, keys, resize, focus, expose, ...).
    void inputArrived() noexcept
    {
        _frames_left = SETTLE_FRAMES;
    }

    /// @brief Asks for one more frame after the current one, e.g. while an interaction runs or when a
    /// result arrived without input. Asking again in every frame draws continuously.
    void requestFrame() noexcept
    {
        _frame_requested = true;
    }

    /// @brief Asks for a frame after a delay, e.g. for a blinking text cursor; the earliest request wins.
    /// @param[in] delay  the time from the end of the current frame; zero or less means at once.
    void requestFrameIn(FrameClock::duration delay) noexcept
    {
        if (delay <= FrameClock::duration::zero())
        {
            requestFrame();
            return;
        }
        _requested_delay = _requested_delay.has_value() ? std::min(*_requested_delay, delay) : delay;
    }

    /// @brief Ends a frame: counts it, and turns the requests made during it into the next frames.
    /// @param[in] now  the time at the end of the frame.
    void frameDrawn(FrameClock::time_point now) noexcept
    {
        _frames_left = std::max(_frames_left - 1, 0);
        if (std::exchange(_frame_requested, false))
        {
            _frames_left = std::max(_frames_left, 1);
        }
        if (_deadline.has_value() && *_deadline <= now)
        {
            _deadline.reset(); // this frame was the one the deadline asked for
        }
        if (const std::optional<FrameClock::duration> delay = std::exchange(_requested_delay, std::nullopt))
        {
            const FrameClock::time_point requested = now + *delay;
            _deadline = _deadline.has_value() ? std::min(*_deadline, requested) : requested;
        }
    }

    /// @brief How long the main loop may sleep now.
    /// @param[in] now  the current time.
    /// @return zero while frames are due, the time until a requested frame, or std::nullopt (wait for input).
    [[nodiscard]] FrameWait wait(FrameClock::time_point now) const noexcept
    {
        if (_frames_left > 0)
        {
            return FrameClock::duration::zero();
        }
        if (_deadline.has_value())
        {
            return std::max(*_deadline - now, FrameClock::duration::zero());
        }
        return std::nullopt;
    }

private:
    int _frames_left{ SETTLE_FRAMES };                    ///< Frames still to draw at once; the first frames settle the UI.
    bool _frame_requested{};                              ///< A frame was requested during the current frame.
    std::optional<FrameClock::duration> _requested_delay; ///< Shortest delay requested during the current frame.
    std::optional<FrameClock::time_point> _deadline;      ///< When the next delayed frame is due.
};

} // namespace gfc::ui
