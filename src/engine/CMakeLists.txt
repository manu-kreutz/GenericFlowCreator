# ==================================================================================================
# gfc.engine - flow evaluation
# ==================================================================================================
# Purpose  : Evaluates a flow: values, outputs and checks of every node, in data-flow order.
# Provides : library gfc_engine (alias gfc::engine), C++ module gfc.engine
# Depends  : public  gfc::model
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::engine)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_engine)
add_library(gfc::engine ALIAS gfc_engine)

# --- Sources --------------------------------------------------------------------------------------
target_sources(gfc_engine PUBLIC FILE_SET CXX_MODULES FILES engine.cppm)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_engine
    PUBLIC gfc::model
    PRIVATE gfc::project_warnings
)
