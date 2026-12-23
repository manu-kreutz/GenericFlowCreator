# ==================================================================================================
# gfc.gui.app - the GUI application (GUI-003)
# ==================================================================================================
# Purpose  : The editor layer, which shows gfc.editor with Dear ImGui: the workbench (session, command
#            registry, settings), menus and shortcuts generated from the registry, panels as plug-ins in
#            a dockspace, dialogs and the status bar; and the executable, whose module gfc.gui.desktop
#            wires it to the GLFW + Vulkan backend and to the user's configuration folder.
# Provides : library gfc_gui_app (alias gfc::gui_app), C++ module gfc.gui.app;
#            executable gfc_gui (file name GenericFlowCreator)
# Depends  : public  gfc::editor gfc::gui_settings gfc::ui_imgui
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
           autosave.cppm
           canvas_view.cppm
           dock.cppm
           file_browser.cppm
           keys.cppm
           menus.cppm
           panel.cppm
           panels.cppm
           path_dialog.cppm
           replace_dialog.cppm
           restore_dialog.cppm
           shortcuts_panel.cppm
           title_bar.cppm
           unsaved_dialog.cppm
           widgets.cppm
           workbench.cppm
)

target_link_libraries(
    gfc_gui_app
    PUBLIC gfc::editor gfc::gui_settings gfc::ui_imgui
    PRIVATE gfc::project_warnings
)

# --- Executable -----------------------------------------------------------------------------------
# main.cpp only chooses the file formats; desktop.cppm (module gfc.gui.desktop) wires the backends.
add_executable(gfc_gui main.cpp)
target_sources(gfc_gui PRIVATE FILE_SET CXX_MODULES FILES desktop.cppm)
set_target_properties(gfc_gui PROPERTIES OUTPUT_NAME GenericFlowCreator)
target_link_libraries(gfc_gui PRIVATE gfc::gui_app gfc::io_json gfc::core gfc::project_warnings)
