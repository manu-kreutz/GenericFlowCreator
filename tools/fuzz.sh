#!/usr/bin/env bash
# Runs every AFL++ fuzz target of a gcc-fuzz build for a bounded time (TST-004).
#
# Usage: tools/fuzz.sh [build-dir] [seconds-per-target]   (defaults: build/gcc-fuzz, 60)
# Findings are written to <build-dir>/fuzz-findings/<target>/; the script fails if any crash or hang was found.
set -euo pipefail

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly BUILD_DIR="${1:-${ROOT_DIR}/build/gcc-fuzz}"
readonly SECONDS_PER_TARGET="${2:-60}"
readonly TARGETS_FILE="${BUILD_DIR}/fuzz_targets.txt"

if [[ ! -f "${TARGETS_FILE}" ]]; then
    echo "error: ${TARGETS_FILE} not found - build the fuzz targets first (cmake --workflow --preset gcc-fuzz)" >&2
    exit 2
fi

# Container friendly AFL++ settings (no CPU frequency scaling or core_pattern control in containers).
export AFL_SKIP_CPUFREQ=1
export AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1
export AFL_NO_UI=1
export AFL_NO_AFFINITY=1
export GFC_LOG_PATH="${BUILD_DIR}/fuzz-log/"

mkdir -p "${BUILD_DIR}/fuzz-findings"
failed=0
while IFS='|' read -r executable corpus; do
    [[ -z "${executable}" ]] && continue
    name="$(basename "${executable}")"
    findings="${BUILD_DIR}/fuzz-findings/${name}"
    rm -rf "${findings}"
    echo "=== ${name}: fuzzing for ${SECONDS_PER_TARGET} s"
    afl-fuzz -V "${SECONDS_PER_TARGET}" -i "${corpus}" -o "${findings}" -- "${executable}" >"${findings}.log" 2>&1 || {
        echo "afl-fuzz failed for ${name}, see ${findings}.log" >&2
        failed=1
        continue
    }
    crashes="$(find "${findings}" -path '*/crashes/id:*' | wc -l)"
    hangs="$(find "${findings}" -path '*/hangs/id:*' | wc -l)"
    execs="$(awk -F': *' '/^execs_done/ {print $2}' "${findings}"/default/fuzzer_stats 2>/dev/null || echo '?')"
    echo "    executions: ${execs}, crashes: ${crashes}, hangs: ${hangs}"
    if [[ "${crashes}" -ne 0 || "${hangs}" -ne 0 ]]; then
        failed=1
    fi
done <"${TARGETS_FILE}"

exit "${failed}"
