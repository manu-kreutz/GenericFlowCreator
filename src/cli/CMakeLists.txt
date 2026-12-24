# ==================================================================================================
# gfc-cli - command line front-end (CLI-001)
# ==================================================================================================
# Purpose  : Validates and evaluates libraries and flows from the command line. The logic is a
#            library (gfc.cli) so that unit tests can call it; the executable only wires it up.
# Inputs   : GFC_STATIC_RUNTIME  option (top-level CMakeLists.txt)
# Provides : library gfc_cli_lib (alias gfc::cli_lib), C++ module gfc.cli;
#            executable gfc_cli (file name gfc-cli)
# Depends  : public  gfc::app gfc::engine
#            private gfc::io_json (executable: the file formats are chosen here)
# Usage    : build/<preset>/src/cli/gfc-cli --help
# ==================================================================================================

# --- Library with the testable CLI logic ----------------------------------------------------------
add_library(gfc_cli_lib)
add_library(gfc::cli_lib ALIAS gfc_cli_lib)

target_sources(gfc_cli_lib PUBLIC FILE_SET CXX_MODULES FILES cli.cppm report.cppm)

target_link_libraries(
    gfc_cli_lib
    PUBLIC gfc::app gfc::engine
    PRIVATE gfc::project_warnings
)

# --- Executable -----------------------------------------------------------------------------------
add_executable(gfc_cli main.cpp)
set_target_properties(gfc_cli PROPERTIES OUTPUT_NAME gfc-cli)
if (GFC_STATIC_RUNTIME)
    # Take libstdc++ and libgcc from their static libraries, so the program needs only the C library.
    target_link_options(gfc_cli PRIVATE -static-libstdc++ -static-libgcc)
endif ()

# main.cpp is the composition root: it injects the JSON format (ARC-008).
target_link_libraries(gfc_cli PRIVATE gfc::cli_lib gfc::io_json gfc::project_warnings)

# --- Install --------------------------------------------------------------------------------------
# Component cli: tools/package.sh installs only this one (the GUI needs Vulkan/GLFW at run time).
install(TARGETS gfc_cli RUNTIME DESTINATION bin COMPONENT cli)
gfc_install_licenses(cli spdlog nlohmann_json mp-units)
