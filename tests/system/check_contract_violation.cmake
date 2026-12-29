# ==================================================================================================
# check_contract_violation.cmake - script: a violated contract ends the program (LNG-004)
# ==================================================================================================
# Purpose  : Runs a program that violates a contract and expects that it fails and says which condition
#            was violated. CTest cannot do that itself: for it, a program that aborts always fails.
# Inputs   : PROGRAM  the program (tests/system/contract_violation.cpp)
# Usage    : cmake -DPROGRAM=<program> -P check_contract_violation.cmake
# ==================================================================================================

execute_process(
    COMMAND "${PROGRAM}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
)
if (result STREQUAL "0")
    message(FATAL_ERROR "The program went on after the violation. Output:\n${output}")
endif ()
string(FIND "${output}" "number % 2 == 0" position)
if (position EQUAL -1)
    message(FATAL_ERROR "The condition is missing in the output (exit code ${result}):\n${output}")
endif ()
