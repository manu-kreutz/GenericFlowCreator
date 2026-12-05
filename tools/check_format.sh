#!/usr/bin/env bash
# Checks that all sources are formatted (LNG-008): C++ with clang-format (.clang-format), CMake files
# with cmake-format (.cmake-format).
#
# Usage: tools/check_format.sh          report unformatted files, exit code 1 if there are any
#        tools/check_format.sh --fix    format all files in place
set -euo pipefail

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly FIX="${1:-}"

cd "${ROOT_DIR}"
mapfile -t cpp_files < <(find src tests -type f \( -name '*.cpp' -o -name '*.cppm' -o -name '*.hpp' \) | sort)
mapfile -t cmake_files < <({ echo CMakeLists.txt; find cmake src tests -type f \( -name 'CMakeLists.txt' -o -name '*.cmake' \); } | sort)

if [[ "${FIX}" == "--fix" ]]; then
    clang-format -i "${cpp_files[@]}"
    cmake-format -i "${cmake_files[@]}"
    echo "check_format: formatted ${#cpp_files[@]} C++ and ${#cmake_files[@]} CMake file(s)"
    exit 0
fi

unformatted=0
for file in "${cpp_files[@]}"; do
    if ! clang-format --dry-run --Werror "${file}" >/dev/null 2>&1; then
        echo "not formatted (clang-format): ${file}"
        unformatted=$((unformatted + 1))
    fi
done
for file in "${cmake_files[@]}"; do
    if ! cmake-format --check "${file}" >/dev/null 2>&1; then
        echo "not formatted (cmake-format): ${file}"
        unformatted=$((unformatted + 1))
    fi
done

if [[ ${unformatted} -ne 0 ]]; then
    echo "check_format: ${unformatted} file(s) not formatted - run tools/check_format.sh --fix" >&2
    exit 1
fi
echo "check_format: ${#cpp_files[@]} C++ and ${#cmake_files[@]} CMake file(s) formatted"
