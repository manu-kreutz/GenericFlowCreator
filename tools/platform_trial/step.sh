#!/usr/bin/env bash
# Runs one step of the platform trial (issue #28) and publishes its result as an annotation of the job, which
# can be read without logging in to GitHub. The step fails if the command fails.
#
# Usage: tools/platform_trial/step.sh <title> <command> [argument]...
set -uo pipefail

readonly TITLE="$1"
shift
readonly LOG="$(mktemp)"

"$@" 2>&1 | tee "${LOG}"
readonly STATUS="${PIPESTATUS[0]}"

if [[ "${STATUS}" -eq 0 ]]; then
    level="notice"
    lines="$(tail -n 8 "${LOG}")"
else
    level="error"
    lines="$(grep -iE 'error|undefined|not found|failed|unrecognized|\*\*\*' "${LOG}" | head -n 25 | cut -c 1-400)
--- end of the log ---
$(tail -n 12 "${LOG}" | cut -c 1-400)"
fi
# An annotation is one line: %, carriage return and line feed are escaped.
lines="${lines//'%'/%25}"
lines="${lines//$'\r'/}"
lines="${lines//$'\n'/%0A}"
echo "::${level} title=${TITLE} (exit code ${STATUS})::${lines}"
exit "${STATUS}"
