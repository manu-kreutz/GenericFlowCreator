#!/usr/bin/env bash
# Smoke test of the node editor (DEV-010): starts it on a virtual display with Mesa's software driver and an
# empty environment, opens the given files, waits until some frames are drawn and expects a clean end. It
# also checks that the program says what is missing on a computer without a display or a graphics driver.
#
# Usage: tools/smoke_test_gui.sh [--lost-device <folder>] <program> <path>...
#        e.g. tools/smoke_test_gui.sh build/gcc-debug/src/gui/app/GenericFlowCreator examples
# --lost-device: also let the graphics device fail (GUI-013), with the Vulkan layer in the folder, which is built from
# tests/vulkan_layer. Vulkan's validation layer (package vulkan-validationlayers) then watches the program.
# Needs Xvfb (package xvfb) and lavapipe (package mesa-vulkan-drivers); everything is in the dev container.
set -euo pipefail

lost_device_layer=""
if [[ "${1:-}" == "--lost-device" && $# -ge 2 ]]; then
    lost_device_layer="$2"
    shift 2
fi
if [[ $# -lt 2 ]]; then
    echo "usage: $0 [--lost-device <folder>] <program> <path>..." >&2
    exit 2
fi

readonly PROGRAM="$1"
shift
readonly FRAMES=10     # more than the renderer has swapchain images, so each of them is used
readonly TIME_LIMIT=60 # seconds; the software driver needs less than 5
readonly NOT_INSTALLED=77 # exit code if something the test needs is missing

if ! command -v Xvfb > /dev/null; then
    echo "error: Xvfb not found: install the package xvfb, or rebuild the dev container" >&2
    exit "${NOT_INSTALLED}"
fi
readonly DRIVER="$(find /usr/share/vulkan/icd.d -name 'lvp_icd*.json' -print -quit)"
if [[ -z "${DRIVER}" ]]; then
    echo "error: no software driver for Vulkan (lavapipe): install the package mesa-vulkan-drivers" >&2
    exit "${NOT_INSTALLED}"
fi
readonly VALIDATION_LAYERS=/usr/share/vulkan/explicit_layer.d
if [[ -n "${lost_device_layer}" && ! -f "${VALIDATION_LAYERS}/VkLayer_khronos_validation.json" ]]; then
    echo "error: no validation layer for Vulkan: install the package vulkan-validationlayers" >&2
    exit "${NOT_INSTALLED}"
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

# Lets the graphics device fail and checks how the program goes on.
# $1 expected exit code; $2 text that the output or the log contains; $3... variables of the layer as <name>=<value>,
# then "--", then the files to open
expect_after_loss() {
    local expected_status="$1" expected="$2" output status=0
    shift 2
    local variables=()
    while [[ "$1" != "--" ]]; do
        variables+=("$1")
        shift
    done
    shift
    rm -rf "${WORK_DIR}"/.local/state
    output="$(run DISPLAY="${DISPLAY_NAME}" VK_DRIVER_FILES="${DRIVER}" "${variables[@]}" \
        VK_LAYER_PATH="${VALIDATION_LAYERS}:${lost_device_layer}" \
        VK_INSTANCE_LAYERS="VK_LAYER_KHRONOS_validation:VK_LAYER_GFC_lost_device" \
        -- --quit-after-frames "${FRAMES}" "$@" 2>&1)" || status=$?
    output+="$(cat "${WORK_DIR}"/.local/state/*/log/*.log)"
    if [[ "${status}" -ne "${expected_status}" || "${output}" != *"${expected}"* || "${output}" == *"VUID-"* ]]; then
        echo "error: with ${variables[*]}: expected exit code ${expected_status}, '${expected}' and no message of the" \
            "validation layer, got exit code ${status} and:" >&2
        echo "${output}" >&2
        exit 1
    fi
}

if [[ -n "${lost_device_layer}" ]]; then
    readonly REPLACED="the graphics device was replaced"
    expect_after_loss 0 "${REPLACED}" GFC_LAYER_LOSSES=1 -- "$@"
    expect_after_loss 0 "${REPLACED}" GFC_LAYER_LOSSES=1 GFC_LAYER_SURFACE=1 -- "$@"
    expect_after_loss 0 "${REPLACED}" GFC_LAYER_LOSSES=1 GFC_LAYER_REFUSALS=2 -- "$@"
    expect_after_loss 1 "The graphics driver failed 3 times" GFC_LAYER_LOSSES=3 -- "$@"
fi
echo "smoke test passed: ${PROGRAM}"
