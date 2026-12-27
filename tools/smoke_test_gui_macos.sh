#!/usr/bin/env bash
# Smoke test of the node editor on macOS (DEV-010): starts it with an empty environment, opens the given files,
# waits until some frames are drawn and expects a clean end. It also checks that the program says what is missing
# without its Vulkan library. tools/smoke_test_gui.sh does the same on Linux.
#
# Usage: tools/smoke_test_gui_macos.sh <program> <path>...   e.g. dist/<name>/bin/GenericFlowCreator examples
# The program must be packaged (tools/package.sh), with the folder lib next to its folder.
set -euo pipefail

if [[ $# -lt 2 ]]; then
    echo "usage: $0 <program> <path>..." >&2
    exit 2
fi

readonly PROGRAM="$1"
shift
readonly FRAMES=10     # more than the renderer has swapchain images, so each of them is used
readonly TIME_LIMIT=60 # seconds; a Mac needs less than 5

readonly WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

# Runs a program with nothing but a home folder, so it finds no library of Homebrew through a variable; ends it
# after the time limit (macOS has no program `timeout`). $1: the program, $2...: its arguments
run() {
    env -i HOME="${WORK_DIR}" "$@" &
    local process=$! status=0
    (sleep "${TIME_LIMIT}" && kill "${process}") > /dev/null 2>&1 &
    local watchdog=$!
    wait "${process}" || status=$?
    pkill -P "${watchdog}" > /dev/null 2>&1 || true # the `sleep` in it
    kill "${watchdog}" 2> /dev/null || true
    wait "${watchdog}" 2> /dev/null || true
    return "${status}"
}

run "${PROGRAM}" --version
run "${PROGRAM}" --help > /dev/null

# Without the folder lib, there is no Vulkan.
mkdir "${WORK_DIR}/bin"
cp "${PROGRAM}" "${WORK_DIR}/bin/"
status=0
run "${WORK_DIR}/bin/$(basename "${PROGRAM}")" --quit-after-frames "${FRAMES}" 2> "${WORK_DIR}/error.txt" || status=$?
if [[ "${status}" -ne 1 ]] || ! grep -q "Vulkan was not found" "${WORK_DIR}/error.txt"; then
    echo "error: expected exit code 1 and 'Vulkan was not found', got exit code ${status} and:" >&2
    cat "${WORK_DIR}/error.txt" >&2
    exit 1
fi

rm -rf "${WORK_DIR}/.local"
status=0
run "${PROGRAM}" --quit-after-frames "${FRAMES}" "$@" || status=$?
cat "${WORK_DIR}"/.local/state/*/log/*.log
if [[ "${status}" -ne 0 ]]; then
    echo "error: the smoke test ended with exit code ${status}" >&2
    exit 1
fi
echo "smoke test passed: ${PROGRAM}"
