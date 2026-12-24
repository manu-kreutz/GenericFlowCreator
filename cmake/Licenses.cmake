# ==================================================================================================
# Licenses.cmake - installs the licence texts of third-party code (DEP-014)
# ==================================================================================================
# Purpose  : Puts the original licence text of every library that is compiled into a program next to
#            that program. The texts come from the sources CPM downloaded, so they always belong to the
#            version that was built.
# Inputs   : <package>_SOURCE_DIR  set by CPMAddPackage() in Dependencies.cmake
# Provides : function gfc_install_licenses(<component> <package>...)
# Usage    : include(Licenses) after include(Dependencies), then e.g.
#            gfc_install_licenses(cli spdlog nlohmann_json mp-units)
# Notes    : tools/check_licenses.py --package checks an installed program against
#            THIRD_PARTY_LICENSES.md, so a package that is missing in the call is found.
# ==================================================================================================

# Installs the licence text of each package as share/doc/gfc/licenses/<package>.txt.
function (gfc_install_licenses component)
    foreach (package IN LISTS ARGN)
        # The names projects use for the file. GLOB, because it returns only the ones that exist.
        file(
            GLOB
            license_files
            "${${package}_SOURCE_DIR}/LICENSE"
            "${${package}_SOURCE_DIR}/LICENSE.md"
            "${${package}_SOURCE_DIR}/LICENSE.txt"
            "${${package}_SOURCE_DIR}/LICENSE.MIT"
            "${${package}_SOURCE_DIR}/OFL.txt"
        )
        list(LENGTH license_files count)
        if (NOT count EQUAL 1)
            message(FATAL_ERROR "${package}: expected one licence file, found: '${license_files}'")
        endif ()
        install(
            FILES "${license_files}"
            DESTINATION share/doc/gfc/licenses
            RENAME "${package}.txt"
            COMPONENT ${component}
        )
    endforeach ()
endfunction ()
