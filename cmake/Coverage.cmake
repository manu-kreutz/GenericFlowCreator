# ==================================================================================================
# Coverage.cmake - branch coverage with gcov and gcovr (TST-002)
# ==================================================================================================
# Purpose  : Instruments the build for coverage and provides the `coverage` target, which writes the
#            reports and fails if branch coverage is below the threshold.
# Inputs   : GFC_ENABLE_COVERAGE            option, default OFF (preset gcc-coverage turns it on)
#            GFC_COVERAGE_BRANCH_THRESHOLD  cache string, minimum branch coverage in percent
# Provides : global compile and link options; target `coverage` (preset gcc-coverage-report)
# Usage    : include(Coverage) in the top-level CMakeLists.txt; the counters are reset before every
#            test run by the test fixture `coverage.reset` (tests/CMakeLists.txt, ResetCoverage.cmake)
# ==================================================================================================

# The goal is > 95 % (TST-002). Until it is reached, the gate is 94 %: coverage may not drop further.
set(GFC_COVERAGE_BRANCH_THRESHOLD
    94
    CACHE STRING "Minimum branch coverage in percent"
)

if (NOT GFC_ENABLE_COVERAGE)
    return()
endif ()

# --- Compile and link options ---------------------------------------------------------------------
add_compile_options(
    # Instruments every branch and line (-fprofile-arcs -ftest-coverage) and links the gcov run-time.
    --coverage
    # Stores absolute source paths in the coverage notes, so gcovr finds the sources from any folder.
    -fprofile-abs-path
    # Updates the counters atomically, so threads cannot lose counts.
    -fprofile-update=atomic
    # No optimisation: every branch in the report then corresponds to a branch in the source.
    -O0
)
add_link_options(--coverage)

# --- Report target --------------------------------------------------------------------------------
find_program(GCOVR_EXECUTABLE gcovr REQUIRED)

set(_gfc_coverage_dir "${PROJECT_BINARY_DIR}/coverage")
add_custom_target(
    coverage
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_gfc_coverage_dir}"
    COMMAND
        ${GCOVR_EXECUTABLE}
        # Where the sources and the coverage data (.gcno/.gcda) are; only src/ is measured, not tests.
        --root "${PROJECT_SOURCE_DIR}" --object-directory "${PROJECT_BINARY_DIR}" --filter
        "${PROJECT_SOURCE_DIR}/src/"
        # Rendering and platform code needs a window and a GPU, so it is not counted: the GUI backends
        # and the GUI's composition root (main.cpp and the backend wiring in desktop.cppm). The GUI logic
        # (gfc.ui, gfc.editor, gfc.gui.settings, gfc.gui.app) is (TST-002).
        --exclude "${PROJECT_SOURCE_DIR}/src/gui/backend/" --exclude
        "${PROJECT_SOURCE_DIR}/src/gui/app/main.cpp" --exclude
        "${PROJECT_SOURCE_DIR}/src/gui/app/desktop.cppm"
        # The objects of the GUI executable are not read either: it never runs in the tests, and its
        # instantiations of GUI templates for the real backend (e.g. ui::Application's main loop) would
        # count as uncovered code of those templates.
        --exclude-directory ".*/gfc_gui\\.dir"
        # Branches GCC adds for exception cleanup, branches it proves unreachable, and lines that
        # contain no code are not counted (TST-002).
        --exclude-throw-branches --exclude-unreachable-branches --exclude-noncode-lines
        # Compiler-generated branches of defaulted comparison operators (TST-002).
        --exclude-branches-by-pattern ".*operator(==|<=>)\\(.*\\) const = default;"
        # A function defined in a module interface is reported at its declaration in some translation
        # units and at its definition in others; merging them strictly would stop gcovr.
        --merge-mode-functions=separate
        # Reports: summary on the console, HTML for people, Cobertura XML for Codecov.
        --txt --txt-summary --html-details "${_gfc_coverage_dir}/index.html" --cobertura
        "${_gfc_coverage_dir}/cobertura.xml"
        # The gate: the target fails below the threshold.
        --fail-under-branch ${GFC_COVERAGE_BRANCH_THRESHOLD}
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
    COMMENT "Generating coverage report (branch threshold: ${GFC_COVERAGE_BRANCH_THRESHOLD} %)"
    VERBATIM
)
