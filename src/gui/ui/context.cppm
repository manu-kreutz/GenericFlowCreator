module;

#include "gfc/contracts.hpp"

// The services of the running application that layers use: the window, the theme, closing, redrawing
// and the frame rate. A concrete value type, so layers can be tested with a context on a fake window.
export module gfc.ui:context;

import std;
import :frames;
import :theme;
import :window;

export namespace gfc::ui {

/// Time since the previous frame.
using Timestep = std::chrono::duration<float>;

/// Measures the frame rate as an exponential moving average.
class FrameTimer
{
public:
    /// @brief Records a frame; frames without a positive duration (e.g. the first one) are ignored.
    /// @param[in] step  the duration of the frame.
    void tick(Timestep step) noexcept
    {
        if (step.count() <= 0.0F)
        {
            return;
        }
        // Frame rate of this frame: fps = 1 / Δt.
        const float fps = 1.0F / step.count();
        // Exponential moving average, so single slow frames do not make the display jump:
        //   average = (1 − α) · average + α · fps   with weight α = SMOOTHING; the first frame starts it.
        _fps = _fps <= 0.0F ? fps : ((1.0F - SMOOTHING) * _fps) + (SMOOTHING * fps);
    }

    /// @brief The smoothed frame rate.
    /// @return frames per second; 0 before the first frame.
    [[nodiscard]] float framesPerSecond() const noexcept
    {
        return _fps;
    }

private:
    static constexpr float SMOOTHING = 0.05F; ///< Weight α of the newest frame.
    float _fps{};                             ///< Smoothed frames per second.
};

/// The application services offered to layers. The application owns one context and passes it to every
/// layer hook; the application-side operations (`tick`, `takeThemeChange`) are called by the main loop.
class AppContext
{
public:
    /// @brief Creates the context of an application.
    /// @param[in] window  the state of the application window.
    /// @param[in] theme   the initial theme.
    AppContext(WindowState window, ThemeKind theme) noexcept :
        _window(window),
        _theme(theme)
    {}

    /// @brief Ends the main loop after the current frame.
    void requestClose() noexcept
    {
        _close_requested = true;
    }

    /// @brief Asks for another frame although no input arrives, e.g. while something moves on its own or
    /// when a result is ready (GUI-009). Asking in every frame draws continuously.
    void requestRedraw() noexcept
    {
        _frames.requestFrame();
    }

    /// @brief Asks for a frame after a delay, e.g. when a timed message ends; the earliest request wins.
    /// @param[in] delay  the time from the end of the current frame.
    void requestRedrawIn(FrameClock::duration delay) noexcept
    {
        _frames.requestFrameIn(delay);
    }

    /// @brief When the next frame is drawn (used by the main loop).
    /// @return the frame scheduler.
    [[nodiscard]] FrameScheduler & frames() noexcept
    {
        return _frames;
    }

    /// @brief Tells whether a layer or the window requested to close.
    /// @return true once requestClose was called.
    [[nodiscard]] bool closeRequested() const noexcept
    {
        return _close_requested;
    }

    /// @brief The application window: its state and the requests layers make to it.
    /// @return the window.
    [[nodiscard]] Window & window() noexcept
    {
        return _window;
    }

    /// @brief The application window.
    /// @return the window.
    [[nodiscard]] const Window & window() const noexcept
    {
        return _window;
    }

    /// @brief The theme, including a switch requested during this frame.
    /// @return the requested theme, or the active one.
    [[nodiscard]] ThemeKind theme() const noexcept
    {
        return _pending_theme.value_or(_theme);
    }

    /// @brief Requests a theme switch; it takes effect after the current frame, because a style must not
    /// change while a frame is drawn.
    /// @param[in] kind  the new theme.
    void setTheme(ThemeKind kind) noexcept
    {
        _pending_theme = kind;
    }

    /// @brief Makes a requested theme switch the active theme (called by the main loop between frames).
    /// @return the new theme if a switch was requested, else nothing.
    [[nodiscard]] std::optional<ThemeKind> takeThemeChange() GFC_POST(!_pending_theme.has_value())
    {
        if (!_pending_theme.has_value())
        {
            return std::nullopt;
        }
        _theme = *std::exchange(_pending_theme, std::nullopt);
        return _theme;
    }

    /// @brief Records a frame for the frame rate (called by the main loop).
    /// @param[in] step  the duration of the frame.
    void tick(Timestep step) noexcept
    {
        _timer.tick(step);
    }

    /// @brief The measured frame rate.
    /// @return frames per second, averaged over the last frames.
    [[nodiscard]] float framesPerSecond() const noexcept
    {
        return _timer.framesPerSecond();
    }

private:
    Window _window;                          ///< The application window.
    ThemeKind _theme;                        ///< The active theme.
    std::optional<ThemeKind> _pending_theme; ///< Theme to activate after the frame.
    FrameTimer _timer;                       ///< Frame rate measurement.
    FrameScheduler _frames;                  ///< When the next frame is drawn.
    bool _close_requested{};                 ///< True once closing was requested.
};

} // namespace gfc::ui
