module;

#include "gfc/contracts.hpp"

// The application: owns the layer stack and runs the main loop on a backend chosen at compile time.
export module gfc.ui:application;

import std;
import gfc.core;
import :backend;
import :context;
import :event;
import :frames;
import :graphics_recovery;
import :layer;
import :layer_stack;
import :theme;
import :window;

export namespace gfc::ui {

/// The application: layers plus the main loop. The backend is chosen at compile time and passed to every
/// call that needs it, so the application never stores a reference to it (LNG-011).
class Application final
{
public:
    /// @brief Creates the application on a backend.
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend; receives the initial theme.
    /// @param[in]     theme    the initial theme.
    template<Backend B>
    explicit Application(B & backend, ThemeKind theme = ThemeKind::DARK) :
        _context(stateOf(backend.controls()), theme)
    {
        backend.applyTheme(theme);
    }

    Application(const Application &) = delete ("the application owns its layers");
    Application(Application &&) = delete ("attached layers belong to this application");
    Application & operator=(const Application &) = delete ("the application owns its layers");
    Application & operator=(Application &&) = delete ("attached layers belong to this application");

    /// @brief Detaches and destroys all layers, the top one first.
    ~Application()
    {
        while (std::optional<AnyLayer> layer = _layers.popTop())
        {
            layer->detach(); // the layer is destroyed here, before the one below it is detached
        }
    }

    /// @brief Adds a layer below the overlays and attaches it.
    /// @param[in] layer  the layer.
    /// @return the id of the added layer.
    /// @pre @p layer owns a layer.
    LayerId pushLayer(AnyLayer layer)
    {
        GFC_ASSERT(layer.hasValue()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        const LayerId id = _layers.pushLayer(std::move(layer));
        _layers.at(id).attach(_context);
        return id;
    }

    /// @brief Adds an overlay on top and attaches it.
    /// @param[in] layer  the overlay.
    /// @return the id of the added overlay.
    /// @pre @p layer owns a layer.
    LayerId pushOverlay(AnyLayer layer)
    {
        GFC_ASSERT(layer.hasValue()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        const LayerId id = _layers.pushOverlay(std::move(layer));
        _layers.at(id).attach(_context);
        return id;
    }

    /// @brief Creates a layer in place below the overlays and attaches it.
    /// @tparam L     the layer type.
    /// @tparam Args  the constructor argument types.
    /// @param[in] args  the constructor arguments.
    /// @return the added layer, with its own type; valid while it is in the stack.
    template<Layer L, typename... Args>
        requires std::constructible_from<L, Args...>
    L & emplaceLayer(Args &&... args)
    {
        AnyLayer layer{ std::in_place_type<L>, std::forward<Args>(args)... };
        const LayerId id = pushLayer(std::move(layer));
        return _layers.at(id).template get<L>();
    }

    /// @brief Creates an overlay in place on top and attaches it.
    /// @tparam L     the overlay type.
    /// @tparam Args  the constructor argument types.
    /// @param[in] args  the constructor arguments.
    /// @return the added overlay, with its own type; valid while it is in the stack.
    template<Layer L, typename... Args>
        requires std::constructible_from<L, Args...>
    L & emplaceOverlay(Args &&... args)
    {
        AnyLayer layer{ std::in_place_type<L>, std::forward<Args>(args)... };
        const LayerId id = pushOverlay(std::move(layer));
        return _layers.at(id).template get<L>();
    }

    /// @brief Runs one frame: events, update, user interface, render, then the window requests and a
    /// pending theme switch of the layers. Finally it schedules the next frame (GUI-009). While the graphics
    /// device is lost, it tries to replace the device instead of drawing (GUI-013).
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend.
    /// @return false once the application should end.
    /// @throws std::runtime_error if the graphics device is lost and cannot be replaced (see GraphicsRecovery).
    template<Backend B>
    bool frame(B & backend)
    {
        _context.window().observe(stateOf(backend.controls()));
        dispatchEvents(backend);
        if (backend.takeInput())
        {
            _context.frames().inputArrived();
        }
        const Timestep step = advanceClock(backend);
        updateLayers(step);
        if (_recovery.active())
        {
            restoreGraphics(backend);
        }
        else
        {
            drawFrame(backend);
        }
        const FrameWait toolkit = _recovery.active() ? std::nullopt : backend.nextFrameIn(); // it cannot draw meanwhile
        if (toolkit.has_value())
        {
            _context.requestRedrawIn(*toolkit);
        }
        applyWindowRequests(backend);
        applyThemeChange(backend);
        _context.frames().frameDrawn(_last_frame.value_or(FrameClock::time_point{}));
        return !_context.closeRequested();
    }

    /// @brief Runs frames until a layer or the window requests to close. Between frames it sleeps until
    /// input arrives or a frame is due, so a window at rest uses no CPU or GPU (GUI-009).
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend.
    template<Backend B>
    void run(B & backend)
    {
        log::info("main loop started with {} layer(s)", _layers.size());
        while (frame(backend))
        {
            backend.waitEvents(_context.frames().wait(backend.clock()));
        }
        log::info("main loop ended");
    }

    /// @brief The layers.
    /// @return the layer stack.
    [[nodiscard]] const LayerStack & layers() const noexcept
    {
        return _layers;
    }

    /// @brief The application services, as the layers see them.
    /// @return the context.
    [[nodiscard]] AppContext & context() noexcept
    {
        return _context;
    }

private:
    /// @brief Passes the backend's events to the layers; an unhandled close request ends the application.
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend.
    template<Backend B>
    void dispatchEvents(B & backend)
    {
        for (const Event & event : backend.pollEvents())
        {
            const bool handled = _layers.dispatch(event, _context);
            if (!handled && std::holds_alternative<WindowCloseRequested>(event))
            {
                _context.requestClose();
            }
        }
    }

    /// @brief Measures the time since the previous frame and records it for the frame rate.
    /// @tparam B  the backend type.
    /// @param[in] backend  the backend, whose clock is read.
    /// @return the time since the previous frame; zero for the first frame.
    template<Backend B>
    Timestep advanceClock(const B & backend)
    {
        const auto now = backend.clock();
        const Timestep step = _last_frame.has_value() ? std::chrono::duration_cast<Timestep>(now - *_last_frame) : Timestep{};
        _last_frame = now;
        _context.tick(step);
        return step;
    }

    /// @brief Advances all layers, from the bottom up.
    /// @param[in] step  the time since the previous frame.
    void updateLayers(Timestep step)
    {
        for (AnyLayer & layer : _layers.bottomUp())
        {
            layer.update(step);
        }
    }

    /// @brief Lets all layers draw their user interface from the bottom up, and renders the frame. Nothing
    /// is drawn while the window cannot be drawn into (e.g. minimised).
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend.
    template<Backend B>
    void drawFrame(B & backend)
    {
        if (!backend.beginFrame())
        {
            return;
        }
        for (AnyLayer & layer : _layers.bottomUp())
        {
            layer.drawUi(_context);
        }
        backend.endFrame(palette(_context.theme()).background);
        if (backend.graphicsLost())
        {
            handleLostGraphics(backend);
        }
    }

    /// @brief Reacts to the loss of the graphics device: the layers learn of it before anything else happens, so
    /// that they can store the user's work.
    /// @tparam B  the backend type.
    /// @param[in] backend  the backend, whose clock is read.
    /// @throws std::runtime_error if the device was lost too often.
    template<Backend B>
    void handleLostGraphics(const B & backend)
    {
        log::warn("the graphics device was lost");
        tellLayers(GraphicsLost{});
        if (!_recovery.lost(backend.clock()))
        {
            throw std::runtime_error{ std::format("The graphics driver failed {} times within {} seconds.",
                                                  GraphicsRecovery::MAX_LOSSES,
                                                  GraphicsRecovery::LOSS_PERIOD.count()) };
        }
        _context.requestRedraw();
    }

    /// @brief Tries to replace the lost graphics device if an attempt is due, else waits for that time.
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend.
    /// @throws std::runtime_error if the time for attempts is over.
    template<Backend B>
    void restoreGraphics(B & backend)
    {
        if (const FrameClock::duration wait = _recovery.attemptIn(backend.clock()); wait > FrameClock::duration::zero())
        {
            _context.requestRedrawIn(wait);
            return;
        }
        if (const std::expected<void, std::string> result = backend.restoreGraphics(); !result.has_value())
        {
            log::warn("the graphics device cannot be replaced: {}", result.error());
            if (!_recovery.failed(backend.clock()))
            {
                throw std::runtime_error{ std::format("The graphics driver failed and could not be restarted: {}", result.error()) };
            }
            _context.requestRedrawIn(GraphicsRecovery::RETRY_DELAY);
            return;
        }
        log::info("the graphics device was replaced");
        _recovery.restored();
        tellLayers(GraphicsRestored{});
        _context.requestRedraw();
    }

    /// @brief Passes an event to every layer, from the bottom up, whether another one handled it or not.
    /// @param[in] event  the event.
    void tellLayers(const Event & event)
    {
        for (AnyLayer & layer : _layers.bottomUp())
        {
            static_cast<void>(layer.handle(event, _context));
        }
    }

    /// @brief Carries out what the layers requested from the window during the frame, in order.
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend, whose window receives the requests.
    template<Backend B>
    void applyWindowRequests(B & backend)
    {
        for (const WindowRequest & request : _context.window().takeRequests())
        {
            applyWindowRequest(backend.controls(), request);
        }
    }

    /// @brief Applies a theme switch that a layer requested during the frame.
    /// @tparam B  the backend type.
    /// @param[in,out] backend  the backend.
    template<Backend B>
    void applyThemeChange(B & backend)
    {
        if (const std::optional<ThemeKind> theme = _context.takeThemeChange())
        {
            backend.applyTheme(*theme);
            _context.requestRedraw(); // the frame just drawn still shows the old theme
        }
    }

    AppContext _context;                                              ///< The services offered to layers.
    LayerStack _layers;                                               ///< The layers.
    GraphicsRecovery _recovery;                                       ///< Replaces a lost graphics device.
    std::optional<std::chrono::steady_clock::time_point> _last_frame; ///< Start of the previous frame.
};

} // namespace gfc::ui
