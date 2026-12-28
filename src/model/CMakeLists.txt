# ==================================================================================================
# gfc.model - definitions, flows and edit operations
# ==================================================================================================
# Purpose  : Node and pin type definitions (libraries), flows, the edit operations that keep a flow valid,
#            and decoding/encoding of libraries and flows from and to the gfc.data document tree.
# Provides : library gfc_model (alias gfc::model), C++ module gfc.model
# Depends  : public  gfc::expr gfc::data
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::model)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_model)
add_library(gfc::model ALIAS gfc_model)

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_model
    PUBLIC FILE_SET
           CXX_MODULES
           FILES
           model.cppm
           definitions.cppm
           edit.cppm
           flow.cppm
           flow_checks.cppm
           flow_io.cppm
           library_io.cppm
           library_reference.cppm
           reader.cppm
           rules.cppm
)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_model
    PUBLIC gfc::expr gfc::data
    PRIVATE gfc::project_warnings
)
