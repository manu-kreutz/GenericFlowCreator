# ==================================================================================================
# StaticAnalysis.cmake - clang-tidy (LNG-008)
# ==================================================================================================
# Purpose  : Runs clang-tidy with the project configuration (.clang-tidy, tests/.clang-tidy) on all
#            sources. Standalone clang-tidy cannot build C++ modules, so tools/clang-tidy.sh runs the
#            checks through `clangd --check` (decision D-6). A crash of clangd fails the run.
# Inputs   : the compile database of the build directory (CMAKE_EXPORT_COMPILE_COMMANDS)
# Provides : target `tidy`
# Usage    : include(StaticAnalysis) in the top-level CMakeLists.txt;
#            cmake --build --preset gcc-debug --target tidy  (slow: about 5 minutes)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_custom_target(
    tidy
    COMMAND "${PROJECT_SOURCE_DIR}/tools/clang-tidy.sh" "${PROJECT_BINARY_DIR}"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    COMMENT "Running clang-tidy on all sources"
    # Shows the progress of the script directly instead of buffering it until the end.
    USES_TERMINAL VERBATIM
)
