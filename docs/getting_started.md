# Getting started

Everything runs inside the **dev container**; the host only needs Docker and VS Code with the
*Dev Containers* extension (requirement DEV-002).

1. Open the repository in VS Code and choose *Reopen in Container*.
2. Build and test with a workflow preset in the container terminal:

```bash
cmake --workflow --preset gcc-debug
```

| Workflow preset | Purpose |
|-----------------|---------|
| `gcc-debug`     | Debug build, all tests |
| `gcc-release`   | Optimised, hardened build, all tests |
| `gcc-coverage`  | Tests + gcovr report, fails below 94 % branch coverage (goal: 95 %) |
| `gcc-asan-ubsan`      | AddressSanitizer + UndefinedBehaviorSanitizer |
| `gcc-tsan`      | ThreadSanitizer |
| `gcc-fuzz`      | AFL++ instrumented fuzz targets |

## Run

```bash
build/gcc-debug/src/cli/gfc-cli evaluate examples             # the command-line tool
build/gcc-debug/src/gui/app/GenericFlowCreator examples       # the node editor
```

The node editor opens the given files and folders; more can be opened with File > Open or dropped onto
the window. Its settings and panel layout are kept in `~/.config/GenericFlowCreator/` (see
`src/gui/README.md`). The `gcc-coverage` and `gcc-fuzz` builds contain no GUI executable.

## Use the results in a script

`--format json` prints one document with exact values in SI units instead of text. This lists the failed checks of
every node (`jq` is a command-line JSON processor, not part of the dev container):

```bash
gfc-cli evaluate --format json . | jq '.flows[].nodes[] | {id, failed: [.checks[] | select(.passed | not) | .message]}'
```

The exit code stays 0 without errors and 1 with errors. All members are described in
`schemas/gfc.report-1.schema.json`.

## Write libraries and flows in VS Code

Name the JSON schema in the first line of a file. VS Code then completes members, explains them and marks
mistakes while you type:

```json
{
  "$schema": "https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.flow-1.schema.json",
  "format": "gfc.flow/1",
```

For a library, use `gfc.library-1.schema.json`. A relative path to a local copy works, too, as in `examples`;
releases contain the schemas in `share/gfc/schemas`. The schema checks only the structure: units, formulas and
references are checked by `gfc-cli validate`.

## GPU

The container starts on every host. Vulkan renders on the host's GPU if Mesa has a driver for it
(Intel, AMD, NVIDIA with the open driver), and otherwise in software (`llvmpipe`) on the CPU, which is
much slower. `.devcontainer/setup_gpu.sh` adds the host's GPUs on every start; the comment in
`.devcontainer/devcontainer.json` explains why. Check which device Vulkan uses:

```bash
vulkaninfo --summary | grep -E 'deviceType|deviceName'
```

A message such as `MESA: error: ... requires INTEL_FORCE_PROBE` means the container's Mesa is older
than the GPU: rebuild the container.

## Further targets

```bash
cmake --build build/gcc-debug --target tidy   # clang-tidy (through clangd, supports modules)
cmake --build --preset docs                   # this documentation -> build/gcc-debug/docs/html
tools/fuzz.sh build/gcc-fuzz 60               # run every fuzz target for 60 s
tools/check_format.sh [--fix]                 # check (or apply) clang-format and cmake-format
tools/check_docs.py src tests                 # check the function documentation (DOC-002)
pre-commit run --all-files                    # all pre-commit checks
```
