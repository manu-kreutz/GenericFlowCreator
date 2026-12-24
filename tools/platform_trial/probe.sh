#!/usr/bin/env bash
# Compiles and runs the small program of the platform trial: contracts, modules and `import std;`.
#
# Usage: tools/platform_trial/probe.sh <c++ compiler> [option]...
set -euo pipefail

readonly COMPILER="$1"
shift
readonly SOURCE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly WORK_DIR="$(mktemp -d)"

cd "${WORK_DIR}"
"${COMPILER}" -std=c++26 -fmodules -fcontracts --compile-std-module \
    "${SOURCE_DIR}/greeting.cppm" "${SOURCE_DIR}/main.cpp" -o probe "$@" -lstdc++exp
"${COMPILER}" --version | head -n 1
"${COMPILER}" -dumpmachine
cmake --version 2> /dev/null | head -n 1 || true
./probe
