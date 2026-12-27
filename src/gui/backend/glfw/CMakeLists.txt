# ==================================================================================================
# gfc.ui.glfw - GLFW platform backend (GUI-007, ARC-005)
# ==================================================================================================
# Purpose  : The application window: events, custom window chrome and the Vulkan surface. Satisfies
#            the gfc::ui::PlatformBackend concept.
# Provides : library gfc_ui_glfw (alias gfc::ui_glfw), C++ module gfc.ui.glfw
# Depends  : public  gfc::ui glfw Vulkan::Headers
#            private X11::X11 (if found) gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::ui_glfw)
# Notes    : On X11 the window manager moves and resizes the window (_NET_WM_MOVERESIZE); without X11
#            headers GFC moves it itself.
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_ui_glfw)
add_library(gfc::ui_glfw ALIAS gfc_ui_glfw)

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_ui_glfw
    PUBLIC FILE_SET CXX_MODULES FILES glfw.cppm
    PRIVATE native_drag.cpp
)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_ui_glfw
    PUBLIC gfc::ui glfw Vulkan::Headers
    PRIVATE gfc::project_warnings
)
# X11 is optional: with it, window moves are handed to the window manager (smooth, snapping). Not searched
# on macOS, which may have the headers, too, while GLFW uses the window system of macOS.
if (NOT APPLE)
    find_package(X11)
endif ()
if (X11_FOUND)
    target_link_libraries(gfc_ui_glfw PRIVATE X11::X11)
    target_compile_definitions(gfc_ui_glfw PRIVATE GFC_HAVE_X11)
endif ()
