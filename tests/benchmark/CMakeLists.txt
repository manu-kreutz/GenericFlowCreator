# ==================================================================================================
# tests/benchmark - how the program scales with the size of a flow
# ==================================================================================================
# Purpose  : Measures loading, saving, evaluating, editing and drawing of generated power plans and the
#            memory of an undo step, and prints a table. Times only mean something in a release build;
#            CTest runs the smallest plan, so the benchmark keeps working in every configuration.
# Inputs   : GFC_TEST_FIXTURES (tests/CMakeLists.txt)
# Provides : executable gfc_benchmark; CTest test benchmark.runs
# Usage    : cmake --workflow --preset gcc-release
#            build/gcc-release/tests/benchmark/gfc_benchmark [<number of nodes>...]
# ==================================================================================================

add_executable(gfc_benchmark benchmark.cpp)
target_link_libraries(
    gfc_benchmark PRIVATE gfc::editor gfc::app gfc::engine gfc::io_json gfc::project_warnings
)
target_compile_definitions(gfc_benchmark PRIVATE GFC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")

gfc_use_utf8(gfc_benchmark)

add_test(NAME benchmark.runs COMMAND gfc_benchmark 29)
set_tests_properties(
    benchmark.runs PROPERTIES FIXTURES_REQUIRED "${GFC_TEST_FIXTURES}" ENVIRONMENT
                              "GFC_LOG_PATH=${CMAKE_CURRENT_BINARY_DIR}/log/"
)
