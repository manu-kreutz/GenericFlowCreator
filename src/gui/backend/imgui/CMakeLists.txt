# ==================================================================================================
# gfc.ui.imgui - Dear ImGui backend (GUI-001, ARC-004)
# ==================================================================================================
# Purpose  : The ImGui context with GFC's fonts and theme, the replay of gfc.ui draw lists, and the
#            complete GLFW + Vulkan + ImGui backend (gfc::ui::Backend concept).
# Inputs   : GFC_FONT_DIRS  directories of the embedded fonts (cmake/Dependencies.cmake)
# Provides : library gfc_ui_imgui (alias gfc::ui_imgui), C++ module gfc.ui.imgui
# Depends  : public  gfc::ui_glfw gfc::ui_vulkan imgui::imgui
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::ui_imgui)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_ui_imgui)
add_library(gfc::ui_imgui ALIAS gfc_ui_imgui)

# --- Compile options ------------------------------------------------------------------------------
# --embed-dir: where `#embed <Inter-Regular.ttf>` finds the downloaded fonts (C++26 #embed).
foreach (_gfc_font_dir IN LISTS GFC_FONT_DIRS)
    set_property(
        SOURCE fonts.cpp
        APPEND
        PROPERTY COMPILE_OPTIONS "--embed-dir=${_gfc_font_dir}"
    )
endforeach ()

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_ui_imgui
    PUBLIC FILE_SET CXX_MODULES FILES imgui.cppm
    PRIVATE fonts.cpp
)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_ui_imgui
    PUBLIC gfc::ui_glfw gfc::ui_vulkan imgui::imgui
    PRIVATE gfc::project_warnings
)
