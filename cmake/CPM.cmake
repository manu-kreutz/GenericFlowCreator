# ==================================================================================================
# CPM.cmake - bootstrap of the CPM.cmake package manager (PLT-007)
# ==================================================================================================
# Purpose  : Downloads a pinned, checksum-verified release of CPM.cmake once and includes it.
# Inputs   : CPM_SOURCE_CACHE  CMake or environment variable (set in the dev container): download
#                              cache shared by all build folders; otherwise <build>/cmake is used
# Provides : the CPMAddPackage() command, used by Dependencies.cmake
# Usage    : include(CPM) in the top-level CMakeLists.txt, before include(Dependencies)
# ==================================================================================================

# --- Pinned version -------------------------------------------------------------------------------
set(CPM_DOWNLOAD_VERSION 0.43.2)
set(CPM_HASH_SUM "49a3bef91ceb65bb66d57255e12d1ffd22abc2f6408fa9fe4534c544a2f232aa")

# --- Download location ----------------------------------------------------------------------------
if (CPM_SOURCE_CACHE)
    set(CPM_DOWNLOAD_LOCATION "${CPM_SOURCE_CACHE}/cpm/CPM_${CPM_DOWNLOAD_VERSION}.cmake")
elseif (DEFINED ENV{CPM_SOURCE_CACHE})
    set(CPM_DOWNLOAD_LOCATION "$ENV{CPM_SOURCE_CACHE}/cpm/CPM_${CPM_DOWNLOAD_VERSION}.cmake")
else ()
    set(CPM_DOWNLOAD_LOCATION "${CMAKE_BINARY_DIR}/cmake/CPM_${CPM_DOWNLOAD_VERSION}.cmake")
endif ()

get_filename_component(CPM_DOWNLOAD_LOCATION "${CPM_DOWNLOAD_LOCATION}" ABSOLUTE)

# --- Download (verified against the SHA-256 checksum above) and include ---------------------------
file(DOWNLOAD
     "https://github.com/cpm-cmake/CPM.cmake/releases/download/v${CPM_DOWNLOAD_VERSION}/CPM.cmake"
     "${CPM_DOWNLOAD_LOCATION}" EXPECTED_HASH SHA256=${CPM_HASH_SUM}
)

include("${CPM_DOWNLOAD_LOCATION}")
