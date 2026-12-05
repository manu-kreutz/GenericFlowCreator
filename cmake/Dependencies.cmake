# ==================================================================================================
# Dependencies.cmake - third-party libraries, pinned (PLT-007, requirements §11)
# ==================================================================================================
# Purpose  : Fetches every third-party library at a fixed version with CPM.cmake, so every build uses
#            exactly the same code. All packages are added as SYSTEM: their headers do not trigger
#            GFC's strict warnings (LNG-010).
# Inputs   : GFC_BUILD_TESTS  option; GoogleTest is only fetched when tests are built
#            CPM_SOURCE_CACHE environment variable; download cache shared by all build folders
# Provides : spdlog::spdlog, nlohmann_json::nlohmann_json, mp-units::mp-units, GTest::gtest(_main)
# Usage    : include(CPM) and include(Dependencies) in the top-level CMakeLists.txt
# ==================================================================================================

# --- spdlog: logging (DEP-002) --------------------------------------------------------------------

CPMAddPackage(
    NAME spdlog
    GITHUB_REPOSITORY gabime/spdlog
    GIT_TAG v1.17.0
    SYSTEM YES
    # SPDLOG_USE_STD_FORMAT: format with std::format instead of the bundled fmt library.
    OPTIONS "SPDLOG_USE_STD_FORMAT ON" "SPDLOG_BUILD_EXAMPLE OFF" "SPDLOG_BUILD_TESTS OFF"
            "SPDLOG_INSTALL OFF"
)
# spdlog forces C++20; build it as C++26 so that only one `std` module (BMI) exists in the build.
# Otherwise clangd may pick the C++20 `std` module and fail to load it for the C++26 sources (D-8).
set_target_properties(spdlog PROPERTIES CXX_STANDARD ${CMAKE_CXX_STANDARD})

# --- nlohmann/json: JSON parser (DEP-003) ---------------------------------------------------------
# Used only by the JSON format module gfc.io.json, never by gfc.core (ARC-008).
CPMAddPackage(
    NAME nlohmann_json
    GITHUB_REPOSITORY nlohmann/json
    GIT_TAG v3.12.0
    SYSTEM YES
    OPTIONS "JSON_BuildTests OFF" "JSON_Install OFF"
)

# --- mp-units: compile-time units (DEP-001, UNT-001) -----------------------------------------------
# mp-units is consumed via its headers in the global module fragment (like spdlog), decision D-11:
# - Its C++ module (`import mp_units;`) does not compile with GCC 16 (v2.5.0: "partial
#   specialization in unbraced export-declaration" in chrono.h), see requirements.md OP-7.
# - With CMAKE_CXX_MODULE_STD its headers would `import std;` themselves, which is ill-formed
#   inside a global module fragment, so MP_UNITS_IMPORT_STD is removed again below.
CPMAddPackage(
    NAME mp-units
    GITHUB_REPOSITORY mpusz/mp-units
    GIT_TAG v2.5.0
    SOURCE_SUBDIR src
    SYSTEM YES
    # MP_UNITS_API_CONTRACTS NONE: no extra contract library; MP_UNITS_API_STD_FORMAT: use std::format.
    OPTIONS "MP_UNITS_API_CONTRACTS NONE" "MP_UNITS_API_STD_FORMAT ON"
            "MP_UNITS_BUILD_CXX_MODULES OFF" "MP_UNITS_INSTALL OFF"
)
get_target_property(_gfc_mp_units_defs mp-units-core INTERFACE_COMPILE_DEFINITIONS)
list(REMOVE_ITEM _gfc_mp_units_defs MP_UNITS_IMPORT_STD)
set_target_properties(
    mp-units-core PROPERTIES INTERFACE_COMPILE_DEFINITIONS "${_gfc_mp_units_defs}"
)

# --- GoogleTest: test framework (DEP-009, TST-007) ------------------------------------------------
if (GFC_BUILD_TESTS)
    CPMAddPackage(
        NAME googletest
        GITHUB_REPOSITORY google/googletest
        GIT_TAG v1.18.0
        SYSTEM YES
        # gtest_force_shared_crt: use the shared C run-time (only relevant for MSVC-style toolchains).
        OPTIONS "INSTALL_GTEST OFF" "BUILD_GMOCK ON" "gtest_force_shared_crt ON"
    )
endif ()
