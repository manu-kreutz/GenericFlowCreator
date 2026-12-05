#!/usr/bin/env bash
# Runs clang-tidy on all GFC sources (LNG-008).
#
# Standalone clang-tidy cannot build C++20 modules from a compile database, clangd can.
# Therefore the checks run through `clangd --check`, which applies the same .clang-tidy configuration.
#
# Usage: tools/clang-tidy.sh [build-dir] [files...]   (default build dir: build/gcc-debug, default files: all)
set -euo pipefail

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly BUILD_DIR="${1:-${ROOT_DIR}/build/gcc-debug}"
shift || true

if [[ ! -f "${BUILD_DIR}/compile_commands.json" ]]; then
    echo "error: ${BUILD_DIR}/compile_commands.json not found - configure and build first (cmake --workflow --preset gcc-debug)" >&2
    exit 2
fi

if [[ $# -gt 0 ]]; then
    files=("$@")
else
    mapfile -t files < <(cd "${ROOT_DIR}" && git ls-files --cached --others --exclude-standard -- 'src/*.cpp' 'src/*.cppm' 'tests/*.cpp')
fi

failed=0
for file in "${files[@]}"; do
    # Files using GCC-only language/library features (e.g. the native contracts API) cannot be parsed by clangd yet.
    if grep -q 'gfc-lint: gcc-only' "${ROOT_DIR}/${file}"; then
        echo "skipped (gcc-only): ${file}"
        continue
    fi
    # Diagnostics are reported as `E[time] [check-name] Line N: message`; tweak failures are not findings.
    findings="$(cd "${ROOT_DIR}" && clangd --check="${file}" --clang-tidy --experimental-modules-support \
        --compile-commands-dir="${BUILD_DIR}" --query-driver='/usr/local/bin/g++*' 2>&1 \
        | grep -E '^E\[[^]]*\] \[[^]]+\] Line [0-9]+' || true)"
    if [[ -n "${findings}" ]]; then
        echo "${file}:"
        sed -E 's/^E\[[^]]*\] /    /' <<<"${findings}"
        failed=1
    fi
done

if [[ ${failed} -ne 0 ]]; then
    echo "clang-tidy: findings detected" >&2
    exit 1
fi
echo "clang-tidy: ${#files[@]} files clean"
