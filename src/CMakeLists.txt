# ==================================================================================================
# src - libraries and front-ends (ARC-002, ARC-003)
# ==================================================================================================
# Purpose  : Adds the library modules in dependency order, then the front-ends.
# Inputs   : GFC_BUILD_CLI, GFC_BUILD_GUI  options (top-level CMakeLists.txt)
# Provides : the targets gfc::core ... gfc::app, gfc::io_json, gfc::ui, gfc::editor, gfc::gui_settings,
#            gfc_cli, gfc_gui
# Usage    : add_subdirectory(src) in the top-level CMakeLists.txt
# ==================================================================================================

# --- Libraries (each depends only on the ones above it) -------------------------------------------
add_subdirectory(core)
add_subdirectory(units)
add_subdirectory(data)
add_subdirectory(expr)
add_subdirectory(model)
add_subdirectory(engine)
add_subdirectory(app)
add_subdirectory(io/json)
# The GUI framework, the node editor core and the GUI settings use no GUI library, so they are always built and tested;
# only the backends and the executable depend on GFC_BUILD_GUI (TST-002).
add_subdirectory(gui/ui)
add_subdirectory(gui/editor)
add_subdirectory(gui/settings)

# --- Front-ends -----------------------------------------------------------------------------------
if (GFC_BUILD_CLI)
    add_subdirectory(cli)
endif ()

if (GFC_BUILD_GUI)
    add_subdirectory(gui)
endif ()
