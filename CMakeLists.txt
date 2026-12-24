# ==================================================================================================
# GenericFlowCreator - top-level build
# ==================================================================================================
# Purpose  : Sets up the toolchain (C++26, modules, `import std;`), the build options, the global
#            flags and the dependencies, then adds the libraries, front-ends and tests.
# Inputs   : the options below, normally set by a preset (CMakePresets.json, PLT-008)
# Provides : the targets of src/ and tests/; `docs`, `tidy`, `coverage` (see cmake/)
# Usage    : cmake --workflow --preset gcc-debug   (configure, build and test)
# ==================================================================================================

cmake_minimum_required(VERSION 4.5 FATAL_ERROR)

project(
    GenericFlowCreator
    VERSION 0.1.0
    DESCRIPTION "Generic node based tool for whatever needs"
    LANGUAGES CXX
)

# --- Guards ---------------------------------------------------------------------------------------
# Build files in the source tree would mix with the sources; always build in a separate folder.
if (PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(
        FATAL_ERROR
            "In-source builds are not allowed. Use a CMake preset, e.g. `cmake --preset gcc-debug`."
    )
endif ()

# Only GCC >= 16.1 supports everything GFC needs: C++26 contracts, modules and `import std;`
# (PLT-004, decision D-1).
if (NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16.1)
    message(
        FATAL_ERROR
            "GFC requires GCC >= 16.1 (C++26 contracts, modules, import std). "
            "Found: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}. See requirements.md PLT-004."
    )
endif ()

# --- Language standard, modules and `import std;` (PLT-002, PLT-003) ------------------------------
set(CMAKE_CXX_STANDARD 26) # C++26 ...
set(CMAKE_CXX_STANDARD_REQUIRED ON) # ... or fail; never fall back to an older standard
set(CMAKE_CXX_EXTENSIONS OFF) # -std=c++26, not -std=gnu++26: no compiler extensions
set(CMAKE_CXX_MODULE_STD ON) # build the `std` module, so sources can `import std;`
set(CMAKE_CXX_SCAN_FOR_MODULES ON) # find module dependencies, so modules build in the right order
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # compile_commands.json for clangd and clang-tidy

# --- Options --------------------------------------------------------------------------------------
# Front-ends and tests
option(GFC_BUILD_CLI "Build the gfc-cli executable" ON)
option(GFC_BUILD_GUI "Build the GUI executable" ON)
option(GFC_BUILD_TESTS "Build the test suite" ON)
# Release: the program then runs on systems with an older GCC, and no separate runtime library is
# shipped (D-25). OFF by default, because sanitizers and debuggers work best with the shared one.
option(GFC_STATIC_RUNTIME "Compile the C++ runtime of GCC into the programs (D-25)" OFF)
# Quality and safety (see the files in cmake/)
option(GFC_WARNINGS_AS_ERRORS "Treat compiler warnings as errors (LNG-010)" ON)
option(GFC_ENABLE_HARDENING "Enable standard library assertions and stack protection (LNG-010)" ON)
option(GFC_ENABLE_COVERAGE "Instrument for gcov branch coverage (TST-002)" OFF)
option(GFC_FUZZ "Build fuzz targets for AFL++ (compiler afl-g++-fast, TST-004)" OFF)
set(GFC_SANITIZERS
    ""
    CACHE STRING
          "Semicolon separated list of sanitizers, e.g. 'address;undefined' or 'thread' (LNG-009)"
)
set(GFC_CONTRACT_SEMANTIC
    "enforce"
    CACHE STRING "Contract evaluation semantic (LNG-004)"
)
set_property(CACHE GFC_CONTRACT_SEMANTIC PROPERTY STRINGS ignore observe enforce quick_enforce)
# Run-time defaults
set(GFC_LOG_PATH
    ""
    CACHE STRING "Default directory for GFC log files, ending in '/'; empty: a folder of the user"
)

# --- Global flags ---------------------------------------------------------------------------------
list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

# Flags that change the ABI or the module BMIs (contracts, sanitizers, coverage, hardening) apply to
# every target - including third-party code and the `std` module - so that all of them fit together.
include(Contracts)
include(Hardening)
include(Sanitizers)
include(Coverage)

if (MINGW)
    # GCC 16.2 writes the static variables of inline functions of the `std` module into every object file
    # without marking them as duplicates, so the linker of Windows refuses them. They are identical.
    add_link_options(-Wl,--allow-multiple-definition)
endif ()

# --- Dependencies ---------------------------------------------------------------------------------
include(CPM)
include(Dependencies)
include(Licenses)

# --- Project-wide targets and tools ---------------------------------------------------------------
# Warnings apply only to GFC's own targets, via gfc::project_warnings.
include(CompilerWarnings)
include(Docs)
include(StaticAnalysis)

# --- Libraries, front-ends and tests --------------------------------------------------------------
add_subdirectory(src)

if (GFC_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif ()
