# ==================================================================================================
# gfc.expr - formula language (UNT-003)
# ==================================================================================================
# Purpose  : Parser, dimension and kind checker, and evaluator for the formulas of node types.
# Provides : library gfc_expr (alias gfc::expr), C++ module gfc.expr
# Depends  : public  gfc::units
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::expr)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_expr)
add_library(gfc::expr ALIAS gfc_expr)

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_expr
    PUBLIC FILE_SET
           CXX_MODULES
           FILES
           expr.cppm
           check.cppm
           evaluate.cppm
           syntax.cppm
           types.cppm
)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_expr
    PUBLIC gfc::units
    PRIVATE gfc::project_warnings
)
