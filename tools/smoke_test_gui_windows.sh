#!/usr/bin/env bash
# Smoke test of the node editor on Windows (DEV-010), in the UCRT64 shell of MSYS2: starts it, opens the given
# files, waits until some frames are drawn and expects a clean end. tools/smoke_test_gui.sh does the same on Linux.
#
# Usage: tools/smoke_test_gui_windows.sh <program> <path>...
# Needs a graphics driver with Vulkan 1.3. Without a graphics card, Mesa's software driver works (package
# mingw-w64-ucrt-x86_64-mesa); it has to be registered, see .github/workflows/windows.yml.
set -euo pipefail

if [[ $# -lt 2 ]]; then
    echo "usage: $0 <program> <path>..." >&2
    exit 2
fi

readonly PROGRAM="$1"
shift
readonly FRAMES=10     # more than the renderer has swapchain images, so each of them is used
readonly TIME_LIMIT=60 # seconds; the software driver needs less than 5

readonly WORK_DIR="$(cygpath --mixed "$(mktemp -d)")" # the program needs a path of Windows
trap 'rm -rf "${WORK_DIR}"' EXIT

# Without the folders of MSYS2: the program has to start on a computer that does not have them.
env -i SYSTEMROOT="${SYSTEMROOT}" PATH="$(cygpath --sysdir)" "${PROGRAM}" --version

export GFC_LOG_PATH="${WORK_DIR}/log/" GFC_CONFIG_PATH="${WORK_DIR}/config"
status=0
timeout "${TIME_LIMIT}" "${PROGRAM}" --quit-after-frames "${FRAMES}" "$@" || status=$?
cat "${WORK_DIR}"/log/*.log
if [[ "${status}" -ne 0 ]]; then
    echo "error: the smoke test ended with exit code ${status}" >&2
    exit 1
fi
echo "smoke test passed: ${PROGRAM}"
