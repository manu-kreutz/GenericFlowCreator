# ==================================================================================================
# gfc.gui.app - the GUI application (GUI-003)
# ==================================================================================================
# Purpose  : The editor layer, which shows gfc.editor with Dear ImGui: the workbench (session, command
#            registry, settings), menus and shortcuts generated from the registry, panels as plug-ins in
#            a dockspace, dialogs and the status bar; and the executable, whose module gfc.gui.desktop
#            wires it to the GLFW + Vulkan backend and to the user's configuration folder.
# Inputs   : GFC_STATIC_RUNTIME  option (top-level CMakeLists.txt)
# Provides : library gfc_gui_app (alias gfc::gui_app), C++ module gfc.gui.app;
#            executable gfc_gui (file name GenericFlowCreator)
# Depends  : public  gfc::editor gfc::gui_settings gfc::ui_imgui
#            private gfc::project_warnings
# Usage    : build/<preset>/src/gui/app/GenericFlowCreator [PATH...]   (see --help)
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
           error_dialog.cppm
           file_browser.cppm
           frame_limit.cppm
           keys.cppm
           menus.cppm
           panel.cppm
           panels.cppm
           path_dialog.cppm
           replace_dialog.cppm
           restore_dialog.cppm
           shortcuts_panel.cppm
           start_options.cppm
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
if (GFC_STATIC_RUNTIME)
    # As for gfc-cli. Graphics drivers may load a shared libstdc++ into the same process; the two do not
    # meet, because Vulkan is a C interface and the program exports no C++ symbols (D-25).
    target_link_options(gfc_gui PRIVATE -static-libstdc++ -static-libgcc)
endif ()

# --- Install --------------------------------------------------------------------------------------
# Component gui: tools/package.sh makes an archive of its own from it. The menu entry and the icon are
# found when the archive is copied into a prefix such as ~/.local or /usr/local.
install(TARGETS gfc_gui RUNTIME DESTINATION bin COMPONENT gui)
install(
    FILES GenericFlowCreator.desktop
    DESTINATION share/applications
    COMPONENT gui
)
install(
    FILES "${PROJECT_SOURCE_DIR}/docs/media/logo.svg"
    DESTINATION share/icons/hicolor/scalable/apps
    RENAME GenericFlowCreator.svg
    COMPONENT gui
)
gfc_install_licenses(
    gui
    spdlog
    nlohmann_json
    mp-units
    glfw
    imgui
    inter_font
    jetbrains_mono_font
)
