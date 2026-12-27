# ==================================================================================================
# Programs.cmake - settings of the executables on every platform (PLT-001, D-25)
# ==================================================================================================
# Purpose  : What a program needs beyond its code: UTF-8 as its code page on Windows, Vulkan on macOS, and
#            for released programs the C++ runtime inside the program.
# Inputs   : GFC_STATIC_RUNTIME    option (top-level CMakeLists.txt)
#            GFC_MOLTENVK_LIBRARY  on macOS, set by Dependencies.cmake
# Provides : functions gfc_use_utf8(<target>), gfc_bring_vulkan(<target> <component>) and
#            gfc_make_self_contained(<target>); on Windows global compile and link options
# Usage    : include(Programs) in the top-level CMakeLists.txt, then e.g. gfc_use_utf8(gfc_cli)
# ==================================================================================================

# --- Options for Windows --------------------------------------------------------------------------
if (WIN32)
    # -Wa,-mbig-obj: a debug build with modules has more sections than the usual object format allows.
    add_compile_options(-Wa,-mbig-obj)
    # GCC writes the static variables of inline functions that come from a module, such as those of
    # `import std;`, into every object file without marking them as duplicates, which the linker then
    # refuses (https://gcc.gnu.org/PR125301). This option takes the first of them. It would also hide a
    # function that GFC defines twice, but the Linux builds link the same code without it.
    add_link_options(-Wl,--allow-multiple-definition)
endif ()

# --- UTF-8 on Windows -----------------------------------------------------------------------------
# Without a manifest, Windows gives a program its arguments and environment variables in an old code page
# of the system, and file names with other characters get lost. With UTF-8, they arrive as on Linux, and as
# std::filesystem::path of GCC expects them. Needs Windows 10 version 1903 or newer.
if (WIN32)
    find_program(GFC_WINDRES windres REQUIRED)
    set(_gfc_utf8_resource "${CMAKE_CURRENT_BINARY_DIR}/utf8_manifest.obj")
    # Compiled here and not as a source of the targets, because CMake would pass it the global compile
    # options, which windres does not know.
    execute_process(
        COMMAND "${GFC_WINDRES}" --input utf8.rc --output "${_gfc_utf8_resource}" --output-format
                coff WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/windows" COMMAND_ERROR_IS_FATAL
                                       ANY
    )
    set_property(
        DIRECTORY
        APPEND
        PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/windows/utf8.rc"
                 "${CMAKE_CURRENT_LIST_DIR}/windows/utf8.manifest"
    )
    set(GFC_UTF8_RESOURCE
        "${_gfc_utf8_resource}"
        CACHE INTERNAL "Compiled manifest that sets UTF-8 as the code page"
    )
endif ()

# Gives a program UTF-8 arguments, environment variables and file names; needed only on Windows.
function (gfc_use_utf8 target)
    if (WIN32)
        target_link_libraries(${target} PRIVATE "${GFC_UTF8_RESOURCE}")
    endif ()
endfunction ()

# --- Vulkan on macOS ------------------------------------------------------------------------------
# Puts MoltenVK next to a program that draws with Vulkan, in the build folder and in the installed
# component; needed only on macOS. GLFW opens Vulkan by the name libvulkan.1.dylib, which belongs to the
# Vulkan loader. The loader chooses among several drivers; with a single one, MoltenVK can take its place.
function (gfc_bring_vulkan target component)
    if (NOT APPLE)
        return()
    endif ()
    set(_folder "${PROJECT_BINARY_DIR}/vulkan")
    file(COPY "${GFC_MOLTENVK_LIBRARY}" DESTINATION "${_folder}")
    file(CREATE_LINK libMoltenVK.dylib "${_folder}/libvulkan.1.dylib" SYMBOLIC)
    # @executable_path: the folder of the program, wherever the archive was unpacked.
    set_target_properties(
        ${target} PROPERTIES BUILD_RPATH "${_folder}" INSTALL_RPATH "@executable_path/../lib"
    )
    install(
        DIRECTORY "${_folder}/"
        DESTINATION lib
        COMPONENT ${component}
        USE_SOURCE_PERMISSIONS
    )
endfunction ()

# --- C++ runtime ----------------------------------------------------------------------------------
# Compiles the C++ runtime of GCC into a released program, so it runs on systems with an older GCC or none
# (GFC_STATIC_RUNTIME, D-25).
function (gfc_make_self_contained target)
    if (NOT GFC_STATIC_RUNTIME)
        return()
    endif ()
    if (WIN32)
        # Also the thread library of mingw-w64; only the DLLs that belong to Windows stay outside.
        target_link_options(${target} PRIVATE -static)
    else ()
        target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
    endif ()
    if (APPLE)
        # std::format converts character sets with iconv, a library of macOS. The shared C++ runtime links
        # it itself, the static one leaves it to the program.
        target_link_libraries(${target} PRIVATE iconv)
    endif ()
endfunction ()
