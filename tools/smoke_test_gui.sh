#!/usr/bin/env bash
# Smoke test of the node editor (DEV-010): starts it on a virtual display with Mesa's software driver and an
# empty environment, opens the given files, waits until some frames are drawn and expects a clean end. It
# also checks that the program says what is missing on a computer without a display or a graphics driver.
#
# Usage: tools/smoke_test_gui.sh <program> <path>...   e.g. build/gcc-debug/src/gui/app/GenericFlowCreator examples
# Needs Xvfb (package xvfb) and lavapipe (package mesa-vulkan-drivers); both are in the dev container.
set -euo pipefail

if [[ $# -lt 2 ]]; then
    echo "usage: $0 <program> <path>..." >&2
    exit 2
fi

readonly PROGRAM="$1"
shift
readonly FRAMES=10     # more than the renderer has swapchain images, so each of them is used
readonly TIME_LIMIT=60 # seconds; the software driver needs less than 5

if ! command -v Xvfb > /dev/null; then
    echo "error: Xvfb not found: install the package xvfb, or rebuild the dev container" >&2
    exit 1
fi
readonly DRIVER="$(find /usr/share/vulkan/icd.d -name 'lvp_icd*.json' -print -quit)"
if [[ -z "${DRIVER}" ]]; then
    echo "error: no software driver for Vulkan (lavapipe): install the package mesa-vulkan-drivers" >&2
    exit 1
fi

readonly WORK_DIR="$(mktemp -d)"
xvfb_process=""
# Ends the virtual display and deletes the temporary folder.
clean_up() {
    if [[ -n "${xvfb_process}" ]]; then
        kill "${xvfb_process}" 2> /dev/null || true
        wait "${xvfb_process}" 2> /dev/null || true
    fi
    rm -rf "${WORK_DIR}"
}
trap clean_up EXIT

# Runs the program with only the given variables; settings and the log go to the temporary folder.
# $1... variables as <name>=<value>, then "--", then the arguments of the program
run() {
    local variables=()
    while [[ "$1" != "--" ]]; do
        variables+=("$1")
        shift
    done
    shift
    env -i HOME="${WORK_DIR}" "${variables[@]}" timeout "${TIME_LIMIT}" "${PROGRAM}" "$@"
}

# Expects that the program cannot start and names the reason.
# $1 text that the message contains; $2... variables as <name>=<value>
expect_error() {
    local expected="$1" output status=0
    shift
    output="$(run "$@" -- --quit-after-frames "${FRAMES}" 2>&1)" || status=$?
    if [[ "${status}" -ne 1 || "${output}" != *"${expected}"* ]]; then
        echo "error: expected exit code 1 and '${expected}', got exit code ${status} and '${output}'" >&2
        exit 1
    fi
}

# Without a display.
run NONE= -- --version
run NONE= -- --help > /dev/null
expect_error "no display found" VK_DRIVER_FILES="${DRIVER}"

# With -displayfd, Xvfb chooses a free display and writes its number when it is ready.
Xvfb -displayfd 3 -screen 0 1920x1080x24 -nolisten tcp 3> "${WORK_DIR}/display" 2> "${WORK_DIR}/xvfb.log" &
xvfb_process=$!
for _ in {1..100}; do
    [[ -s "${WORK_DIR}/display" ]] && break
    sleep 0.1
done
if [[ ! -s "${WORK_DIR}/display" ]]; then
    echo "error: Xvfb did not start:" >&2
    cat "${WORK_DIR}/xvfb.log" >&2
    exit 1
fi
readonly DISPLAY_NAME=":$(< "${WORK_DIR}/display")"

expect_error "no Vulkan driver found" DISPLAY="${DISPLAY_NAME}" VK_DRIVER_FILES="${WORK_DIR}/missing.json"

status=0
run DISPLAY="${DISPLAY_NAME}" VK_DRIVER_FILES="${DRIVER}" -- --quit-after-frames "${FRAMES}" "$@" || status=$?
cat "${WORK_DIR}"/.local/state/*/log/*.log
if [[ "${status}" -ne 0 ]]; then
    echo "error: the smoke test ended with exit code ${status}" >&2
    exit 1
fi
echo "smoke test passed: ${PROGRAM}"
