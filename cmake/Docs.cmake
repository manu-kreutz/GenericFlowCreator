# ==================================================================================================
# Docs.cmake - API reference and project documentation (DOC-001, DOC-003)
# ==================================================================================================
# Purpose  : Builds the documentation site: Doxygen extracts the C++ API as XML, Sphinx (Breathe,
#            MyST, Read-the-Docs theme, Mermaid) renders it together with docs/*.md as HTML.
# Inputs   : doxygen and sphinx-build on the PATH (both are installed in the dev container)
# Provides : target `docs` (preset docs); output in <build>/docs/html/index.html
# Usage    : include(Docs) in the top-level CMakeLists.txt; cmake --build --preset docs
# ==================================================================================================

# --- Tools ----------------------------------------------------------------------------------------
find_program(DOXYGEN_EXECUTABLE doxygen)
find_program(SPHINX_BUILD_EXECUTABLE sphinx-build)

if (NOT DOXYGEN_EXECUTABLE OR NOT SPHINX_BUILD_EXECUTABLE)
    message(
        STATUS "[GFC] doxygen and/or sphinx-build not found - the 'docs' target is not available"
    )
    return()
endif ()

# --- Target ---------------------------------------------------------------------------------------
set(GFC_DOCS_DIR "${PROJECT_BINARY_DIR}/docs")

add_custom_target(
    docs
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GFC_DOCS_DIR}/doxygen"
    # Doxygen: docs/Doxyfile reads the source and output folders from these environment variables.
    # It fails on undocumented entities and documentation errors (WARN_AS_ERROR, DOC-002).
    COMMAND
        ${CMAKE_COMMAND} -E env GFC_SOURCE_DIR=${PROJECT_SOURCE_DIR}
        GFC_DOXYGEN_OUTPUT=${GFC_DOCS_DIR}/doxygen ${DOXYGEN_EXECUTABLE}
        ${PROJECT_SOURCE_DIR}/docs/Doxyfile
    # Sphinx: -b html builds HTML, -W turns warnings into errors, --keep-going reports all of them
    # before failing, -q prints only warnings. docs/conf.py finds the Doxygen XML via GFC_DOXYGEN_XML.
    COMMAND
        ${CMAKE_COMMAND} -E env GFC_DOXYGEN_XML=${GFC_DOCS_DIR}/doxygen/xml
        ${SPHINX_BUILD_EXECUTABLE} -b html -W --keep-going -q ${PROJECT_SOURCE_DIR}/docs
        ${GFC_DOCS_DIR}/html
    # The JSON schemas get a stable address below the documentation (DOC-005).
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/schemas"
            "${GFC_DOCS_DIR}/html/schemas"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    COMMENT "Generating documentation (Doxygen + Sphinx) -> ${GFC_DOCS_DIR}/html/index.html"
    VERBATIM
)
