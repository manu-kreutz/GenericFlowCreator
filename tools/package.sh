#!/usr/bin/env bash
# Packages a program of a release build into a self-contained archive for the system it runs on (DEV-010,
# DEV-013): .tar.gz on Linux, .zip on Windows (in the UCRT64 shell of MSYS2).
#
# Usage: tools/package.sh <build-dir> <cli|gui> <name> [out-dir]
#        e.g. tools/package.sh build/gcc-release cli gfc-v0.1.0-linux-x86_64
# Writes <out-dir>/<name>/ (the install tree) and the archive <out-dir>/<name>.tar.gz or .zip with its .sha256
# (out-dir defaults to dist).
# GCC 16's libstdc++ and libgcc are newer than those of common distributions, so they are compiled into
# the programs (GFC_STATIC_RUNTIME, set by the preset gcc-release). The licence texts of everything in the
# program are part of the archive (DEP-014).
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
case "${OSTYPE}" in
    msys* | cygwin*)
        readonly WINDOWS=true
        readonly OUT_DIR="$(cygpath --mixed --absolute "${4:-${ROOT_DIR}/dist}")" # programs of Windows get the path, too
        readonly ARCHIVE="${NAME}.zip"
        readonly PROGRAM_SUFFIX=".exe"
        ;;
    *)
        readonly WINDOWS=false
        readonly OUT_DIR="$(realpath -m "${4:-${ROOT_DIR}/dist}")"
        readonly ARCHIVE="${NAME}.tar.gz"
        readonly PROGRAM_SUFFIX=""
        ;;
esac
readonly PREFIX="${OUT_DIR}/${NAME}"
readonly EXAMPLES="${PREFIX}/share/gfc/examples"

case "${COMPONENT}" in
    cli) readonly PROGRAM="${PREFIX}/bin/gfc-cli${PROGRAM_SUFFIX}" ;;
    gui) readonly PROGRAM="${PREFIX}/bin/GenericFlowCreator${PROGRAM_SUFFIX}" ;;
    *) usage ;;
esac

rm -rf "${PREFIX}" "${OUT_DIR}/${ARCHIVE}" "${OUT_DIR}/${ARCHIVE}.sha256"
cmake --install "${BUILD_DIR}" --prefix "${PREFIX}" --component "${COMPONENT}"

mkdir -p "${PREFIX}/share/gfc" "${PREFIX}/share/doc/gfc"
cp -r "${ROOT_DIR}/examples" "${ROOT_DIR}/schemas" "${PREFIX}/share/gfc/"
cp "${ROOT_DIR}/LICENSE" "${ROOT_DIR}/THIRD_PARTY_LICENSES.md" "${ROOT_DIR}/README.md" "${PREFIX}/share/doc/gfc/"
if [[ "${WINDOWS}" == true ]]; then
    # The start-up code and the thread library of mingw-w64 are compiled into the programs.
    for part in crt winpthreads; do
        cat "${MINGW_PREFIX}/share/licenses/${part}/"* > "${PREFIX}/share/doc/gfc/licenses/mingw-w64-${part}.txt"
    done
fi
python3 -I "${ROOT_DIR}/tools/check_licenses.py" --package "${PREFIX}" --used-in "${COMPONENT^^}"

# Lists the libraries that the program needs and that belong to the compiler, not to the system.
compiler_libraries() {
    if [[ "${WINDOWS}" == true ]]; then
        # Every library that MSYS2 brings along would be missing on another computer.
        local library
        while read -r library; do
            if [[ -e "${MINGW_PREFIX}/bin/${library}" ]]; then
                echo "${library}"
            fi
        done < <(objdump -p "${PROGRAM}" | sed -n 's/^\s*DLL Name: \(.*\)$/\1/p')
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
    if [[ "${WINDOWS}" == true ]]; then
        environment+=(SYSTEMROOT="${SYSTEMROOT}" PATH="$(cygpath --sysdir)")
    fi
    env -i "${environment[@]}" "${PROGRAM}" --version
    env -i "${environment[@]}" "${PROGRAM}" validate "${EXAMPLES}"
elif [[ "${WINDOWS}" == true ]]; then
    "${ROOT_DIR}/tools/smoke_test_gui_windows.sh" "${PROGRAM}" "${EXAMPLES}"
else
    "${ROOT_DIR}/tools/smoke_test_gui.sh" "${PROGRAM}" "${EXAMPLES}"
fi

cd "${OUT_DIR}"
if [[ "${WINDOWS}" == true ]]; then
    cmake -E tar cf "${ARCHIVE}" --format=zip "${NAME}"
else
    tar -czf "${ARCHIVE}" "${NAME}"
fi
sha256sum "${ARCHIVE}" > "${ARCHIVE}.sha256"
echo "packaged ${OUT_DIR}/${ARCHIVE}"
