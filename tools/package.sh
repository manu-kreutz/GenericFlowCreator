#!/usr/bin/env bash
# Packages a program of a release build into a self-contained Linux archive (DEV-010, DEV-013).
#
# Usage: tools/package.sh <build-dir> <cli|gui> <name> [out-dir]
#        e.g. tools/package.sh build/gcc-release cli gfc-v0.1.0-linux-x86_64
# Writes <out-dir>/<name>/ (the install tree) and <out-dir>/<name>.tar.gz with its .sha256 (out-dir defaults to dist).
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
readonly OUT_DIR="$(realpath -m "${4:-${ROOT_DIR}/dist}")"
readonly PREFIX="${OUT_DIR}/${NAME}"
readonly EXAMPLES="${PREFIX}/share/gfc/examples"

case "${COMPONENT}" in
    cli) readonly PROGRAM="${PREFIX}/bin/gfc-cli" ;;
    gui) readonly PROGRAM="${PREFIX}/bin/GenericFlowCreator" ;;
    *) usage ;;
esac

rm -rf "${PREFIX}" "${PREFIX}.tar.gz" "${PREFIX}.tar.gz.sha256"
cmake --install "${BUILD_DIR}" --prefix "${PREFIX}" --component "${COMPONENT}"

mkdir -p "${PREFIX}/share/gfc" "${PREFIX}/share/doc/gfc"
cp -r "${ROOT_DIR}/examples" "${ROOT_DIR}/schemas" "${PREFIX}/share/gfc/"
cp "${ROOT_DIR}/LICENSE" "${ROOT_DIR}/THIRD_PARTY_LICENSES.md" "${ROOT_DIR}/README.md" "${PREFIX}/share/doc/gfc/"
python3 -I "${ROOT_DIR}/tools/check_licenses.py" --package "${PREFIX}" --used-in "${COMPONENT^^}"

# The program must not need the runtime of the compiler.
readonly LIBRARIES="$(ldd "${PROGRAM}")"
if grep -qE "libstdc\+\+|libgcc_s" <<< "${LIBRARIES}"; then
    echo "error: ${PROGRAM} needs the runtime of the compiler (built without GFC_STATIC_RUNTIME?)" >&2
    echo "${LIBRARIES}" >&2
    exit 1
fi

# Smoke test with an empty environment.
if [[ "${COMPONENT}" == "cli" ]]; then
    env -i GFC_LOG_PATH="${OUT_DIR}/log/" "${PROGRAM}" --version
    env -i GFC_LOG_PATH="${OUT_DIR}/log/" "${PROGRAM}" validate "${EXAMPLES}"
else
    "${ROOT_DIR}/tools/smoke_test_gui.sh" "${PROGRAM}" "${EXAMPLES}"
fi

tar -C "${OUT_DIR}" -czf "${PREFIX}.tar.gz" "${NAME}"
(cd "${OUT_DIR}" && sha256sum "${NAME}.tar.gz" > "${NAME}.tar.gz.sha256")
echo "packaged ${PREFIX}.tar.gz"
