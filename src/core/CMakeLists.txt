# ==================================================================================================
# gfc.core - basic building blocks
# ==================================================================================================
# Purpose  : Diagnostics, lookups, text parsing, strong types, logging, environment access, safe file
#            replacement, build information and the contract macros - everything the other modules share.
# Provides : library gfc_core (alias gfc::core), C++ module gfc.core
# Depends  : private spdlog::spdlog gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::core)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_core)
add_library(gfc::core ALIAS gfc_core)

# --- Generated sources ----------------------------------------------------------------------------
# The partition gfc.core:build_info carries the project name, version and default log directory
# into the code; @VARIABLE@ placeholders in the template are replaced at configure time.
configure_file(templates/build_info.cppm.in "${CMAKE_CURRENT_BINARY_DIR}/build_info.cppm" @ONLY)

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_core
    PUBLIC FILE_SET
           CXX_MODULES
           # The generated partition lives in the build folder, so both folders are module roots.
           BASE_DIRS
           "${CMAKE_CURRENT_SOURCE_DIR}"
           "${CMAKE_CURRENT_BINARY_DIR}"
           FILES
           core.cppm
           diagnostics.cppm
           environment.cppm
           files.cppm
           logger.cppm
           lookup.cppm
           strong_type.cppm
           text.cppm
           timestamp.cppm
           version.cppm
           "${CMAKE_CURRENT_BINARY_DIR}/build_info.cppm"
    # The contract macros (GFC_PRE, GFC_POST, GFC_ASSERT) and windows.h are the only headers.
    PUBLIC FILE_SET
           HEADERS
           BASE_DIRS
           include
           FILES
           include/gfc/contracts.hpp
           include/gfc/windows.hpp
)

if (WIN32 AND CMAKE_SYSTEM_PROCESSOR STREQUAL "ARM64")
    # In a library, so the linker takes it only for a program without a handler of its own: the tests have one.
    target_sources(gfc_core PRIVATE contract_violation_handler.cpp)
endif ()

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(gfc_core PRIVATE spdlog::spdlog gfc::project_warnings)
