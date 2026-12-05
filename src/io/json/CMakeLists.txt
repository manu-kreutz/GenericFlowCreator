# ==================================================================================================
# gfc.io.json - JSON file format (ARC-008)
# ==================================================================================================
# Purpose  : Translates JSON text to and from the gfc.data document tree. The only module that uses
#            nlohmann/json (privately), so the JSON library can be exchanged here alone.
# Provides : library gfc_io_json (alias gfc::io_json), C++ module gfc.io.json
# Depends  : public  gfc::data
#            private nlohmann_json::nlohmann_json gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::io_json)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_io_json)
add_library(gfc::io_json ALIAS gfc_io_json)

# --- Sources --------------------------------------------------------------------------------------
target_sources(gfc_io_json PUBLIC FILE_SET CXX_MODULES FILES json.cppm)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_io_json
    PUBLIC gfc::data
    PRIVATE nlohmann_json::nlohmann_json gfc::project_warnings
)
