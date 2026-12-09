#include "native_drag.hpp"

#include <GLFW/glfw3.h>

#if defined(GFC_HAVE_X11)
#    define GLFW_EXPOSE_NATIVE_X11
#    include <GLFW/glfw3native.h>
#    include <X11/Xlib.h>
#endif

namespace gfc::ui::glfw::native {

/// @brief Tells whether the window system of @p window supports beginWindowDrag.
/// @param[in] window  the window.
/// @return true on X11 with GFC_HAVE_X11.
bool supportsWindowDrag(GLFWwindow * window) noexcept
{
#if defined(GFC_HAVE_X11)
    return window != nullptr && glfwGetPlatform() == GLFW_PLATFORM_X11;
#else
    static_cast<void>(window);
    return false;
#endif
}

/// @brief Sends _NET_WM_MOVERESIZE, so the window manager moves or resizes the window.
/// @param[in] window     the window.
/// @param[in] direction  the _NET_WM_MOVERESIZE direction (0..8).
/// @return true if the request was sent.
bool beginWindowDrag(GLFWwindow * window, int direction) noexcept
{
#if defined(GFC_HAVE_X11)
    if (!supportsWindowDrag(window) || direction < 0 || direction > 8)
    {
        return false;
    }
    Display * const display = glfwGetX11Display();
    const ::Window handle = glfwGetX11Window(window);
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
    event.xclient.format = 32;
    event.xclient.data.l[0] = root_x;    // NOLINT(cppcoreguidelines-pro-type-union-access): Xlib event layout
    event.xclient.data.l[1] = root_y;    // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[2] = direction; // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[3] = Button1;   // NOLINT(cppcoreguidelines-pro-type-union-access)
    event.xclient.data.l[4] = 1;         // NOLINT(cppcoreguidelines-pro-type-union-access): source: a normal application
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
