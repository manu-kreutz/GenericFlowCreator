# ==================================================================================================
# tests/system - system tests of the real executables (TST-003)
# ==================================================================================================
# Purpose  : Runs gfc-cli like a user does and checks exit codes and output: help and version, the
#            shipped examples, invalid inputs that must be rejected, and the JSON schemas. Of the node
#            editor, only what works without a window (tools/smoke_test_gui.sh does the rest). Also what a
#            program does when a contract is violated.
# Inputs   : targets gfc_cli and, with GFC_BUILD_GUI, gfc_gui; GFC_TEST_FIXTURES (tests/CMakeLists.txt)
# Provides : CTest tests system.cli.*, system.gui.*, system.schemas.* and system.contract_violation
# Usage    : ctest --preset gcc-debug -R system
# ==================================================================================================

set(_examples "${PROJECT_SOURCE_DIR}/examples")
set(_data "${CMAKE_CURRENT_SOURCE_DIR}/data")

# --- Command line handling ------------------------------------------------------------------------
add_test(NAME system.cli.version COMMAND gfc_cli --version)
set_tests_properties(
    system.cli.version PROPERTIES PASS_REGULAR_EXPRESSION "^gfc-cli ${PROJECT_VERSION}\n$"
)

add_test(NAME system.cli.help COMMAND gfc_cli --help)
set_tests_properties(system.cli.help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: gfc-cli")

# WILL_FAIL: the test passes if gfc-cli exits with a non-zero code.
add_test(NAME system.cli.unknown_option COMMAND gfc_cli --does-not-exist)
set_tests_properties(system.cli.unknown_option PROPERTIES WILL_FAIL TRUE)

add_test(NAME system.cli.no_option COMMAND gfc_cli)
set_tests_properties(system.cli.no_option PROPERTIES WILL_FAIL TRUE)

# The node editor answers these without a display or a graphics driver.
if (GFC_BUILD_GUI)
    add_test(NAME system.gui.version COMMAND gfc_gui --version)
    set_tests_properties(
        system.gui.version PROPERTIES PASS_REGULAR_EXPRESSION
                                      "^GenericFlowCreator ${PROJECT_VERSION}\n$"
    )
    add_test(NAME system.gui.help COMMAND gfc_gui --help)
    set_tests_properties(
        system.gui.help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: GenericFlowCreator"
    )
    add_test(NAME system.gui.unknown_option COMMAND gfc_gui --does-not-exist)
    set_tests_properties(system.gui.unknown_option PROPERTIES WILL_FAIL TRUE)
endif ()

# --- Contract violations --------------------------------------------------------------------------
# The other test programs replace the handler for contract violations; this one has that of the programs.
if (GFC_CONTRACT_SEMANTIC STREQUAL "enforce")
    add_executable(gfc_contract_violation contract_violation.cpp)
    target_link_libraries(gfc_contract_violation PRIVATE gfc::core gfc::project_warnings)
    add_test(NAME system.contract_violation
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gfc_contract_violation> -P
                     ${CMAKE_CURRENT_SOURCE_DIR}/check_contract_violation.cmake
    )
endif ()

# --- Shipped examples -----------------------------------------------------------------------------
# The examples are valid and evaluate without errors; the festival has two known warnings.
add_test(NAME system.cli.validate_examples COMMAND gfc_cli validate ${_examples})
set_tests_properties(
    system.cli.validate_examples PROPERTIES PASS_REGULAR_EXPRESSION
                                            "1 flow file\\(s\\) checked, 0 error\\(s\\)"
)

add_test(NAME system.cli.evaluate_festival COMMAND gfc_cli evaluate ${_examples})
set_tests_properties(
    system.cli.evaluate_festival PROPERTIES PASS_REGULAR_EXPRESSION
                                            "phase imbalance of 4 kW exceeds 3 kW"
)

# Names in other languages arrive as arguments and appear in the output as they are.
set(_named "${CMAKE_CURRENT_BINARY_DIR}/Bühne 演出")
file(COPY "${_examples}/" DESTINATION "${_named}")
add_test(NAME system.cli.names_in_other_languages COMMAND gfc_cli validate ${_named}
                                                          ${_named}/größe.json
)
set_tests_properties(
    system.cli.names_in_other_languages PROPERTIES PASS_REGULAR_EXPRESSION
                                                   "Bühne 演出.größe.json: error: "
)

# --- Invalid inputs -------------------------------------------------------------------------------
# A formula that adds power and voltage is rejected when the library is loaded (UNT-003).
add_test(NAME system.cli.reject_invalid_library COMMAND gfc_cli validate ${_data}/invalid)
set_tests_properties(system.cli.reject_invalid_library PROPERTIES WILL_FAIL TRUE)
add_test(NAME system.cli.reject_invalid_library_message COMMAND gfc_cli validate ${_data}/invalid)
set_tests_properties(
    system.cli.reject_invalid_library_message
    PROPERTIES PASS_REGULAR_EXPRESSION
               "library.json:/node_types/0/outputs/out.P:3: error: cannot add power and voltage"
)

# An overloaded distributor makes the evaluation fail.
add_test(NAME system.cli.overloaded
         COMMAND gfc_cli evaluate ${_examples}/libraries/power.events.json ${_data}/overloaded.json
)
set_tests_properties(system.cli.overloaded PROPERTIES WILL_FAIL TRUE)
add_test(NAME system.cli.overloaded_message
         COMMAND gfc_cli evaluate ${_examples}/libraries/power.events.json ${_data}/overloaded.json
)
set_tests_properties(
    system.cli.overloaded_message
    PROPERTIES PASS_REGULAR_EXPRESSION "error: phase current 41.19 A exceeds the rating of 32 A"
)

# A cable that is too thin and too long for its load makes the evaluation fail (link types).
add_test(NAME system.cli.undersized_cable
         COMMAND gfc_cli evaluate ${_examples}/libraries/power.events.json
                 ${_data}/undersized_cable.json
)
set_tests_properties(system.cli.undersized_cable PROPERTIES WILL_FAIL TRUE)
add_test(NAME system.cli.undersized_cable_message
         COMMAND gfc_cli evaluate ${_examples}/libraries/power.events.json
                 ${_data}/undersized_cable.json
)
set_tests_properties(
    system.cli.undersized_cable_message
    PROPERTIES PASS_REGULAR_EXPRESSION
               "error: phase current 22.88 A exceeds the current-carrying capacity of 18 A"
)

# --- JSON schemas ---------------------------------------------------------------------------------
# The schemas and the decoder agree about thousands of slightly wrong documents (DOC-005). Skipped if the
# Python package jsonschema is not installed (an older dev container); in CI that is an error.
find_package(Python3 COMPONENTS Interpreter)
if (Python3_Interpreter_FOUND)
    add_test(
        NAME system.schemas.match_the_decoder
        COMMAND
            Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/compare_schemas.py
            $<TARGET_FILE:gfc_cli> ${PROJECT_SOURCE_DIR}/schemas ${_data}/schema ${_examples}
            ${_data}/overloaded.json ${_data}/undersized_cable.json
    )
    # The report of --format json fits its schema and says the same as the text output (CLI-004).
    add_test(NAME system.cli.json_report
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_report.py
                     $<TARGET_FILE:gfc_cli> ${PROJECT_SOURCE_DIR}/schemas ${_examples} ${_data}
    )
    set_tests_properties(
        system.schemas.match_the_decoder system.cli.json_report PROPERTIES SKIP_RETURN_CODE 77
    )
endif ()

# --- Common properties ----------------------------------------------------------------------------
# All tests of this folder: coverage fixture, and logs in the build folder.
get_property(
    _system_tests
    DIRECTORY
    PROPERTY TESTS
)
set_tests_properties(
    ${_system_tests} PROPERTIES FIXTURES_REQUIRED "${GFC_TEST_FIXTURES}" ENVIRONMENT
                                "GFC_LOG_PATH=${CMAKE_CURRENT_BINARY_DIR}/log/"
)
