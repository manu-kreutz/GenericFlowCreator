#pragma once

/// @file
/// Hands a window move or resize over to the window manager, which is smooth and respects screen edges
/// and snapping. GLFW has no API for it (as of 3.5), so this uses the native window system. Kept out of
/// the module because the native headers (X11) define macros such as `None` and `Status`.

struct GLFWwindow;

namespace gfc::ui::glfw::native {

/// @brief Tells whether the window system of @p window supports beginWindowDrag.
/// @param[in] window  the window.
/// @return true on X11 with GFC_HAVE_X11; false elsewhere (then GFC moves the window itself).
[[nodiscard]] bool supportsWindowDrag(GLFWwindow * window) noexcept;

/// @brief Asks the window manager to move or resize the window with the pressed left mouse button.
/// @param[in] window     the window.
/// @param[in] direction  0..7: resize from top-left, top, top-right, right, bottom-right, bottom,
///                       bottom-left, left; 8: move (the _NET_WM_MOVERESIZE directions).
/// @return true if the request was sent.
bool beginWindowDrag(GLFWwindow * window, int direction) noexcept;

} // namespace gfc::ui::glfw::native
