# --- Doxygen ---
# Find Doxygen
find_package(Doxygen)
if (DOXYGEN_FOUND)
  # Set Doxygen input and output directories
  set(DOXYGEN_INPUT ${CMAKE_SOURCE_DIR})
  set(DOXYGEN_OUTPUT ${CMAKE_BINARY_DIR}/doxygen)

  # Create a Doxygen target
  add_custom_target(doxygen
    COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_SOURCE_DIR}/Doxyfile
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Generating API documentation with Doxygen"
    VERBATIM
  )
else()
  message(WARNING "Doxygen not found. Cannot generate documentation.")
endif()
