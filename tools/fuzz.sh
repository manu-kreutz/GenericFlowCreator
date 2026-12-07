#!/usr/bin/env bash
# Runs every AFL++ fuzz target of a gcc-fuzz build for a bounded time (TST-004).
#
# Usage: tools/fuzz.sh [build-dir] [seconds-per-target] [parallel-jobs]   (defaults: build/gcc-fuzz, 60, number of CPUs)
# Each target fuzzes with the dictionaries listed in <build-dir>/fuzz_targets.txt (tests/fuzz/dictionaries).
# Targets run in parallel, one AFL++ instance (one CPU) per target, at most parallel-jobs at a time.
# Findings are written to <build-dir>/fuzz-findings/<target>/; the script fails if any crash or hang was found.
set -euo pipefail

readonly ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly BUILD_DIR="${1:-${ROOT_DIR}/build/gcc-fuzz}"
readonly SECONDS_PER_TARGET="${2:-60}"
readonly JOBS="${3:-$(nproc)}"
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

# Fuzzes one target and writes its summary line to <findings>.result.
# Arguments: $1 the fuzz executable, $2 its seed corpus folder, $3 its dictionaries (comma separated,
#            may be empty). Exit status: 0 if nothing was found, 1 on a crash, hang or afl-fuzz failure.
fuzz_target() {
    local executable="$1" corpus="$2" dictionaries="$3"
    local name findings crashes hangs execs dictionary
    local extras=() dictionary_list=()
    # Dictionaries (comma separated): right and wrong tokens AFL++ inserts as a whole (-x, at most 4).
    IFS=',' read -r -a dictionary_list <<<"${dictionaries}"
    for dictionary in "${dictionary_list[@]}"; do
        extras+=(-x "${dictionary}")
    done
    name="$(basename "${executable}")"
    findings="${BUILD_DIR}/fuzz-findings/${name}"
    rm -rf "${findings}" "${findings}.result"
    if ! afl-fuzz -V "${SECONDS_PER_TARGET}" "${extras[@]}" -i "${corpus}" -o "${findings}" -- "${executable}" >"${findings}.log" 2>&1; then
        echo "${name}: afl-fuzz failed, see ${findings}.log" >"${findings}.result"
        return 1
    fi
    crashes="$(find "${findings}" -path '*/crashes/id:*' | wc -l)"
    hangs="$(find "${findings}" -path '*/hangs/id:*' | wc -l)"
    execs="$(awk -F': *' '/^execs_done/ {print $2}' "${findings}"/default/fuzzer_stats 2>/dev/null || echo '?')"
    echo "${name}: executions: ${execs}, crashes: ${crashes}, hangs: ${hangs}" >"${findings}.result"
    [[ "${crashes}" -eq 0 && "${hangs}" -eq 0 ]]
}

mapfile -t targets < <(grep -v '^$' "${TARGETS_FILE}")
echo "=== fuzzing ${#targets[@]} targets for ${SECONDS_PER_TARGET} s each, ${JOBS} in parallel"

failed=0
running=0
for line in "${targets[@]}"; do
    if (( running >= JOBS )); then
        wait -n || failed=1
        running=$((running - 1))
    fi
    IFS='|' read -r executable corpus dictionaries <<<"${line}"
    fuzz_target "${executable}" "${corpus}" "${dictionaries}" &
    running=$((running + 1))
done
while (( running > 0 )); do
    wait -n || failed=1
    running=$((running - 1))
done

for line in "${targets[@]}"; do
    cat "${BUILD_DIR}/fuzz-findings/$(basename "${line%%|*}").result"
done
exit "${failed}"
