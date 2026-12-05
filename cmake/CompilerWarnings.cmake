# Compiler warnings for GFC's own targets (LNG-010)
# Usage: target_link_libraries(<target> PRIVATE gfc::project_warnings)
#
# Deliberately not enabled:
#   -Wmissing-declarations  fires for every exported function of a module interface unit (GCC 16);
#                           its purpose (internal linkage) is covered by modules (no export = not visible).
add_library(gfc_project_warnings INTERFACE)
add_library(gfc::project_warnings ALIAS gfc_project_warnings)

target_compile_options(
    gfc_project_warnings
    INTERFACE -Wall
              -Wextra
              -Wpedantic
              -pedantic-errors
              -Wshadow
              -Wconversion
              -Wsign-conversion
              -Wold-style-cast
              -Wcast-align=strict
              -Wcast-qual
              -Wunused
              -Woverloaded-virtual
              -Wnon-virtual-dtor
              -Wnull-dereference
              -Wdouble-promotion
              -Wformat=2
              -Wformat-overflow=2
              -Wformat-truncation=2
              -Wformat-signedness
              -Wimplicit-fallthrough=5
              -Wmisleading-indentation
              -Wduplicated-cond
              -Wduplicated-branches
              -Wlogical-op
              -Wuseless-cast
              -Wredundant-decls
              -Wextra-semi
              -Wundef
              -Wsuggest-override
              -Wzero-as-null-pointer-constant
              -Wswitch-enum
              -Wfloat-equal
              -Warith-conversion
              -Wstrict-null-sentinel
              -Wcomma-subscript
              -Wvolatile
              -Wdeprecated-copy-dtor
              -Wmismatched-tags
              -Wredundant-tags
              -Wctad-maybe-unsupported
              -Wtrampolines
              -Wvla
              -Wstack-usage=65536
              -Wtrivial-auto-var-init
              $<$<BOOL:${GFC_WARNINGS_AS_ERRORS}>:-Werror>
)
