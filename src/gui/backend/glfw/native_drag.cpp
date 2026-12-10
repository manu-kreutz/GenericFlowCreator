#include "native_drag.hpp"

#include <GLFW/glfw3.h>

#ifdef GFC_HAVE_X11
#    define GLFW_EXPOSE_NATIVE_X11
#    include <GLFW/glfw3native.h>
#    include <X11/Xlib.h>
#endif

namespace gfc::ui::glfw::native {

/// @brief Tells whether the window system supports beginWindowDrag.
/// @return true on X11 with GFC_HAVE_X11.
bool supportsWindowDrag() noexcept
{
#ifdef GFC_HAVE_X11
    return glfwGetPlatform() == GLFW_PLATFORM_X11;
#else
    return false;
#endif
}

#ifdef GFC_HAVE_X11
namespace {

/// A pointer position in root window (screen) coordinates.
struct RootPosition
{
    int x{}; ///< Horizontal position.
    int y{}; ///< Vertical position.
};

/// @brief Reads the pointer position in root coordinates.
/// @param[in] display  the X display (C interface).
/// @param[in] handle   the window.
/// @return the pointer position on the screen.
RootPosition rootPointer(Display * display, ::Window handle) noexcept
{
    ::Window root{};
    ::Window child{};
    RootPosition position;
    int window_x{};
    int window_y{};
    unsigned int mask{};
    XQueryPointer(display, handle, &root, &child, &position.x, &position.y, &window_x, &window_y, &mask);
    return position;
}

/// @brief Builds a _NET_WM_MOVERESIZE client message (EWMH): data.l = { x_root, y_root, direction, button,
/// source indication }, sent as 32-bit items.
/// @param[in] display    the X display (C interface), which knows the message type.
/// @param[in] handle     the window.
/// @param[in] pointer    the pointer position in root coordinates.
/// @param[in] direction  the border or corner to resize from, or MOVE.
/// @return the event to send to the root window.
XEvent moveResizeMessage(Display * display, ::Window handle, RootPosition pointer, MoveResize direction) noexcept
{
    constexpr int ITEM_BITS = 32;
    constexpr long NORMAL_APPLICATION = 1; // source indication: a normal application, not a pager
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = handle;
    event.xclient.message_type = XInternAtom(display, "_NET_WM_MOVERESIZE", False);
    event.xclient.format = ITEM_BITS;
    event.xclient.data.l[0] = pointer.x;                    // NOLINT(cppcoreguidelines-pro-type-union-access): Xlib event layout
    event.xclient.data.l[1] = pointer.y;                    // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[2] = static_cast<long>(direction); // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[3] = Button1;                      // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[4] = NORMAL_APPLICATION;           // NOLINT(cppcoreguidelines-pro-type-union-access)
    return event;
}

} // namespace
#endif

/// @brief Sends _NET_WM_MOVERESIZE, so the window manager moves or resizes the window.
/// @param[in] window     the window.
/// @param[in] direction  the border or corner to resize from, or MOVE.
/// @return true if the request was sent.
bool beginWindowDrag(GLFWwindow & window, MoveResize direction) noexcept
{
#ifdef GFC_HAVE_X11
    if (!supportsWindowDrag())
    {
        return false;
    }
    Display * const display = glfwGetX11Display();
    const ::Window handle = glfwGetX11Window(&window);
    if (display == nullptr || handle == 0)
    {
        return false;
    }
    // The window manager needs the pointer position in root coordinates and the pointer released by us.
    const RootPosition pointer = rootPointer(display, handle);
    XUngrabPointer(display, CurrentTime);
    XEvent event = moveResizeMessage(display, handle, pointer, direction);
    const long mask_bits = SubstructureRedirectMask | SubstructureNotifyMask;
    const Status sent = XSendEvent(display, DefaultRootWindow(display), False, mask_bits, &event);
    XFlush(display);
    return sent != 0;
#else
    static_cast<void>(window);
    static_cast<void>(direction);
    return false;
#endif
}

} // namespace gfc::ui::glfw::native
