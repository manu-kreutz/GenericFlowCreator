# Branch coverage with gcov + gcovr (TST-002)
set(GFC_COVERAGE_BRANCH_THRESHOLD 95 CACHE STRING "Minimum branch coverage in percent")

if(NOT GFC_ENABLE_COVERAGE)
    return()
endif()

add_compile_options(--coverage -fprofile-abs-path -fprofile-update=atomic -O0)
add_link_options(--coverage)

find_program(GCOVR_EXECUTABLE gcovr REQUIRED)

set(_gfc_coverage_dir "${PROJECT_BINARY_DIR}/coverage")
add_custom_target(
    coverage
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_gfc_coverage_dir}"
    COMMAND
        ${GCOVR_EXECUTABLE} --root "${PROJECT_SOURCE_DIR}" --object-directory "${PROJECT_BINARY_DIR}"
        --filter "${PROJECT_SOURCE_DIR}/src/" --exclude-throw-branches --exclude-unreachable-branches
        --exclude-noncode-lines --txt --txt-summary --html-details "${_gfc_coverage_dir}/index.html"
        --cobertura "${_gfc_coverage_dir}/cobertura.xml" --fail-under-branch ${GFC_COVERAGE_BRANCH_THRESHOLD}
    WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
    COMMENT "Generating coverage report (branch threshold: ${GFC_COVERAGE_BRANCH_THRESHOLD} %)"
    VERBATIM
)
