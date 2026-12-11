# ==================================================================================================
# gfc.gui.app - the GUI application (GUI-003)
# ==================================================================================================
# Purpose  : The editor layer, which shows gfc.editor with Dear ImGui (menu and title bar, sidebar,
#            editor view, status bar), and the executable that wires it to the GLFW + Vulkan backend.
# Provides : library gfc_gui_app (alias gfc::gui_app), C++ module gfc.gui.app;
#            executable gfc_gui (file name GenericFlowCreator)
# Depends  : public  gfc::editor gfc::ui_imgui
#            private gfc::project_warnings
# Usage    : build/<preset>/src/gui/app/GenericFlowCreator [PATH...]
# ==================================================================================================

# --- Library --------------------------------------------------------------------------------------
add_library(gfc_gui_app)
add_library(gfc::gui_app ALIAS gfc_gui_app)

target_sources(
    gfc_gui_app
    PUBLIC FILE_SET
           CXX_MODULES
           FILES
           app.cppm
           canvas_view.cppm
           commands.cppm
           open_dialog.cppm
           panels.cppm
           title_bar.cppm
           unsaved_dialog.cppm
)

target_link_libraries(
    gfc_gui_app
    PUBLIC gfc::editor gfc::ui_imgui
    PRIVATE gfc::project_warnings
)

# --- Executable -----------------------------------------------------------------------------------
add_executable(gfc_gui main.cpp)
set_target_properties(gfc_gui PROPERTIES OUTPUT_NAME GenericFlowCreator)
target_link_libraries(gfc_gui PRIVATE gfc::gui_app gfc::io_json gfc::core gfc::project_warnings)
