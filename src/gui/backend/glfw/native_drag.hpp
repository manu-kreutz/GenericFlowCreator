#pragma once

/// @file
/// Hands a window move or resize over to the window manager, which is smooth and respects screen edges
/// and snapping. GLFW has no API for it (as of 3.5), so this uses the native window system. Kept out of
/// the module because the native headers (X11) define macros such as `None` and `Status`.

struct GLFWwindow;

namespace gfc::ui::glfw::native {

/// The directions of a _NET_WM_MOVERESIZE request, with their values from the Extended Window Manager
/// Hints specification (EWMH): resizing from a border or corner, or moving the window.
enum class MoveResize : int // NOLINT(performance-enum-size): the values go into a long of an X event
{
    SIZE_TOP_LEFT = 0,
    SIZE_TOP = 1,
    SIZE_TOP_RIGHT = 2,
    SIZE_RIGHT = 3,
    SIZE_BOTTOM_RIGHT = 4,
    SIZE_BOTTOM = 5,
    SIZE_BOTTOM_LEFT = 6,
    SIZE_LEFT = 7,
    MOVE = 8,
};

/// @brief Tells whether the window system supports beginWindowDrag; GLFW uses one window system per process.
/// @return true on X11 with GFC_HAVE_X11; false elsewhere (then GFC moves the window itself).
[[nodiscard]] bool supportsWindowDrag() noexcept;

/// @brief Asks the window manager to move or resize the window with the pressed left mouse button.
/// @param[in] window     the window.
/// @param[in] direction  the border or corner to resize from, or MOVE.
/// @return true if the request was sent.
bool beginWindowDrag(GLFWwindow & window, MoveResize direction) noexcept;

} // namespace gfc::ui::glfw::native
