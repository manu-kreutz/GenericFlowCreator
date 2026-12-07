# ==================================================================================================
# gfc.units - physical units and quantity kinds (UNT-001 ... UNT-006)
# ==================================================================================================
# Purpose  : The run-time type system of quantities: dimensions, kinds, units and quantity parsing.
#            Its catalogue is verified against mp-units at compile time.
# Provides : library gfc_units (alias gfc::units), C++ module gfc.units
# Depends  : public  gfc::core mp-units::mp-units
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::units)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_units)
add_library(gfc::units ALIAS gfc_units)

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_units
    PUBLIC FILE_SET
           CXX_MODULES
           FILES
           units.cppm
           catalogue.cppm
           dimension.cppm
           quantity.cppm
           registry.cppm
)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_units
    PUBLIC gfc::core mp-units::mp-units
    PRIVATE gfc::project_warnings
)
