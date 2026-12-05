# clang-tidy via clangd (LNG-008), see tools/clang-tidy.sh
add_custom_target(
    tidy
    COMMAND "${PROJECT_SOURCE_DIR}/tools/clang-tidy.sh" "${PROJECT_BINARY_DIR}"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    COMMENT "Running clang-tidy on all sources"
    USES_TERMINAL
    VERBATIM
)
