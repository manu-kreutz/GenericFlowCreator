# Set the minimum required version of CMake
cmake_minimum_required(VERSION 3.30..4.2.1 FATAL_ERROR)
# set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "d0edc3af-4c50-42ea-a356-e2862fe7a444") # value for CMake v4.2.1

# Set the project name and version
project(GenericFlowCreator
    VERSION 0.1.0
    DESCRIPTION "A generic flow creator application"
    LANGUAGES CXX
)

# Set the C++ standard to C++23
set(CMAKE_CXX_STANDARD 23 CACHE STRING "C++ standard" FORCE)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Verify CMake and C++ standard compatibility for modules
# if(CMAKE_VERSION VERSION_LESS "3.30")
#     message(FATAL_ERROR "CMake versions before 3.30 do not support <import std> properly")
# endif()
# if(CMAKE_CXX_STANDARD LESS 23)
#     message(FATAL_ERROR "Minimum C++23 needed for <import std>")
# endif()

# Disable implicit modules and enable experimental std import
# set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-implicit-modules")
# set(CMAKE_CXX_MODULE_STD ON)

# Use libc++18 on Clang
# if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
#     message(STATUS "Using libc++20 for STL")
#     add_compile_options(-stdlib=libc++)
#     set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -lc++ -lc++abi")
#     set(CMAKE_EXE_LINKER_FLAGS    "${CMAKE_EXE_LINKER_FLAGS}    -lc++ -lc++abi")
# endif()

# Include custom CMake modules
include(cmake/CPM.cmake)
include(cmake/Dependencies.cmake)
include(cmake/Doxygen.cmake)

# Add the src directory as a global include directory
include_directories(src)

# Add the src directory
add_subdirectory(src)
