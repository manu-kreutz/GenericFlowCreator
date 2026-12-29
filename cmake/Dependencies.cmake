# ==================================================================================================
# Dependencies.cmake - third-party libraries, pinned (PLT-007, requirements §11)
# ==================================================================================================
# Purpose  : Fetches every third-party library at a fixed version with CPM.cmake, so every build uses
#            exactly the same code. All packages are added as SYSTEM: their headers do not trigger
#            GFC's strict warnings (LNG-010).
# Inputs   : GFC_BUILD_TESTS  option; GoogleTest is only fetched when tests are built
#            GFC_BUILD_GUI    option; GLFW, Vulkan (MoltenVK on macOS), Dear ImGui and the fonts only
#                             for the GUI
#            CPM_SOURCE_CACHE environment variable; download cache shared by all build folders
# Provides : spdlog::spdlog, nlohmann_json::nlohmann_json, mp-units::mp-units, GTest::gtest(_main);
#            with the GUI: glfw, Vulkan::Headers, imgui::imgui and the variable GFC_FONT_DIRS; on
#            macOS also the variable GFC_MOLTENVK_LIBRARY
# Usage    : include(CPM) and include(Dependencies) in the top-level CMakeLists.txt
# ==================================================================================================

# --- spdlog: logging (DEP-002) --------------------------------------------------------------------

CPMAddPackage(
    NAME spdlog
    GITHUB_REPOSITORY gabime/spdlog
    GIT_TAG v1.17.0
    SYSTEM YES
    # SPDLOG_USE_STD_FORMAT: format with std::format instead of the bundled fmt library.
    OPTIONS "SPDLOG_USE_STD_FORMAT ON" "SPDLOG_BUILD_EXAMPLE OFF" "SPDLOG_BUILD_TESTS OFF"
            "SPDLOG_INSTALL OFF"
)
# spdlog forces C++20; build it as C++26 so that only one `std` module (BMI) exists in the build.
# Otherwise clangd may pick the C++20 `std` module and fail to load it for the C++26 sources (D-8).
set_target_properties(spdlog PROPERTIES CXX_STANDARD ${CMAKE_CXX_STANDARD})

# --- nlohmann/json: JSON parser (DEP-003) ---------------------------------------------------------
# Used only by the JSON format module gfc.io.json, never by gfc.core (ARC-008).
CPMAddPackage(
    NAME nlohmann_json
    GITHUB_REPOSITORY nlohmann/json
    GIT_TAG v3.12.0
    SYSTEM YES
    OPTIONS "JSON_BuildTests OFF" "JSON_Install OFF"
)

# --- mp-units: compile-time units (DEP-001, UNT-001) -----------------------------------------------
# mp-units is consumed via its headers in the global module fragment (like spdlog), decision D-11:
# - Its C++ module (`import mp_units;`) does not compile with GCC 16 (v2.5.0: "partial
#   specialization in unbraced export-declaration" in chrono.h), see requirements.md OP-7.
# - With CMAKE_CXX_MODULE_STD its headers would `import std;` themselves, which is ill-formed
#   inside a global module fragment, so MP_UNITS_IMPORT_STD is removed again below.
CPMAddPackage(
    NAME mp-units
    GITHUB_REPOSITORY mpusz/mp-units
    GIT_TAG v2.5.0
    SOURCE_SUBDIR src
    SYSTEM YES
    # MP_UNITS_API_CONTRACTS NONE: no extra contract library; MP_UNITS_API_STD_FORMAT: use std::format.
    OPTIONS "MP_UNITS_API_CONTRACTS NONE" "MP_UNITS_API_STD_FORMAT ON"
            "MP_UNITS_BUILD_CXX_MODULES OFF" "MP_UNITS_INSTALL OFF"
)
get_target_property(_gfc_mp_units_defs mp-units-core INTERFACE_COMPILE_DEFINITIONS)
list(REMOVE_ITEM _gfc_mp_units_defs MP_UNITS_IMPORT_STD)
set_target_properties(
    mp-units-core PROPERTIES INTERFACE_COMPILE_DEFINITIONS "${_gfc_mp_units_defs}"
)

# --- GoogleTest: test framework (DEP-009, TST-007) ------------------------------------------------
if (GFC_BUILD_TESTS)
    CPMAddPackage(
        NAME googletest
        GITHUB_REPOSITORY google/googletest
        GIT_TAG v1.18.0
        SYSTEM YES
        # gtest_force_shared_crt: use the shared C run-time (only relevant for MSVC-style toolchains).
        OPTIONS "INSTALL_GTEST OFF" "BUILD_GMOCK ON" "gtest_force_shared_crt ON"
    )
endif ()

# --- GUI: GLFW, Vulkan, Dear ImGui and fonts (GUI-001, GUI-007, DEP-004, DEP-011, DEP-012) ---------
if (GFC_BUILD_GUI)
    if (APPLE)
        # macOS has no Vulkan. MoltenVK translates it to Metal, Apple's graphics interface; its release has
        # the headers, too (DEP-012, D-32).
        CPMAddPackage(
            NAME MoltenVK
            URL https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-macos.tar
            URL_HASH SHA256=f95765a6229cb7b915990a2890ce12ebe36a730b021545d3d52ae69ce4c4024e
            DOWNLOAD_ONLY YES
        )
        set(GFC_MOLTENVK_LIBRARY
            "${MoltenVK_SOURCE_DIR}/MoltenVK/dynamic/dylib/macOS/libMoltenVK.dylib"
        )
        # Tells FindVulkan to take them and not another Vulkan on this computer.
        set(Vulkan_INCLUDE_DIR "${MoltenVK_SOURCE_DIR}/MoltenVK/include")
        set(Vulkan_LIBRARY "${GFC_MOLTENVK_LIBRARY}")
    elseif (WIN32 AND CMAKE_CROSSCOMPILING)
        # MSYS2 has the headers only next to those of another C library, which the cross compiler must not
        # find. So the build folder gets a copy of those of Vulkan alone.
        set(Vulkan_INCLUDE_DIR "${PROJECT_BINARY_DIR}/vulkan/include")
        file(COPY "$ENV{MINGW_PREFIX}/include/vulkan" "$ENV{MINGW_PREFIX}/include/vk_video"
             DESTINATION "${Vulkan_INCLUDE_DIR}"
        )
        set(Vulkan_LIBRARY "$ENV{MINGW_PREFIX}/lib/libvulkan-1.dll.a")
    endif ()
    # On other systems, Vulkan (loader and headers) comes from the system, not from CPM (DEP-012). GFC links
    # only the headers: the loader is opened at run time, so on a computer without Vulkan the program still
    # starts and says what is missing.
    find_package(Vulkan 1.3 REQUIRED)
    # VK_NO_PROTOTYPES: a direct call of a Vulkan function, which would need the loader, does not compile.
    target_compile_definitions(Vulkan::Headers INTERFACE VK_NO_PROTOTYPES)

    # GLFW builds both Linux window systems, so one binary runs on X11 and on Wayland.
    CPMAddPackage(
        NAME glfw
        GITHUB_REPOSITORY glfw/glfw
        GIT_TAG 3.5.1
        SYSTEM YES
        OPTIONS "GLFW_BUILD_EXAMPLES OFF" "GLFW_BUILD_TESTS OFF" "GLFW_BUILD_DOCS OFF"
                "GLFW_INSTALL OFF" "GLFW_BUILD_X11 ON" "GLFW_BUILD_WAYLAND ON"
    )

    # GLFW_INCLUDE_NONE: glfw3.h must not include OpenGL headers; GFC renders with Vulkan.
    target_compile_definitions(glfw INTERFACE GLFW_INCLUDE_NONE)

    # Dear ImGui has no CMake build: download it and build the core, the two backends GFC uses and the
    # std::string support of InputText (misc/cpp/imgui_stdlib).
    CPMAddPackage(
        NAME imgui
        GITHUB_REPOSITORY ocornut/imgui
        GIT_TAG v1.93.1-docking
        DOWNLOAD_ONLY YES
    )
    add_library(
        imgui STATIC
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp"
        "${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
    )
    add_library(imgui::imgui ALIAS imgui)
    # SYSTEM: ImGui's headers do not trigger GFC's strict warnings (LNG-010).
    target_include_directories(
        imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends"
                            "${imgui_SOURCE_DIR}/misc/cpp"
    )
    # IMGUI_DISABLE_OBSOLETE_FUNCTIONS: only the current API, so upgrades fail loudly, not silently.
    # IMGUI_IMPL_VULKAN_NO_PROTOTYPES: the Vulkan backend gets its functions from GFC (gfc.ui.imgui).
    target_compile_definitions(
        imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_IMPL_VULKAN_NO_PROTOTYPES
    )
    target_link_libraries(imgui PUBLIC glfw Vulkan::Headers)
    if (APPLE)
        # GCC cannot read the headers of macOS that this file includes; see cocoa_types.hpp.
        set_source_files_properties(
            "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
            PROPERTIES COMPILE_DEFINITIONS GLFW_NATIVE_INCLUDE_NONE
                       COMPILE_OPTIONS
                       "-include;${PROJECT_SOURCE_DIR}/src/gui/backend/imgui/cocoa_types.hpp"
        )
    endif ()
    # Plain C++ without modules: skip the module dependency scan, which only costs build time.
    set_target_properties(imgui PROPERTIES CXX_SCAN_FOR_MODULES OFF)

    # Fonts of the editor (SIL Open Font License), compiled into the GUI with #embed: Inter for the
    # interface, JetBrains Mono for values. Downloaded at a fixed version and checked by hash.
    CPMAddPackage(
        NAME inter_font
        URL https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip
        URL_HASH SHA256=9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e
        DOWNLOAD_ONLY YES
    )
    CPMAddPackage(
        NAME jetbrains_mono_font
        URL https://github.com/JetBrains/JetBrainsMono/releases/download/v2.304/JetBrainsMono-2.304.zip
        URL_HASH SHA256=6f6376c6ed2960ea8a963cd7387ec9d76e3f629125bc33d1fdcd7eb7012f7bbf
        DOWNLOAD_ONLY YES
    )
    set(GFC_FONT_DIRS "${inter_font_SOURCE_DIR}/extras/ttf"
                      "${jetbrains_mono_font_SOURCE_DIR}/fonts/ttf"
    )
endif ()
