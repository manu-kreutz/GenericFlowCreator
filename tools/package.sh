#!/usr/bin/env bash
# Packages a program of a release build into a self-contained archive for the system it runs on (DEV-010,
# DEV-013): .tar.gz on Linux and macOS, .zip on Windows (in a shell of MSYS2: UCRT64, or
# CLANGARM64 for ARM64).
#
# Usage: tools/package.sh <build-dir> <cli|gui> <name> [out-dir]
#        e.g. tools/package.sh build/gcc-release cli gfc-v0.1.0-linux-x86_64
# Writes <out-dir>/<name>/ (the install tree) and the archive <out-dir>/<name>.tar.gz or .zip with its .sha256
# (out-dir defaults to dist).
# GCC 16's libstdc++ and libgcc are newer than those of common distributions, so they are compiled into
# the programs (GFC_STATIC_RUNTIME, set by the release presets). The licence texts of everything in the program
# are part of the archive (DEP-014). macOS brings bash 3.2 along, so the script uses nothing newer.
set -euo pipefail

# Prints how to call the script and ends it.
usage() {
    echo "usage: $0 <build-dir> <cli|gui> <name> [out-dir]" >&2
    exit 2
}

[[ $# -ge 3 ]] || usage

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly BUILD_DIR="$1"
readonly COMPONENT="$2"
readonly NAME="$3"
mkdir -p "${4:-${ROOT_DIR}/dist}"
case "${OSTYPE}" in
    msys* | cygwin*)
        readonly SYSTEM=windows
        readonly OUT_DIR="$(cygpath --mixed --absolute "${4:-${ROOT_DIR}/dist}")" # programs of Windows get the path, too
        readonly ARCHIVE="${NAME}.zip"
        readonly PROGRAM_SUFFIX=".exe"
        ;;
    *)
        readonly SYSTEM="$([[ "${OSTYPE}" == darwin* ]] && echo macos || echo linux)"
        readonly OUT_DIR="$(cd "${4:-${ROOT_DIR}/dist}" && pwd)"
        readonly ARCHIVE="${NAME}.tar.gz"
        readonly PROGRAM_SUFFIX=""
        ;;
esac
readonly PREFIX="${OUT_DIR}/${NAME}"
readonly EXAMPLES="${PREFIX}/share/gfc/examples"

case "${COMPONENT}" in
    cli)
        readonly USED_IN=CLI
        readonly PROGRAM="${PREFIX}/bin/gfc-cli${PROGRAM_SUFFIX}"
        ;;
    gui)
        readonly USED_IN=GUI
        readonly PROGRAM="${PREFIX}/bin/GenericFlowCreator${PROGRAM_SUFFIX}"
        ;;
    *) usage ;;
esac

rm -rf "${PREFIX}" "${OUT_DIR}/${ARCHIVE}" "${OUT_DIR}/${ARCHIVE}.sha256"
install_prefix="${PREFIX}"
if [[ "${SYSTEM}" == windows ]]; then
    # The CMake of the shell CLANGARM64 knows only paths like /d/gfc; for that of UCRT64, MSYS2 translates them.
    install_prefix="$(cygpath --unix "${PREFIX}")"
fi
cmake --install "${BUILD_DIR}" --prefix "${install_prefix}" --component "${COMPONENT}"

mkdir -p "${PREFIX}/share/gfc" "${PREFIX}/share/doc/gfc"
cp -r "${ROOT_DIR}/examples" "${ROOT_DIR}/schemas" "${PREFIX}/share/gfc/"
cp "${ROOT_DIR}/LICENSE" "${ROOT_DIR}/THIRD_PARTY_LICENSES.md" "${ROOT_DIR}/README.md" "${PREFIX}/share/doc/gfc/"
if [[ "${SYSTEM}" == windows ]]; then
    # The start-up code and the thread library of mingw-w64 are compiled into the programs.
    for part in crt winpthreads; do
        cat "${MINGW_PREFIX}/share/licenses/${part}/"* > "${PREFIX}/share/doc/gfc/licenses/mingw-w64-${part}.txt"
    done
fi
python3 -I "${ROOT_DIR}/tools/check_licenses.py" --package "${PREFIX}" --used-in "${USED_IN}"

if [[ "${SYSTEM}" == windows ]]; then
    # The one that belongs to the compiler: that of x86_64 cannot read programs for ARM64.
    readonly OBJDUMP="$(sed -n 's/^CMAKE_OBJDUMP:FILEPATH=//p' "${BUILD_DIR}/CMakeCache.txt")"
fi

# Lists the libraries that the program needs and that belong to the compiler, not to the system.
compiler_libraries() {
    if [[ "${SYSTEM}" == windows ]]; then
        # Everything that is not in the folder of Windows would be missing on another computer. The names
        # api-ms-win-* stand for parts of Windows and have no file there.
        local library
        while read -r library; do
            if [[ "${library}" != api-ms-win-* && ! -e "$(cygpath --sysdir)/${library}" ]]; then
                echo "${library}"
            fi
        done < <("${OBJDUMP}" -p "${PROGRAM}" | sed -n 's/^\s*DLL Name: \(.*\)$/\1/p')
    elif [[ "${SYSTEM}" == macos ]]; then
        # Everything outside of these folders comes from Homebrew. The first line names the program itself.
        otool -L "${PROGRAM}" | tail -n +2 | grep -vE "^\s+(/usr/lib|/System/Library)/" || true
    else
        ldd "${PROGRAM}" | grep -E "libstdc\+\+|libgcc_s" || true
    fi
}

readonly LIBRARIES="$(compiler_libraries)"
if [[ -n "${LIBRARIES}" ]]; then
    echo "error: ${PROGRAM} needs the runtime of the compiler (built without GFC_STATIC_RUNTIME?):" >&2
    echo "${LIBRARIES}" >&2
    exit 1
fi

# Smoke test with an empty environment; Windows needs its own folder in it.
if [[ "${COMPONENT}" == "cli" ]]; then
    environment=(GFC_LOG_PATH="${OUT_DIR}/log/")
    if [[ "${SYSTEM}" == windows ]]; then
        environment+=(SYSTEMROOT="${SYSTEMROOT}" PATH="$(cygpath --sysdir)")
    fi
    env -i "${environment[@]}" "${PROGRAM}" --version
    env -i "${environment[@]}" "${PROGRAM}" validate "${EXAMPLES}"
else
    case "${SYSTEM}" in
        linux) readonly SMOKE_TEST=smoke_test_gui.sh ;;
        *) readonly SMOKE_TEST="smoke_test_gui_${SYSTEM}.sh" ;;
    esac
    "${ROOT_DIR}/tools/${SMOKE_TEST}" "${PROGRAM}" "${EXAMPLES}"
fi

cd "${OUT_DIR}"
if [[ "${SYSTEM}" == windows ]]; then
    cmake -E tar cf "${ARCHIVE}" --format=zip "${NAME}"
else
    # COPYFILE_DISABLE: without it, tar on macOS adds a file "._<name>" for files with extra attributes.
    COPYFILE_DISABLE=1 tar -czf "${ARCHIVE}" "${NAME}"
fi
cmake -E sha256sum "${ARCHIVE}" > "${ARCHIVE}.sha256" # the program sha256sum is not on every system
echo "packaged ${OUT_DIR}/${ARCHIVE}"
