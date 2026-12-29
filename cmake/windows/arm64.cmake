# ==================================================================================================
# arm64.cmake - toolchain file: builds for Windows on ARM64 (PLT-001, D-38)
# ==================================================================================================
# Purpose  : No GCC runs on Windows ARM64 itself. MSYS2 has one that runs on x86_64 and builds for ARM64;
#            Windows runs it through emulation, so one ARM64 computer can build and test.
# Inputs   : the MSYS2 packages mingw-w64-cross-mingwarm64-gcc, cmake and ninja, in the shell CLANGARM64
# Provides : target system, compilers and the linking of every program with the C++ runtime inside
# Usage    : cmake --workflow --preset windows-arm64-release
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR ARM64)

# --- Compilers ------------------------------------------------------------------------------------
set(_gfc_cross_tools "/opt/bin/aarch64-w64-mingw32")
set(CMAKE_C_COMPILER "${_gfc_cross_tools}-gcc")
set(CMAKE_CXX_COMPILER "${_gfc_cross_tools}-g++")
set(CMAKE_RC_COMPILER "${_gfc_cross_tools}-windres")
set(GFC_WINDRES
    "${_gfc_cross_tools}-windres"
    CACHE FILEPATH "Compiler for the resources of Windows (cmake/Programs.cmake)"
)

# --- Link options ---------------------------------------------------------------------------------
# Also the tests: the DLLs of the cross compiler are in a folder where Windows does not look for them.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
