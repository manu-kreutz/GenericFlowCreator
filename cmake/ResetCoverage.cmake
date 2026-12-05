# Removes all gcov counter files below BINARY_DIR, so every coverage test run starts from zero
# and stale counters of recompiled objects cannot corrupt the report (TST-002).
# Usage: cmake -DBINARY_DIR=<dir> -P ResetCoverage.cmake
file(GLOB_RECURSE _gcda_files "${BINARY_DIR}/*.gcda")
if(_gcda_files)
    file(REMOVE ${_gcda_files})
endif()
