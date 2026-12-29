# ==================================================================================================
# gfc.ui - backend-free GUI framework (ARC-004, ARC-005)
# ==================================================================================================
# Purpose  : Layers, the application loop, events, window chrome, colours, themes and a draw list,
#            plus the concepts every backend (platform, renderer, UI toolkit) must satisfy. It uses no
#            third-party GUI library, so it is always built and covered by the unit tests (TST-002).
# Provides : library gfc_ui (alias gfc::ui), C++ module gfc.ui
# Depends  : public  gfc::core
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::ui)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_ui)
add_library(gfc::ui ALIAS gfc_ui)

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_ui
    PUBLIC FILE_SET
           CXX_MODULES
           FILES
           ui.cppm
           application.cppm
           backend.cppm
           chrome.cppm
           color.cppm
           command.cppm
           context.cppm
           draw.cppm
           event.cppm
           frames.cppm
           geometry.cppm
           graphics_recovery.cppm
           layer.cppm
           layer_stack.cppm
           theme.cppm
           window.cppm
)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_ui
    PUBLIC gfc::core
    PRIVATE gfc::project_warnings
)
