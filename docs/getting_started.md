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
build/gcc-debug/src/gui/app/GenericFlowCreator examples/power # the node editor
```

The node editor opens the given files and folders; more can be opened with File > Open or dropped onto
the window. Its settings and panel layout are kept in `~/.config/GenericFlowCreator/` (see
`src/gui/README.md`). The `gcc-coverage` and `gcc-fuzz` builds contain no GUI executable.

## GPU

The container gets the host's GPU (`--device=/dev/dri` in `.devcontainer/devcontainer.json`), so Vulkan
renders on the GPU with Mesa's Intel or AMD driver. `.devcontainer/post_start.sh` makes the render
nodes usable for the container user on every start. Check which device Vulkan uses:

```bash
vulkaninfo --summary | grep -E 'deviceType|deviceName'
```

`PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU` or `DISCRETE_GPU` is the host's GPU. If only
`PHYSICAL_DEVICE_TYPE_CPU` (`llvmpipe`) is listed, Vulkan renders in software on every core. The
editor works, but it is slow and keeps the CPU busy.

- **NVIDIA GPUs** need the proprietary driver in the container. Install the NVIDIA Container Toolkit on
  the host and replace `--device=/dev/dri` with `--gpus=all` in `runArgs`.
- **A host without `/dev/dri`** (e.g. a virtual machine without a GPU) cannot start the container with
  `--device=/dev/dri`. Remove that line there; Vulkan then uses `llvmpipe`.

## Further targets

```bash
cmake --build build/gcc-debug --target tidy   # clang-tidy (through clangd, supports modules)
cmake --build --preset docs                   # this documentation -> build/gcc-debug/docs/html
tools/fuzz.sh build/gcc-fuzz 60               # run every fuzz target for 60 s
tools/check_format.sh [--fix]                 # check (or apply) clang-format and cmake-format
tools/check_docs.py src tests                 # check the function documentation (DOC-002)
pre-commit run --all-files                    # all pre-commit checks
```
