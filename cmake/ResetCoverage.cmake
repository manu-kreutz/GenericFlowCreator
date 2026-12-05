# ==================================================================================================
# ResetCoverage.cmake - deletes old coverage counters (TST-002)
# ==================================================================================================
# Purpose  : Removes all gcov counter files (*.gcda) below BINARY_DIR, so every test run starts from
#            zero and stale counters of recompiled objects cannot corrupt the report.
# Inputs   : BINARY_DIR  the build directory (passed with -D)
# Provides : nothing; a script, run in script mode
# Usage    : cmake -DBINARY_DIR=<dir> -P ResetCoverage.cmake  (test fixture `coverage.reset`)
# ==================================================================================================

file(GLOB_RECURSE _gcda_files "${BINARY_DIR}/*.gcda")
if (_gcda_files)
    file(REMOVE ${_gcda_files})
endif ()
