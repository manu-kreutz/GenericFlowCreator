cmake_minimum_required(VERSION 4.5 FATAL_ERROR)

project(
    GenericFlowCreator
    VERSION 0.1.0
    DESCRIPTION "Generic node based tool for whatever needs"
    LANGUAGES CXX
)

if (PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(
        FATAL_ERROR
            "In-source builds are not allowed. Use a CMake preset, e.g. `cmake --preset gcc-debug`."
    )
endif ()

# --- Language standard, modules and `import std;` (PLT-002, PLT-003) ---
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_MODULE_STD ON)
set(CMAKE_CXX_SCAN_FOR_MODULES ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Supported toolchain (PLT-004, decision D-1) ---
if (NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16.1)
    message(
        FATAL_ERROR
            "GFC requires GCC >= 16.1 (C++26 contracts, modules, import std). "
            "Found: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}. See requirements.md PLT-004."
    )
endif ()

# --- Options ---
option(GFC_BUILD_CLI "Build the gfc-cli executable" ON)
option(GFC_BUILD_GUI "Build the GUI executable" ON)
option(GFC_BUILD_TESTS "Build the test suite" ON)
option(GFC_WARNINGS_AS_ERRORS "Treat compiler warnings as errors (LNG-010)" ON)
option(GFC_ENABLE_COVERAGE "Instrument for gcov branch coverage (TST-002)" OFF)
option(GFC_FUZZ "Build fuzz targets for AFL++ (compiler afl-g++-fast, TST-004)" OFF)
option(GFC_ENABLE_HARDENING "Enable standard library assertions and stack protection (LNG-010)" ON)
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
set(GFC_LOG_PATH
    "${CMAKE_INSTALL_PREFIX}/log/"
    CACHE STRING "Default directory for GFC log files"
)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

# Flags that change the ABI or the BMI (contracts, sanitizers, coverage, hardening) are applied
# globally, so that every target - including third-party code and the `std` module - is built
# consistently.
include(Contracts)
include(Hardening)
include(Sanitizers)
include(Coverage)

include(CPM)
include(Dependencies)

# Warnings are applied only to GFC's own targets via gfc::project_warnings.
include(CompilerWarnings)
include(Docs)
include(StaticAnalysis)

add_subdirectory(src)

if (GFC_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif ()
