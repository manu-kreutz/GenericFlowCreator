// The application window as seen by layers: a concept that window backends satisfy, and a value that
// records what layers request from the window. The main loop applies the requests to the backend's
// window after each frame, so nothing stores a reference to the window (ARC-004, ARC-005, LNG-011).
export module gfc.ui:window;

import std;
import gfc.core;
import :chrome;

export namespace gfc::ui {

/// Operations on an application window that layers need, e.g. for a custom title bar. Satisfied by the
/// platform backend's window (gfc::ui::glfw::Platform) and by test doubles.
template<typename W>
concept WindowControls = requires(W & window, const W & const_window, ChromeRegion region, std::string_view title) {
    { const_window.customTitleBar() } -> std::same_as<bool>; ///< The UI draws the title bar and the window buttons.
    { const_window.maximized() } -> std::same_as<bool>;      ///< The window is maximised.
    { window.minimize() } -> std::same_as<void>;             ///< Minimises (iconifies) the window.
    { window.toggleMaximize() } -> std::same_as<void>;       ///< Maximises or restores the window.
    { window.beginDrag(region) } -> std::same_as<void>;      ///< Moves (CAPTION) or resizes (borders) with the mouse.
    { window.setTitle(title) } -> std::same_as<void>;        ///< Sets the title shown by the system.
};

/// An lvalue reference to window controls, e.g. the result of a backend's `controls()`.
template<typename T>
concept WindowReference = std::is_lvalue_reference_v<T> && WindowControls<std::remove_reference_t<T>>;

/// What the window looked like at the start of a frame.
struct WindowState
{
    bool custom_title_bar{}; ///< The UI draws the title bar and the window buttons.
    bool maximized{};        ///< The window is maximised.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const WindowState &) const = default;
};

/// A request to minimise (iconify) the window.
struct MinimizeWindow
{
    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const MinimizeWindow &) const = default;
};

/// A request to maximise the window, or to restore it if it is maximised.
struct ToggleMaximizeWindow
{
    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const ToggleMaximizeWindow &) const = default;
};

/// A request to move or resize the window with the pressed mouse button.
struct BeginWindowDrag
{
    ChromeRegion region{}; ///< The dragged region (CAPTION moves, borders resize).

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const BeginWindowDrag &) const = default;
};

/// A request to set the title shown by the system (task bar, window list).
struct SetWindowTitle
{
    std::string title; ///< The UTF-8 title.

    /// @brief Compares all members.
    /// @return true if both objects are equal member by member.
    [[nodiscard]] bool operator==(const SetWindowTitle &) const = default;
};

/// Everything a layer can ask the window to do.
using WindowRequest = std::variant<MinimizeWindow, ToggleMaximizeWindow, BeginWindowDrag, SetWindowTitle>;

/// The window as layers see it: its state at the start of the frame and the requests made during the
/// frame. A value; the main loop refreshes the state and carries the requests out (applyWindowRequest).
class Window
{
public:
    /// @brief Creates the view of a window.
    /// @param[in] state  the window's current state.
    explicit Window(WindowState state) noexcept :
        _state(state)
    {}

    /// @brief Tells whether the window has no system title bar, so the UI draws its own.
    /// @return true if the UI must draw the title bar and the window buttons.
    [[nodiscard]] bool customTitleBar() const noexcept
    {
        return _state.custom_title_bar;
    }

    /// @brief Tells whether the window was maximised at the start of the frame.
    /// @return true if maximised.
    [[nodiscard]] bool maximized() const noexcept
    {
        return _state.maximized;
    }

    /// @brief Requests to minimise (iconify) the window.
    void minimize()
    {
        _requests.emplace_back(MinimizeWindow{});
    }

    /// @brief Requests to maximise the window, or to restore it if it is maximised.
    void toggleMaximize()
    {
        _requests.emplace_back(ToggleMaximizeWindow{});
    }

    /// @brief Requests to move or resize the window with the pressed mouse button.
    /// @param[in] region  the dragged region (CAPTION moves, borders resize).
    void beginDrag(ChromeRegion region)
    {
        _requests.emplace_back(BeginWindowDrag{ .region = region });
    }

    /// @brief Requests to set the window title shown by the system.
    /// @param[in] title  the UTF-8 title.
    void setTitle(std::string_view title)
    {
        _requests.emplace_back(SetWindowTitle{ .title = std::string{ title } });
    }

    /// @brief Records the window's state at the start of a frame (called by the main loop).
    /// @param[in] state  the current state.
    void observe(WindowState state) noexcept
    {
        _state = state;
    }

    /// @brief Hands the requests of the frame to the main loop.
    /// @return the requests in the order they were made; none are left.
    [[nodiscard]] std::vector<WindowRequest> takeRequests() noexcept
    {
        return std::exchange(_requests, {});
    }

private:
    WindowState _state;                   ///< The state at the start of the frame.
    std::vector<WindowRequest> _requests; ///< Requests not yet carried out.
};

static_assert(WindowControls<Window>, "layers use the window like any window that offers the controls");

/// @brief Reads the state of a window.
/// @tparam W  the window type.
/// @param[in] window  the window.
/// @return whether it draws its own title bar and whether it is maximised.
template<WindowControls W>
[[nodiscard]] WindowState stateOf(const W & window)
{
    return { .custom_title_bar = window.customTitleBar(), .maximized = window.maximized() };
}

/// @brief Carries out a request on a window.
/// @tparam W  the window type.
/// @param[in,out] window  the window.
/// @param[in] request     the request.
template<WindowControls W>
void applyWindowRequest(W & window, const WindowRequest & request)
{
    if (std::holds_alternative<MinimizeWindow>(request))
    {
        window.minimize();
        return;
    }
    if (std::holds_alternative<ToggleMaximizeWindow>(request))
    {
        window.toggleMaximize();
        return;
    }
    if (const auto drag = core::alternative<BeginWindowDrag>(request))
    {
        window.beginDrag(drag->region);
        return;
    }
    const auto & title = std::get<SetWindowTitle>(request);
    window.setTitle(title.title);
}

} // namespace gfc::ui
