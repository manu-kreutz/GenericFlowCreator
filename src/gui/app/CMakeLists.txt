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
           file_dialogs.cppm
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
           system_dialog.cppm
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
# main.cpp only chooses the file formats; desktop.cppm (module gfc.gui.desktop) wires the backends, and
# system_file_dialog.cppm (module gfc.gui.system_file_dialog) shows the file dialog of the system.
add_executable(gfc_gui main.cpp)
target_sources(gfc_gui PRIVATE FILE_SET CXX_MODULES FILES desktop.cppm system_file_dialog.cppm)
set_target_properties(gfc_gui PROPERTIES OUTPUT_NAME GenericFlowCreator)
target_link_libraries(gfc_gui PRIVATE gfc::gui_app gfc::io_json gfc::core gfc::project_warnings)
if (WIN32)
    # Parts of Windows: ole32 creates its file dialog, uuid has the names of the interfaces, and shell32 finds
    # the folder to start in.
    target_link_libraries(gfc_gui PRIVATE ole32 uuid shell32)
endif ()
gfc_use_utf8(gfc_gui)
gfc_bring_vulkan(gfc_gui gui)
# Graphics drivers may load a shared libstdc++ into the same process; the two do not meet, because Vulkan is
# a C interface and the program exports no C++ symbols (D-25).
gfc_make_self_contained(gfc_gui)
# On Windows a program of the desktop: started with a double click, it opens no terminal beside its window.
set_target_properties(gfc_gui PROPERTIES WIN32_EXECUTABLE ON)

# --- Install --------------------------------------------------------------------------------------
# Component gui: tools/package.sh makes an archive of its own from it. The menu entry and the icon are
# for Linux desktops, which find them when the archive is copied into a prefix such as ~/.local or /usr/local.
install(TARGETS gfc_gui RUNTIME DESTINATION bin COMPONENT gui)
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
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
endif ()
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
if (APPLE)
    gfc_install_licenses(gui MoltenVK)
endif ()

# Trial only: operates the file dialogs of Windows.
if (WIN32)
    add_executable(trial_dialog "${PROJECT_SOURCE_DIR}/trial/trial_dialog.cpp")
    target_sources(trial_dialog PRIVATE FILE_SET CXX_MODULES FILES system_file_dialog.cppm)
    target_link_libraries(trial_dialog PRIVATE gfc::gui_app gfc::core ole32 uuid shell32)
    gfc_use_utf8(trial_dialog)
    gfc_make_self_contained(trial_dialog)
endif ()
