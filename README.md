# GenericFlowCreator (GFC)

[![CI](https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/ci.yml/badge.svg)](https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/ci.yml)
[![codecov](https://codecov.io/gh/manu-kreutz/GenericFlowCreator/graph/badge.svg)](https://codecov.io/gh/manu-kreutz/GenericFlowCreator)
[![Documentation](https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/docs.yml/badge.svg)](https://manu-kreutz.github.io/GenericFlowCreator/)
[![License](https://img.shields.io/github/license/manu-kreutz/GenericFlowCreator)](LICENSE)

Generic node based tool for whatever needs. Flows of typed, unit-aware nodes defined in data files (JSON first, other formats pluggable) and
verified against a compile-time type system built on [mp-units](https://github.com/mpusz/mp-units).

The global requirements are defined in [requirements.md](docs/requirements.md), the architecture in [architecture.md](docs/architecture.md).
Documentation: <https://manu-kreutz.github.io/GenericFlowCreator/> · Contributing: [CONTRIBUTING.md](CONTRIBUTING.md)

## Getting started

Everything runs inside the **dev container**. The host only needs Docker and VS Code with the
*Dev Containers* extension (requirement DEV-002).

1. Open the repository in VS Code → *Reopen in Container*.
   The image contains GCC 16, CMake 4.5, Ninja, clangd/clang-tidy/clang-format 23, gdb, gcovr,
   pre-commit, actionlint, Doxygen 1.18 + Sphinx, AFL++ and the Vulkan/GLFW development packages. The pre-commit hooks are installed automatically.
2. Build and test with a CMake preset (in the container terminal). Everything is driven by
   [CMakePresets.json](CMakePresets.json); every build lands in `build/<preset>`.

### Workflow presets (configure + build + test in one command)

```bash
cmake --workflow --preset gcc-debug
```

| Workflow preset  | Purpose |
|------------------|---------|
| `gcc-debug`      | Debug build, all tests |
| `gcc-release`    | Optimised, hardened build, all tests |
| `gcc-coverage`   | Tests + gcovr report, fails below 94 % branch coverage (goal: 95 %) (`build/gcc-coverage/coverage/index.html`) |
| `gcc-asan-ubsan` | All tests under AddressSanitizer + UndefinedBehaviorSanitizer; the first finding aborts the test |
| `gcc-tsan`       | ThreadSanitizer |
| `gcc-fuzz`       | AFL++ instrumented fuzz targets (configure + build only, run them with `tools/fuzz.sh build/gcc-fuzz 60`) |

### Individual steps

The workflow presets above are also available as configure, build and test presets with the same names,
for example to rebuild and retest after a change without configuring again:

```bash
cmake --preset gcc-debug                      # configure (once, or after CMake changes)
cmake --build --preset gcc-debug              # build
ctest --preset gcc-debug                      # test (no test preset for gcc-fuzz)
ctest --preset gcc-debug -R Engine            # only the tests whose name matches "Engine"
ctest --preset gcc-debug --output-on-failure  # show the output of failing tests
```

| Build preset          | Purpose |
|-----------------------|---------|
| `docs`                | Doxygen + Sphinx documentation → `build/gcc-debug/docs/html` (needs `gcc-debug` configured) |
| `gcc-coverage-report` | Regenerates the coverage report only (needs `gcc-coverage` built and tested) |

### Coverage report and documentation (local pages)

```bash
# Coverage report -> build/gcc-coverage/coverage/index.html
cmake --workflow --preset gcc-coverage        # configure, build, test and write the report
cmake --build --preset gcc-coverage-report    # only rewrite the report from the last test run

# Documentation (Doxygen + Sphinx) -> build/gcc-debug/docs/html/index.html
cmake --preset gcc-debug                      # once: the docs target lives in the gcc-debug build folder
cmake --build --preset docs
```

To view both pages from the dev container, serve them locally; VS Code forwards the ports to your
browser (see the *Ports* tab):

```bash
python3 -m http.server 8001 --bind 127.0.0.1 --directory build/gcc-coverage/coverage &   # http://localhost:8001
python3 -m http.server 8002 --bind 127.0.0.1 --directory build/gcc-debug/docs/html &     # http://localhost:8002
```

The servers keep running; after rebuilding a page, refresh the browser tab.

### Further checks

```bash
cmake --build --preset gcc-debug --target tidy   # clang-tidy on all sources (through clangd, ~5 minutes)
tools/check_format.sh [--fix]                    # check (or apply) clang-format and cmake-format
tools/check_docs.py src tests                    # check the function documentation (DOC-002)
pre-commit run --all-files                       # all pre-commit checks
```

`ctest` runs the format and documentation checks as well (`format.check`, `docs.function_documentation`).

## Try it

```bash
cmake --workflow --preset gcc-debug
build/gcc-debug/src/cli/gfc-cli validate examples   # load and check the power library and the festival flow
build/gcc-debug/src/cli/gfc-cli evaluate examples   # loads, currents and failed checks per node
```

## Project layout

Every directory below has its own `README.md` with its purpose and Mermaid diagrams (DOC-008);
[docs/architecture.md](docs/architecture.md) shows how they fit together.

| Directory | Contents |
|-----------|----------|
| [src/core](src/core)       | `gfc.core`: diagnostics, lookups, number parsing, strong types, logger, environment, build info |
| [src/units](src/units)     | `gfc.units`: physical quantities, compile-time catalogue verified by mp-units, runtime registry |
| [src/data](src/data)       | `gfc.data`: format-neutral document tree and the file-format abstraction |
| [src/io/json](src/io/json) | `gfc.io.json`: the JSON file format |
| [src/expr](src/expr)       | `gfc.expr`: formula language – parse, check, evaluate |
| [src/model](src/model)     | `gfc.model`: libraries, node types, flows, edit operations |
| [src/engine](src/engine)   | `gfc.engine`: evaluation of flows |
| [src/app](src/app)         | `gfc.app`: loading, validating and saving, shared by all front-ends |
| [src/cli](src/cli)         | `gfc-cli` and its testable `gfc.cli` module |
| [src/gui](src/gui)         | GUI executable (GLFW + Vulkan + Dear ImGui – next step) |
| [examples](examples)       | libraries and flows, starting with the festival power plan |
| [tests](tests)             | unit, system and fuzz tests |
| [cmake](cmake)             | CMake modules: global flags, warnings, dependencies, tool targets – and the layout every CMake file follows |
| `tools`, `docs`, `.github` | helper scripts (clang-tidy, formatting, documentation check, fuzzing), documentation sources, CI workflows |

## Conventions

- C++26 with modules and `import std;`, built with GCC (the only compiler with C++26 contracts today).
- Contracts are written with `GFC_PRE`, `GFC_POST`, `GFC_ASSERT` from `gfc/contracts.hpp`.
- Commit messages follow Conventional Commits with a mandatory scope: `type(scope): description`,
  e.g. `docs(requirements): add GUI requirements`.

## Acknowledgements

GFC's design is inspired by these projects, which are not dependencies (requirement DOC-006):

- [imgui-node-editor](https://github.com/thedmd/imgui-node-editor) by Michał Cichoń – look and feel of the node editor.
- [Walnut](https://github.com/StudioCherno/Walnut) by Studio Cherno – window styling and custom title bar.
- [ModernCppStarter](https://github.com/TheLartians/ModernCppStarter) by Lars Melchior – project setup features.
- [ros2_medkit](https://github.com/selfpatch/ros2_medkit) by selfpatch – documentation, coverage and contribution workflow.
