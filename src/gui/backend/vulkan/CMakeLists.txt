# ==================================================================================================
# gfc.ui.vulkan - Vulkan renderer backend (GUI-007, ARC-005)
# ==================================================================================================
# Purpose  : Instance, device, swapchain and per-frame command buffers with Vulkan 1.3 dynamic
#            rendering; every Vulkan object is owned by a vk::raii handle. Satisfies the
#            gfc::ui::RenderBackend concept.
# Provides : library gfc_ui_vulkan (alias gfc::ui_vulkan), C++ module gfc.ui.vulkan
# Depends  : public  gfc::ui Vulkan::Headers
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::ui_vulkan)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_ui_vulkan)
add_library(gfc::ui_vulkan ALIAS gfc_ui_vulkan)

# --- Sources --------------------------------------------------------------------------------------
target_sources(gfc_ui_vulkan PUBLIC FILE_SET CXX_MODULES FILES vulkan.cppm)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_ui_vulkan
    PUBLIC gfc::ui Vulkan::Headers
    PRIVATE gfc::project_warnings
)
