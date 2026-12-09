# ==================================================================================================
# GenericFlowCreator - graphical front-end (GUI-001 ... GUI-007)
# ==================================================================================================
# Purpose  : The backends (GLFW platform, Vulkan renderer, Dear ImGui) and the GUI executable. The
#            backend-free libraries gfc.ui and gfc.editor are added by src/CMakeLists.txt, because they
#            are built and tested even without the GUI.
# Inputs   : GFC_FONT_DIRS  font directories from cmake/Dependencies.cmake
# Provides : libraries gfc::ui_glfw, gfc::ui_vulkan, gfc::ui_imgui, gfc::gui_app;
#            executable gfc_gui (file name GenericFlowCreator)
# Usage    : build/<preset>/src/gui/app/GenericFlowCreator [PATH...]
# ==================================================================================================

add_subdirectory(backend/glfw)
add_subdirectory(backend/vulkan)
add_subdirectory(backend/imgui)
add_subdirectory(app)
