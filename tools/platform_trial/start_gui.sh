#!/usr/bin/env bash
# Opens the examples in the node editor, draws some frames and prints its log.
#
# Usage: tools/platform_trial/start_gui.sh <command to start the program>...
set -uo pipefail

readonly WORK_DIR="$(mktemp -d)"
export GFC_LOG_PATH="${WORK_DIR}/log/" GFC_CONFIG_PATH="${WORK_DIR}/config"
if command -v cygpath > /dev/null; then # a Windows program needs Windows paths
    GFC_LOG_PATH="$(cygpath -m "${WORK_DIR}")/log/"
    GFC_CONFIG_PATH="$(cygpath -m "${WORK_DIR}")/config"
fi

"$@" --quit-after-frames 10 examples &
readonly PROCESS=$!
(sleep 120 && kill "${PROCESS}") 2> /dev/null &
wait "${PROCESS}"
status=$?
cut -c 1-250 "${WORK_DIR}"/log/*
exit "${status}"
