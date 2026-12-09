module;

#include "gfc/contracts.hpp"

/// The application: owns the layer stack and runs the main loop on a backend chosen at compile time.
export module gfc.ui:application;

import std;
import gfc.core;
import :backend;
import :event;
import :layer;
import :layer_stack;
import :theme;

export namespace gfc::ui {

/// Measures the frame rate as an exponential moving average.
class FrameTimer
{
public:
    /// @brief Records a frame.
    /// @param[in] step  the duration of the frame.
    void tick(Timestep step) noexcept
    {
        if (step.count() <= 0.0F)
        {
            return;
        }
        const float fps = 1.0F / step.count();
        _fps = _fps <= 0.0F ? fps : (_fps * (1.0F - SMOOTHING)) + (fps * SMOOTHING);
    }

    /// @brief The smoothed frame rate.
    /// @return frames per second; 0 before the first frame.
    [[nodiscard]] float framesPerSecond() const noexcept
    {
        return _fps;
    }

private:
    static constexpr float SMOOTHING = 0.05F; ///< Weight of the newest frame.
    float _fps{};                             ///< Smoothed frames per second.
};

/// The application on backend @p B: layers plus the main loop.
/// @tparam B  the backend; must outlive the application.
template<Backend B>
class Application final : public AppContext
{
public:
    /// @brief Creates the application on a backend.
    /// @param[in,out] backend  the backend; it must outlive the application.
    /// @param[in]     theme    the initial theme.
    explicit Application(B & backend, ThemeKind theme = ThemeKind::DARK) :
        _backend(backend),
        _theme(theme)
    {
        _backend.applyTheme(_theme);
    }

    Application(const Application &) = delete ("the application owns its layers");
    Application(Application &&) = delete ("layers refer to the application, so it never moves");
    Application & operator=(const Application &) = delete ("the application owns its layers");
    Application & operator=(Application &&) = delete ("layers refer to the application, so it never moves");

    /// @brief Detaches and destroys all layers, the top one first.
    ~Application() override
    {
        while (const std::unique_ptr<Layer> layer = _layers.popTop())
        {
            layer->onDetach(); // the layer is destroyed here, before the one below it is detached
        }
    }

    /// @brief Adds a layer below the overlays and attaches it.
    /// @param[in] layer  the layer.
    /// @return the added layer.
    Layer & pushLayer(std::unique_ptr<Layer> layer) GFC_PRE(layer != nullptr)
    {
        Layer & added = _layers.pushLayer(std::move(layer));
        added.onAttach(*this);
        return added;
    }

    /// @brief Adds an overlay on top and attaches it.
    /// @param[in] layer  the overlay.
    /// @return the added overlay.
    Layer & pushOverlay(std::unique_ptr<Layer> layer) GFC_PRE(layer != nullptr)
    {
        Layer & added = _layers.pushOverlay(std::move(layer));
        added.onAttach(*this);
        return added;
    }

    /// @brief Creates a layer in place below the overlays and attaches it.
    /// @tparam T     the layer type.
    /// @tparam Args  the constructor argument types.
    /// @param[in] args  the constructor arguments.
    /// @return the added layer, with its own type.
    template<std::derived_from<Layer> T, typename... Args>
        requires std::constructible_from<T, Args...>
    T & emplaceLayer(Args &&... args)
    {
        return static_cast<T &>(pushLayer(std::make_unique<T>(std::forward<Args>(args)...)));
    }

    /// @brief Creates an overlay in place on top and attaches it.
    /// @tparam T     the overlay type.
    /// @tparam Args  the constructor argument types.
    /// @param[in] args  the constructor arguments.
    /// @return the added overlay, with its own type.
    template<std::derived_from<Layer> T, typename... Args>
        requires std::constructible_from<T, Args...>
    T & emplaceOverlay(Args &&... args)
    {
        return static_cast<T &>(pushOverlay(std::make_unique<T>(std::forward<Args>(args)...)));
    }

    /// @brief Runs one frame: events, update, user interface, render.
    /// @return false once the application should end.
    bool frame()
    {
        for (const Event & event : _backend.pollEvents())
        {
            if (!_layers.dispatch(event, *this) && std::holds_alternative<WindowCloseRequested>(event))
            {
                requestClose();
            }
        }
        const auto now = _backend.clock();
        const Timestep step = _last_frame.has_value() ? std::chrono::duration_cast<Timestep>(now - *_last_frame) : Timestep{};
        _last_frame = now;
        _timer.tick(step);
        for (Layer & layer : _layers.bottomUp())
        {
            layer.onUpdate(step);
        }
        if (_backend.beginFrame())
        {
            for (Layer & layer : _layers.bottomUp())
            {
                layer.onUi(*this);
            }
            _backend.endFrame(palette(_theme).background);
        }
        if (_pending_theme.has_value())
        {
            _theme = *std::exchange(_pending_theme, std::nullopt);
            _backend.applyTheme(_theme);
        }
        return _running;
    }

    /// @brief Runs frames until a layer or the window requests to close.
    void run()
    {
        log::info("main loop started with {} layer(s)", _layers.size());
        while (frame())
        {
        }
        log::info("main loop ended");
    }

    /// @brief The layers.
    /// @return the layer stack.
    [[nodiscard]] const LayerStack & layers() const noexcept
    {
        return _layers;
    }

    // --- AppContext ---------------------------------------------------------------------------

    /// @brief Ends the main loop after the current frame.
    void requestClose() override
    {
        _running = false;
    }

    /// @brief Accesses the application window.
    /// @return the backend's window controls.
    [[nodiscard]] WindowControls & window() override
    {
        return _backend.controls();
    }

    /// @brief The active theme.
    /// @return the theme.
    [[nodiscard]] ThemeKind theme() const noexcept override
    {
        return _pending_theme.value_or(_theme);
    }

    /// @brief Switches the theme after the current frame (a style must not change while a frame is drawn).
    /// @param[in] kind  the new theme.
    void setTheme(ThemeKind kind) override
    {
        _pending_theme = kind;
    }

    /// @brief The measured frame rate.
    /// @return frames per second.
    [[nodiscard]] float framesPerSecond() const noexcept override
    {
        return _timer.framesPerSecond();
    }

private:
    B & _backend;                                                     ///< The backend (not owned).
    LayerStack _layers;                                               ///< The layers.
    ThemeKind _theme;                                                 ///< The active theme.
    std::optional<ThemeKind> _pending_theme;                          ///< Theme to apply after the frame.
    std::optional<std::chrono::steady_clock::time_point> _last_frame; ///< Start of the previous frame.
    FrameTimer _timer;                                                ///< Frame rate measurement.
    bool _running{ true };                                            ///< False once closing was requested.
};

} // namespace gfc::ui
