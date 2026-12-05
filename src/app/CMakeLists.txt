# ==================================================================================================
# gfc.app - use cases shared by all front-ends
# ==================================================================================================
# Purpose  : Loading, validating and saving documents, independent of the user interface.
# Provides : library gfc_app (alias gfc::app), C++ module gfc.app
# Depends  : public  gfc::model
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::app)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_app)
add_library(gfc::app ALIAS gfc_app)

# --- Sources --------------------------------------------------------------------------------------
target_sources(gfc_app PUBLIC FILE_SET CXX_MODULES FILES app.cppm)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_app
    PUBLIC gfc::model
    PRIVATE gfc::project_warnings
)
