module;

#include "gfc/contracts.hpp"

/// The application: owns the layer stack and runs the main loop on a backend chosen at compile time.
export module gfc.ui:application;

import std;
import gfc.core;
import :backend;
import :context;
import :event;
import :layer;
import :layer_stack;
import :theme;
import :window;

export namespace gfc::ui {

/// The application on backend @p B: layers plus the main loop.
/// @tparam B  the backend; must outlive the application.
template<Backend B>
class Application final
{
public:
    /// @brief Creates the application on a backend.
    /// @param[in,out] backend  the backend; it must outlive the application.
    /// @param[in]     theme    the initial theme.
    explicit Application(B & backend, ThemeKind theme = ThemeKind::DARK) :
        _backend(backend),
        _context(WindowRef{ backend.controls() }, theme)
    {
        backend.applyTheme(theme);
    }

    Application(const Application &) = delete ("the application owns its layers");
    Application(Application &&) = delete ("the application refers to its backend and is never moved");
    Application & operator=(const Application &) = delete ("the application owns its layers");
    Application & operator=(Application &&) = delete ("the application refers to its backend and is never moved");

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
        const LayerId id = pushLayer(AnyLayer{ std::in_place_type<L>, std::forward<Args>(args)... });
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
        const LayerId id = pushOverlay(AnyLayer{ std::in_place_type<L>, std::forward<Args>(args)... });
        return _layers.at(id).template get<L>();
    }

    /// @brief Runs one frame: events, update, user interface, render, then a pending theme switch.
    /// @return false once the application should end.
    bool frame()
    {
        dispatchEvents();
        updateLayers(advanceClock());
        drawFrame();
        applyThemeChange();
        return !_context.closeRequested();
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

    /// @brief The application services, as the layers see them.
    /// @return the context.
    [[nodiscard]] AppContext & context() noexcept
    {
        return _context;
    }

private:
    /// @brief The backend.
    /// @return the backend given at construction.
    [[nodiscard]] B & backend() const noexcept
    {
        return _backend.get();
    }

    /// @brief Passes the backend's events to the layers; an unhandled close request ends the application.
    void dispatchEvents()
    {
        for (const Event & event : backend().pollEvents())
        {
            const bool handled = _layers.dispatch(event, _context);
            if (!handled && std::holds_alternative<WindowCloseRequested>(event))
            {
                _context.requestClose();
            }
        }
    }

    /// @brief Measures the time since the previous frame and records it for the frame rate.
    /// @return the time since the previous frame; zero for the first frame.
    Timestep advanceClock()
    {
        const auto now = backend().clock();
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
    void drawFrame()
    {
        if (!backend().beginFrame())
        {
            return;
        }
        for (AnyLayer & layer : _layers.bottomUp())
        {
            layer.drawUi(_context);
        }
        backend().endFrame(palette(_context.theme()).background);
    }

    /// @brief Applies a theme switch that a layer requested during the frame.
    void applyThemeChange()
    {
        if (const std::optional<ThemeKind> theme = _context.takeThemeChange())
        {
            backend().applyTheme(*theme);
        }
    }

    std::reference_wrapper<B> _backend;                               ///< The backend (not owned).
    AppContext _context;                                              ///< The services offered to layers.
    LayerStack _layers;                                               ///< The layers.
    std::optional<std::chrono::steady_clock::time_point> _last_frame; ///< Start of the previous frame.
};

/// @brief Deduces the backend type from the backend argument: `Application application{ backend };`.
/// @tparam B  the backend type.
template<Backend B>
Application(B &) -> Application<B>;

/// @brief Deduces the backend type from the backend argument: `Application application{ backend, theme };`.
/// @tparam B  the backend type.
template<Backend B>
Application(B &, ThemeKind) -> Application<B>;

} // namespace gfc::ui
