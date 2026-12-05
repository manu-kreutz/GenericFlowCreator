# Documentation: Doxygen (XML) + Sphinx (Breathe, Read-the-Docs theme, MyST) -> GitHub Pages (DOC-001, DOC-003)
find_program(DOXYGEN_EXECUTABLE doxygen)
find_program(SPHINX_BUILD_EXECUTABLE sphinx-build)

if(NOT DOXYGEN_EXECUTABLE OR NOT SPHINX_BUILD_EXECUTABLE)
    message(STATUS "[GFC] doxygen and/or sphinx-build not found - the 'docs' target is not available")
    return()
endif()

set(GFC_DOCS_DIR "${PROJECT_BINARY_DIR}/docs")

add_custom_target(
    docs
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GFC_DOCS_DIR}/doxygen"
    COMMAND ${CMAKE_COMMAND} -E env GFC_SOURCE_DIR=${PROJECT_SOURCE_DIR} GFC_DOXYGEN_OUTPUT=${GFC_DOCS_DIR}/doxygen
            ${DOXYGEN_EXECUTABLE} ${PROJECT_SOURCE_DIR}/docs/Doxyfile
    COMMAND ${CMAKE_COMMAND} -E env GFC_DOXYGEN_XML=${GFC_DOCS_DIR}/doxygen/xml ${SPHINX_BUILD_EXECUTABLE} -b html -W
            --keep-going -q ${PROJECT_SOURCE_DIR}/docs ${GFC_DOCS_DIR}/html
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    COMMENT "Generating documentation (Doxygen + Sphinx) -> ${GFC_DOCS_DIR}/html/index.html"
    VERBATIM
)
