/// Layers: the building blocks of the application, as in game engines (Hazel, Walnut). Each layer
/// handles events, advances its state and draws its user interface once per frame. Layers are a runtime
/// stack, so features can be added or removed while the application runs.
export module gfc.ui:layer;

import std;
import :chrome;
import :event;
import :theme;

export namespace gfc::ui {

/// Time since the previous frame.
using Timestep = std::chrono::duration<float>;

/// Operations on the application window, offered to layers (e.g. for a custom title bar).
class WindowControls
{
public:
    WindowControls() = default;
    WindowControls(const WindowControls &) = delete ("window controls refer to one window and are not copied");
    WindowControls(WindowControls &&) = delete ("window controls refer to one window and are not moved");
    WindowControls & operator=(const WindowControls &) = delete ("window controls are not copied");
    WindowControls & operator=(WindowControls &&) = delete ("window controls are not moved");
    /// @brief Destroys the controls.
    virtual ~WindowControls() = default;

    /// @brief Tells whether the window has no system title bar, so the UI draws its own.
    /// @return true if the UI must draw the title bar and the window buttons.
    [[nodiscard]] virtual bool customTitleBar() const noexcept = 0;

    /// @brief Tells whether the window is maximised.
    /// @return true if maximised.
    [[nodiscard]] virtual bool maximized() const noexcept = 0;

    /// @brief Minimises (iconifies) the window.
    virtual void minimize() = 0;

    /// @brief Maximises the window, or restores it if it is maximised.
    virtual void toggleMaximize() = 0;

    /// @brief Starts moving or resizing the window with the pressed mouse button.
    /// @param[in] region  the dragged region (CAPTION moves, borders resize).
    virtual void beginDrag(ChromeRegion region) = 0;

    /// @brief Sets the window title shown by the system (task bar, window list).
    /// @param[in] title  the UTF-8 title.
    virtual void setTitle(std::string_view title) = 0;
};

class Layer;

/// Services of the running application, offered to layers.
class AppContext
{
public:
    AppContext() = default;
    AppContext(const AppContext &) = delete ("the application context is unique");
    AppContext(AppContext &&) = delete ("the application context is unique");
    AppContext & operator=(const AppContext &) = delete ("the application context is unique");
    AppContext & operator=(AppContext &&) = delete ("the application context is unique");
    /// @brief Destroys the context.
    virtual ~AppContext() = default;

    /// @brief Ends the main loop after the current frame.
    virtual void requestClose() = 0;

    /// @brief Accesses the application window.
    /// @return the window controls.
    [[nodiscard]] virtual WindowControls & window() = 0;

    /// @brief The active theme.
    /// @return the theme.
    [[nodiscard]] virtual ThemeKind theme() const noexcept = 0;

    /// @brief Switches the theme; takes effect with the next frame.
    /// @param[in] kind  the new theme.
    virtual void setTheme(ThemeKind kind) = 0;

    /// @brief The measured frame rate.
    /// @return frames per second, averaged over the last frames.
    [[nodiscard]] virtual float framesPerSecond() const noexcept = 0;
};

/// A part of the application that receives events and draws once per frame.
class Layer
{
public:
    /// @brief Creates a layer.
    /// @param[in] name  a name for logs and debugging.
    explicit Layer(std::string name) :
        _name(std::move(name))
    {}
    Layer(const Layer &) = delete ("layers are owned by the layer stack and never copied");
    Layer(Layer &&) = delete ("layers are owned by the layer stack and never moved");
    Layer & operator=(const Layer &) = delete ("layers are never copied");
    Layer & operator=(Layer &&) = delete ("layers are never moved");
    /// @brief Destroys the layer.
    virtual ~Layer() = default;

    /// @brief Called once when the layer is added to the running application.
    /// @param[in,out] context  the application services.
    virtual void onAttach(AppContext & context)
    {
        static_cast<void>(context);
    }

    /// @brief Called once before the layer is removed or the application ends.
    virtual void onDetach() {}

    /// @brief Handles an event. Events travel from the top layer down until one handles them.
    /// @param[in]     event    the event.
    /// @param[in,out] context  the application services.
    /// @return true if the event is handled and must not reach lower layers.
    [[nodiscard]] virtual bool onEvent(const Event & event, AppContext & context)
    {
        static_cast<void>(event);
        static_cast<void>(context);
        return false;
    }

    /// @brief Advances the layer's state, once per frame before drawing.
    /// @param[in] step  the time since the previous frame.
    virtual void onUpdate(Timestep step)
    {
        static_cast<void>(step);
    }

    /// @brief Draws the layer's user interface, once per frame, from the bottom layer up.
    /// @param[in,out] context  the application services.
    virtual void onUi(AppContext & context)
    {
        static_cast<void>(context);
    }

    /// @brief The layer's name.
    /// @return the name given at construction.
    [[nodiscard]] const std::string & name() const noexcept
    {
        return _name;
    }

private:
    std::string _name; ///< Name for logs and debugging.
};

} // namespace gfc::ui
