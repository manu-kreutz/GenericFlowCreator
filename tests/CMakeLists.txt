# ==================================================================================================
# tests - automated tests (TST-001 ... TST-007)
# ==================================================================================================
# Purpose  : Unit tests (GoogleTest), system tests of the real gfc-cli, fuzz corpus replays, and the
#            documentation and formatting checks. Everything runs with `ctest`.
# Inputs   : GFC_BUILD_CLI, GFC_ENABLE_COVERAGE  options (top-level CMakeLists.txt)
# Provides : test executables gfc_<module>_unit_tests; CTest tests; the function gfc_add_test()
# Usage    : ctest --preset gcc-debug
# ==================================================================================================

include(GoogleTest)

# --- Paths in the test programs -------------------------------------------------------------------
# Where the test programs find the examples and the test data. The CMake of the MSYS2 shell, which builds for
# Windows on ARM64, has paths like /d/gfc, which programs of Windows cannot open: they need D:/gfc.
set(GFC_TEST_ROOT "${PROJECT_SOURCE_DIR}")
if (WIN32 AND PROJECT_SOURCE_DIR MATCHES "^/")
    execute_process(
        COMMAND cygpath --mixed "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE GFC_TEST_ROOT
        OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY
    )
endif ()

# --- Coverage fixture -----------------------------------------------------------------------------
# With coverage enabled, every test requires the fixture `coverage`: its setup test deletes the old
# gcov counters first (ResetCoverage.cmake), so a report only contains the current run.
set(GFC_TEST_FIXTURES "")
if (GFC_ENABLE_COVERAGE)
    add_test(NAME coverage.reset COMMAND ${CMAKE_COMMAND} -DBINARY_DIR=${PROJECT_BINARY_DIR} -P
                                         ${PROJECT_SOURCE_DIR}/cmake/ResetCoverage.cmake
    )
    set_tests_properties(coverage.reset PROPERTIES FIXTURES_SETUP coverage)
    set(GFC_TEST_FIXTURES coverage)
endif ()

# --- Test support library -------------------------------------------------------------------------
# Replaces the default contract violation handler by one that throws, so tests can expect contract
# violations (TST-005). An OBJECT library, so the replacement is always linked into every test
# executable - a static library member would be dropped because nothing references it.
add_library(gfc_test_support OBJECT support/contract_violation_handler.cpp)
target_link_libraries(
    gfc_test_support
    PUBLIC GTest::gtest
    PRIVATE gfc::project_warnings
)
target_include_directories(gfc_test_support PUBLIC support)

# --- gfc_add_test() -------------------------------------------------------------------------------
# Creates a GoogleTest executable and registers each of its tests with CTest.
#
#   gfc_add_test(<name> SOURCES <file>... LIBRARIES <target>...)
#
# DISCOVERY_MODE PRE_TEST lists the tests when CTest runs, not after the build, so building does not
# execute test binaries. Every test writes its log into the build folder (GFC_LOG_PATH).
function (gfc_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LIBRARIES")
    add_executable(${name} ${ARG_SOURCES})
    gfc_use_utf8(${name})
    target_link_libraries(
        ${name} PRIVATE gfc_test_support GTest::gtest_main gfc::project_warnings ${ARG_LIBRARIES}
    )
    gtest_discover_tests(
        ${name} DISCOVERY_MODE PRE_TEST
        PROPERTIES ENVIRONMENT "GFC_LOG_PATH=${CMAKE_CURRENT_BINARY_DIR}/log/" FIXTURES_REQUIRED
                   "${GFC_TEST_FIXTURES}"
    )
endfunction ()

# --- Unit tests (one executable per module) -------------------------------------------------------
gfc_add_test(
    gfc_core_unit_tests
    SOURCES unit/core/strong_type_test.cpp
            unit/core/environment_test.cpp
            unit/core/files_test.cpp
            unit/core/timestamp_test.cpp
            unit/core/logger_test.cpp
            unit/core/build_info_test.cpp
            unit/core/diagnostics_test.cpp
            unit/core/lookup_test.cpp
            unit/core/text_test.cpp
            unit/core/version_test.cpp
    LIBRARIES gfc::core
)
gfc_add_test(
    gfc_units_unit_tests
    SOURCES unit/units/units_test.cpp unit/units/mp_units_test.cpp unit/units/dictionary_test.cpp
    LIBRARIES gfc::units
)
# The fuzzing dictionaries must list every unit and kind of the registry (TST-004).
target_compile_definitions(
    gfc_units_unit_tests PRIVATE GFC_FUZZ_DICTIONARY_DIR="${GFC_TEST_ROOT}/tests/fuzz/dictionaries"
)
gfc_add_test(
    gfc_data_unit_tests
    SOURCES unit/data/data_test.cpp unit/io/json_test.cpp
    LIBRARIES gfc::io_json
)
gfc_add_test(
    gfc_expr_unit_tests
    SOURCES unit/expr/expr_test.cpp
    LIBRARIES gfc::expr
)
gfc_add_test(
    gfc_model_unit_tests
    SOURCES unit/model/model_test.cpp unit/model/link_type_test.cpp
    LIBRARIES gfc::model gfc::io_json
)
gfc_add_test(
    gfc_engine_unit_tests
    SOURCES unit/engine/engine_test.cpp unit/engine/link_evaluation_test.cpp unit/app/app_test.cpp
    LIBRARIES gfc::engine gfc::app gfc::io_json
)
# The engine and app tests load the shipped examples.
target_compile_definitions(
    gfc_engine_unit_tests PRIVATE GFC_EXAMPLES_DIR="${GFC_TEST_ROOT}/examples"
)

# The GUI framework has no third-party dependency, so it is tested in every configuration (TST-002).
gfc_add_test(
    gfc_ui_unit_tests
    SOURCES unit/ui/layer_test.cpp unit/ui/values_test.cpp unit/ui/command_test.cpp
    LIBRARIES gfc::ui
)

# The node editor core uses no GUI library either; it is tested with the shipped example and with
# hand-made scenes, and saves into temporary copies of the example.
gfc_add_test(
    gfc_editor_unit_tests
    SOURCES unit/editor/editor_test.cpp
    LIBRARIES gfc::editor gfc::io_json
)
target_compile_definitions(
    gfc_editor_unit_tests PRIVATE GFC_EXAMPLES_DIR="${GFC_TEST_ROOT}/examples"
                                  GFC_TEST_DATA_DIR="${GFC_TEST_ROOT}/tests/system/data"
)

# The GUI settings use no GUI library; they are read from and written to temporary folders.
gfc_add_test(
    gfc_gui_settings_unit_tests
    SOURCES unit/gui/settings_test.cpp
    LIBRARIES gfc::gui_settings gfc::io_json
)

# The editor layer runs in a headless Dear ImGui context, so it needs the GUI libraries but no window.
if (GFC_BUILD_GUI)
    gfc_add_test(
        gfc_gui_unit_tests
        SOURCES unit/gui/autosave_test.cpp unit/gui/editor_layer_test.cpp unit/gui/frames_test.cpp
                unit/gui/start_test.cpp unit/gui/workbench_test.cpp
        LIBRARIES gfc::gui_app gfc::io_json
    )
    target_compile_definitions(
        gfc_gui_unit_tests PRIVATE GFC_EXAMPLES_DIR="${GFC_TEST_ROOT}/examples"
    )
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT GFC_SANITIZERS)
        add_subdirectory(vulkan_layer)
    endif ()
endif ()

# --- CLI unit and system tests --------------------------------------------------------------------
if (GFC_BUILD_CLI)
    gfc_add_test(
        gfc_cli_unit_tests
        SOURCES unit/cli/cli_test.cpp
        LIBRARIES gfc::cli_lib gfc::io_json
    )
    target_compile_definitions(
        gfc_cli_unit_tests PRIVATE GFC_EXAMPLES_DIR="${GFC_TEST_ROOT}/examples"
                                   GFC_TEST_DATA_DIR="${GFC_TEST_ROOT}/tests/system/data"
    )
    add_subdirectory(system)
endif ()

# --- Fuzz targets (TST-004) -----------------------------------------------------------------------
add_subdirectory(fuzz)

# --- Benchmark ------------------------------------------------------------------------------------
add_subdirectory(benchmark)

# --- Source checks (DOC-002, LNG-008) -------------------------------------------------------------
# Every function in every language is documented: C++ with @brief, @param with direction, @tparam and
# @return - in the sources and in the tests, which Doxygen does not read; Python with a docstring with
# :param: and :returns:; shell functions with a comment naming their arguments. Doxygen cannot check
# parameters of exported module functions (OP-12), so a script does.
find_package(Python3 COMPONENTS Interpreter)
if (Python3_Interpreter_FOUND)
    add_test(
        NAME docs.function_documentation
        COMMAND
            Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/check_docs.py
            ${PROJECT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/tools
            ${PROJECT_SOURCE_DIR}/docs
    )
endif ()

# All C++ and CMake files are formatted (clang-format, cmake-format).
find_program(CLANG_FORMAT_EXECUTABLE clang-format)
find_program(CMAKE_FORMAT_EXECUTABLE cmake-format)
if (CLANG_FORMAT_EXECUTABLE AND CMAKE_FORMAT_EXECUTABLE)
    add_test(NAME format.check COMMAND ${PROJECT_SOURCE_DIR}/tools/check_format.sh)
endif ()
