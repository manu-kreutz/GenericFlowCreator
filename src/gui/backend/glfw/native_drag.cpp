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

/// @brief Sends _NET_WM_MOVERESIZE, so the window manager moves or resizes the window.
/// @param[in] window     the window.
/// @param[in] direction  the border or corner to resize from, or MOVE.
/// @return true if the request was sent.
bool beginWindowDrag(GLFWwindow & window, MoveResize direction) noexcept
{
#ifdef GFC_HAVE_X11
    // Layout of a _NET_WM_MOVERESIZE client message (EWMH): data.l = { x_root, y_root, direction, button,
    // source indication }; the data is sent as 32-bit items.
    constexpr int ITEM_BITS = 32;
    constexpr long NORMAL_APPLICATION = 1; // source indication: a normal application, not a pager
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
    ::Window root{};
    ::Window child{};
    int root_x{};
    int root_y{};
    int window_x{};
    int window_y{};
    unsigned int mask{};
    XQueryPointer(display, handle, &root, &child, &root_x, &root_y, &window_x, &window_y, &mask);
    XUngrabPointer(display, CurrentTime);

    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = handle;
    event.xclient.message_type = XInternAtom(display, "_NET_WM_MOVERESIZE", False);
    event.xclient.format = ITEM_BITS;
    event.xclient.data.l[0] = root_x;                       // NOLINT(cppcoreguidelines-pro-type-union-access): Xlib event layout
    event.xclient.data.l[1] = root_y;                       // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[2] = static_cast<long>(direction); // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[3] = Button1;                      // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[4] = NORMAL_APPLICATION;           // NOLINT(cppcoreguidelines-pro-type-union-access)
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
