# This file is a bootstrap script for CPM.cmake.
# It downloads CPM.cmake to a local directory and includes it.

# Set the cache directory for CPM.cmake
if(NOT (CPM_SOURCE_CACHE OR (DEFINED ENV{CPM_SOURCE_CACHE} AND NOT $ENV{CPM_SOURCE_CACHE} STREQUAL "")))
  set(CPM_SOURCE_CACHE ${CMAKE_BINARY_DIR}/cpm_packages)
endif()

# Check if CPM.cmake is available and include it
if(NOT CPM_DOWNLOADED)
  if(EXISTS "${CPM_SOURCE_CACHE}/CPM.cmake")
    include(${CPM_SOURCE_CACHE}/CPM.cmake)
    set(CPM_DOWNLOADED TRUE)
  else()
    message(STATUS "Fetching CPM.cmake from GitHub ...")
    # Using a release version instead of a raw file from a branch
    file(DOWNLOAD
      https://github.com/cpm-cmake/CPM.cmake/releases/download/v0.42.0/CPM.cmake
      "${CPM_SOURCE_CACHE}/CPM.cmake"
    )
    include(${CPM_SOURCE_CACHE}/CPM.cmake)
    set(CPM_DOWNLOADED TRUE)
  endif()
endif()
