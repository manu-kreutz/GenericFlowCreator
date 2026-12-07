# ==================================================================================================
# tests/fuzz - fuzz targets for every untrusted input (TST-004)
# ==================================================================================================
# Purpose  : Each target feeds arbitrary bytes into one input path (command line, JSON, quantity
#            strings, formulas, library and flow files, edit sessions) and checks that nothing
#            crashes and the target's invariants hold. Built in two ways:
#            - preset gcc-fuzz (GFC_FUZZ=ON, compiler afl-g++-fast): AFL++ binaries for tools/fuzz.sh
#            - all other presets: the same harnesses with a replay driver; the saved corpus runs as
#              a regular CTest test, so every input that once found a bug stays a test.
# Inputs   : GFC_FUZZ, GFC_BUILD_CLI  options; GFC_TEST_FIXTURES (tests/CMakeLists.txt)
# Provides : executables <name>_fuzz; CTest tests fuzz.<name>.corpus; <build>/fuzz_targets.txt
# Usage    : ctest --preset gcc-debug -R fuzz;  cmake --workflow --preset gcc-fuzz && tools/fuzz.sh
# ==================================================================================================

# --- Replay driver --------------------------------------------------------------------------------
# Provides main() for the non-fuzzing builds: runs the harness on every file of the corpus.
add_library(gfc_fuzz_replay_driver OBJECT support/replay_main.cpp)
target_link_libraries(gfc_fuzz_replay_driver PRIVATE gfc::project_warnings)

# --- gfc_add_fuzz_target() ------------------------------------------------------------------------
# Creates the fuzz target <name>_fuzz.
#
#   gfc_add_fuzz_target(<name> SOURCES <file>... LIBRARIES <target>... CORPUS <folder below corpus/>)
function (gfc_add_fuzz_target name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "CORPUS" "SOURCES;LIBRARIES")
    set(target ${name}_fuzz)
    add_executable(${target} ${ARG_SOURCES})
    target_link_libraries(${target} PRIVATE gfc::project_warnings ${ARG_LIBRARIES})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/support")

    set(corpus_dir "${CMAKE_CURRENT_SOURCE_DIR}/corpus/${ARG_CORPUS}")
    set_target_properties(${target} PROPERTIES GFC_FUZZ_CORPUS "${corpus_dir}")

    if (GFC_FUZZ)
        # AFL++ provides main() and drives LLVMFuzzerTestOneInput (libFuzzer-compatible interface).
        target_link_options(${target} PRIVATE -fsanitize=fuzzer)
        set_property(
            GLOBAL APPEND PROPERTY GFC_FUZZ_TARGETS "$<TARGET_FILE:${target}>|${corpus_dir}"
        )
    else ()
        target_link_libraries(${target} PRIVATE gfc_fuzz_replay_driver)
        add_test(NAME fuzz.${name}.corpus COMMAND ${target} "${corpus_dir}")
        set_tests_properties(
            fuzz.${name}.corpus PROPERTIES FIXTURES_REQUIRED "${GFC_TEST_FIXTURES}" ENVIRONMENT
                                           "GFC_LOG_PATH=${CMAKE_CURRENT_BINARY_DIR}/log/"
        )
    endif ()
endfunction ()

# --- Targets --------------------------------------------------------------------------------------
if (GFC_BUILD_CLI)
    gfc_add_fuzz_target(
        cli_arguments
        SOURCES cli_arguments_fuzz.cpp
        LIBRARIES gfc::cli_lib
        CORPUS cli_arguments
    )
endif ()

gfc_add_fuzz_target(
    json_document
    SOURCES json_document_fuzz.cpp
    LIBRARIES gfc::io_json
    CORPUS json_document
)
gfc_add_fuzz_target(
    quantity
    SOURCES quantity_fuzz.cpp
    LIBRARIES gfc::units
    CORPUS quantity
)
gfc_add_fuzz_target(
    formula
    SOURCES formula_fuzz.cpp
    LIBRARIES gfc::expr
    CORPUS formula
)

# User files and user interactions. flow_file and edit_session start from the power example, which
# GFC_EXAMPLES_DIR locates.
gfc_add_fuzz_target(
    library_file
    SOURCES library_file_fuzz.cpp
    LIBRARIES gfc::engine gfc::io_json gfc::model
    CORPUS library_file
)
gfc_add_fuzz_target(
    flow_file
    SOURCES flow_file_fuzz.cpp
    LIBRARIES gfc::app gfc::engine gfc::io_json gfc::model
    CORPUS flow_file
)
gfc_add_fuzz_target(
    edit_session
    SOURCES edit_session_fuzz.cpp
    LIBRARIES gfc::app gfc::engine gfc::io_json gfc::model
    CORPUS edit_session
)
foreach (target flow_file_fuzz edit_session_fuzz)
    target_compile_definitions(${target} PRIVATE GFC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
endforeach ()

# --- Target list for tools/fuzz.sh ----------------------------------------------------------------
# One line "<executable>|<corpus folder>" per target.
if (GFC_FUZZ)
    get_property(_gfc_fuzz_targets GLOBAL PROPERTY GFC_FUZZ_TARGETS)
    list(JOIN _gfc_fuzz_targets "\n" _gfc_fuzz_targets)
    file(
        GENERATE
        OUTPUT "${PROJECT_BINARY_DIR}/fuzz_targets.txt"
        CONTENT "${_gfc_fuzz_targets}\n"
    )
endif ()
