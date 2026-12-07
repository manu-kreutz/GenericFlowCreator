#!/usr/bin/env bash
# Packages a release build into a self-contained Linux archive (DEV-010, DEV-013).
#
# Usage: tools/package.sh <build-dir> <name> [out-dir]   e.g. tools/package.sh build/gcc-release gfc-v0.1.0-linux-x86_64
# Writes <out-dir>/<name>/ (the install tree) and <out-dir>/<name>.tar.gz with its .sha256 (out-dir defaults to dist).
# GCC 16's libstdc++ and libgcc_s are newer than those of common distributions, so both are shipped
# in lib/; gfc-cli finds them through its RUNPATH $ORIGIN/../lib (src/cli/CMakeLists.txt).
set -euo pipefail

if [[ $# -lt 2 ]]; then
    echo "usage: $0 <build-dir> <name> [out-dir]" >&2
    exit 2
fi

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly BUILD_DIR="$1"
readonly NAME="$2"
# Absolute, because ldd prints absolute paths and the RUNPATH check below compares against them.
readonly OUT_DIR="$(realpath -m "${3:-${ROOT_DIR}/dist}")"
readonly PREFIX="${OUT_DIR}/${NAME}"

rm -rf "${PREFIX}" "${PREFIX}.tar.gz" "${PREFIX}.tar.gz.sha256"
cmake --install "${BUILD_DIR}" --prefix "${PREFIX}" --component cli

# Runtime libraries of the compiler that built gfc-cli (-L: copy the files, not the symlinks).
mkdir -p "${PREFIX}/lib"
for lib in libstdc++.so.6 libgcc_s.so.1; do
    cp -L "$(g++ -print-file-name="${lib}")" "${PREFIX}/lib/${lib}"
done

mkdir -p "${PREFIX}/share/gfc" "${PREFIX}/share/doc/gfc"
cp -r "${ROOT_DIR}/examples" "${PREFIX}/share/gfc/examples"
cp "${ROOT_DIR}/LICENSE" "${ROOT_DIR}/README.md" "${PREFIX}/share/doc/gfc/"

# Smoke test with an empty environment: the binary must find the shipped libraries on its own.
readonly CLI="${PREFIX}/bin/gfc-cli"
if ! ldd "${CLI}" | grep "libstdc++.so.6" | grep -qF "=> ${PREFIX}/"; then
    echo "error: ${CLI} does not load the shipped libstdc++ (RUNPATH missing?)" >&2
    ldd "${CLI}" >&2
    exit 1
fi
env -i GFC_LOG_PATH="${OUT_DIR}/log/" "${CLI}" --version
env -i GFC_LOG_PATH="${OUT_DIR}/log/" "${CLI}" validate "${PREFIX}/share/gfc/examples"

tar -C "${OUT_DIR}" -czf "${PREFIX}.tar.gz" "${NAME}"
(cd "${OUT_DIR}" && sha256sum "${NAME}.tar.gz" > "${NAME}.tar.gz.sha256")
echo "packaged ${PREFIX}.tar.gz"
