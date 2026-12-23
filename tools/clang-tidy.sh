#!/usr/bin/env bash
# Runs clang-tidy on all GFC sources (LNG-008).
#
# Standalone clang-tidy cannot build C++20 modules from a compile database, clangd can.
# Therefore the checks run through `clangd --check`, which applies the same .clang-tidy configuration.
#
# Usage: tools/clang-tidy.sh [build-dir] [files...]   (default build dir: build/gcc-debug, default files: all)
# Environment: GFC_TIDY_JOBS = files checked at the same time (default: one per CPU),
#              GFC_TIDY_TIMEOUT = seconds after which the check of one file is stopped (default: 300).
set -euo pipefail

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly BUILD_DIR="${1:-${ROOT_DIR}/build/gcc-debug}"
shift || true
# A check takes seconds; clangd can also hang forever on an outdated module cache.
readonly FILE_TIMEOUT="${GFC_TIDY_TIMEOUT:-300}"
readonly TIMED_OUT=124 # the exit status of `timeout`

if [[ ! -f "${BUILD_DIR}/compile_commands.json" ]]; then
    echo "error: ${BUILD_DIR}/compile_commands.json not found - configure and build first (cmake --workflow --preset gcc-debug)" >&2
    exit 2
fi

if [[ $# -gt 0 ]]; then
    files=("$@")
else
    mapfile -t files < <(cd "${ROOT_DIR}" && git ls-files --cached --others --exclude-standard -- 'src/*.cpp' 'src/*.cppm' 'tests/*.cpp')
fi

# A crashing clangd would otherwise leave a core dump of ~100 MB per file in the working directory.
ulimit -c 0

# Checks one file and prints its findings, if any, under the file name.
# Arguments: $1 the file, relative to the repository root.
# Exit status: 0 if the file is clean or skipped, 1 on findings, 2 if clangd crashed or hung (nothing was checked then).
check_file() {
    local -r file="$1"
    # Files deleted in the working tree are still listed by `git ls-files --cached`.
    if [[ ! -f "${ROOT_DIR}/${file}" ]]; then
        return 0
    fi
    # Files using GCC-only language/library features (e.g. the native contracts API) cannot be parsed by clangd yet.
    if grep -q 'gfc-lint: gcc-only' "${ROOT_DIR}/${file}"; then
        echo "skipped (gcc-only): ${file}"
        return 0
    fi
    # clangd exits with 3 whether or not there are findings; >= 128 means it was killed by a signal (crash).
    # A crashed run has checked nothing, so it must fail instead of looking clean.
    local status=0
    local output
    # --check-locations=false skips hover and code actions at every token: they are no clang-tidy checks, but take
    # minutes per file, and never finish on a file that #embeds a font (every embedded byte is a token).
    output="$(cd "${ROOT_DIR}" && timeout --kill-after=10 "${FILE_TIMEOUT}" \
        clangd --check="${file}" --check-locations=false --clang-tidy \
        --experimental-modules-support --compile-commands-dir="${BUILD_DIR}" --query-driver='/usr/local/bin/g++*' 2>&1)" \
        || status=$?
    if (( status == TIMED_OUT )); then
        echo "${file}: clangd did not finish within ${FILE_TIMEOUT} s - the file was NOT checked"
        return 2
    fi
    if (( status >= 128 )); then
        echo "${file}: clangd crashed (signal $((status - 128))) - the file was NOT checked"
        grep -E -A2 '^[0-9]+\.\s+(ASTMatcher|Program arguments)' <<<"${output}" | sed 's/^/    /' || true
        return 2
    fi
    # Diagnostics are reported as `E[time] [check-name] Line N: message`; tweak failures are not findings.
    local findings
    findings="$(grep -E '^E\[[^]]*\] \[[^]]+\] Line [0-9]+' <<<"${output}" || true)"
    if [[ -n "${findings}" ]]; then
        echo "${file}:"
        sed -E 's/^E\[[^]]*\] /    /' <<<"${findings}"
        return 1
    fi
    return 0
}

# Checks files in parallel, one clangd per core (GFC_TIDY_JOBS overrides it), and prints the reports in the order
# of the files. Files whose check crashed or hung are not reported but listed in "${REPORT_DIR}/crashed", one per line.
# Arguments: the files, relative to the repository root.
# Exit status: 0 if no file has findings, 1 otherwise.
check_files() {
    local -r jobs="${GFC_TIDY_JOBS:-$(nproc)}"
    local -a list=("$@")
    local index
    rm -f "${REPORT_DIR}"/*.out "${REPORT_DIR}"/*.status
    : > "${REPORT_DIR}/crashed"
    for index in "${!list[@]}"; do
        while (( $(jobs -rp | wc -l) >= jobs )); do
            wait -n || true
        done
        {
            local status=0
            check_file "${list[index]}" > "${REPORT_DIR}/${index}.out" 2>&1 || status=$?
            echo "${status}" > "${REPORT_DIR}/${index}.status"
        } &
    done
    wait
    local findings=0
    for index in "${!list[@]}"; do
        local status
        status="$(< "${REPORT_DIR}/${index}.status")"
        if (( status == 2 )); then
            echo "${list[index]}" >> "${REPORT_DIR}/crashed"
            continue
        fi
        cat "${REPORT_DIR}/${index}.out"
        if (( status != 0 )); then
            findings=1
        fi
    done
    return "${findings}"
}

REPORT_DIR="$(mktemp -d)"
readonly REPORT_DIR
trap 'rm -rf "${REPORT_DIR}"' EXIT

failed=0
check_files "${files[@]}" || failed=1

# clangd keys its cached module files by the module's own source only: after a partition changes, the primary
# module file is reused although it was built from the old partition, and clangd crashes or hangs while merging the two.
# Such files are checked once more with a rebuilt cache; a second crash fails the run, since nothing was checked.
mapfile -t crashed < "${REPORT_DIR}/crashed"
if [[ ${#crashed[@]} -gt 0 ]]; then
    echo "clangd crashed or hung on ${#crashed[@]} file(s); rebuilding its module cache and checking them again"
    rm -rf "${BUILD_DIR}/.cache/clangd/modules"
    check_files "${crashed[@]}" || failed=1
    mapfile -t crashed < "${REPORT_DIR}/crashed"
    for file in "${crashed[@]}"; do
        echo "${file}: clangd crashed or hung again - the file was NOT checked"
        failed=1
    done
fi

if [[ ${failed} -ne 0 ]]; then
    echo "clang-tidy: findings detected" >&2
    exit 1
fi
echo "clang-tidy: ${#files[@]} files clean"
