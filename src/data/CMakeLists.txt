# ==================================================================================================
# gfc.data - format-neutral document tree (ARC-007, ARC-008)
# ==================================================================================================
# Purpose  : The document tree (data::Value) that all decoders read, and the file format abstraction
#            (data::Format), so the model does not depend on JSON or any other format.
# Provides : library gfc_data (alias gfc::data), C++ module gfc.data
# Depends  : public  gfc::core
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::data)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_data)
add_library(gfc::data ALIAS gfc_data)

# --- Sources --------------------------------------------------------------------------------------
target_sources(gfc_data PUBLIC FILE_SET CXX_MODULES FILES data.cppm format.cppm value.cppm)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_data
    PUBLIC gfc::core
    PRIVATE gfc::project_warnings
)
