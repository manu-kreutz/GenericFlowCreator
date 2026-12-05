# GenericFlowCreator (GFC)

[![CI](https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/ci.yml/badge.svg)](https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/ci.yml)
[![codecov](https://codecov.io/gh/manu-kreutz/GenericFlowCreator/graph/badge.svg)](https://codecov.io/gh/manu-kreutz/GenericFlowCreator)
[![Documentation](https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/docs.yml/badge.svg)](https://manu-kreutz.github.io/GenericFlowCreator/)
[![License](https://img.shields.io/github/license/manu-kreutz/GenericFlowCreator)](LICENSE)

Generic node based tool for whatever needs. Flows of typed, unit-aware nodes defined in data files (JSON first, other formats pluggable) and
verified against a compile-time type system built on [mp-units](https://github.com/mpusz/mp-units).

The global requirements are defined in [requirements.md](requirements.md).
Documentation: <https://manu-kreutz.github.io/GenericFlowCreator/> · Contributing: [CONTRIBUTING.md](CONTRIBUTING.md)

## Getting started

Everything runs inside the **dev container**. The host only needs Docker and VS Code with the
*Dev Containers* extension (requirement DEV-002).

1. Open the repository in VS Code → *Reopen in Container*.
   The image contains GCC 16, CMake 4.5, Ninja, clangd/clang-tidy/clang-format 23, gdb, gcovr,
   pre-commit, actionlint, Doxygen 1.18 + Sphinx, AFL++ and the Vulkan/GLFW development packages. The pre-commit hooks are installed automatically.
2. Build and test with a workflow preset (in the container terminal):

```bash
cmake --workflow --preset gcc-debug     # configure + build + test   (or: ./build.sh gcc-debug)
```

| Workflow preset | Purpose |
|-----------------|---------|
| `gcc-debug`     | Debug build, all tests |
| `gcc-release`   | Optimised, hardened build, all tests |
| `gcc-coverage`  | Tests + gcovr report, fails below 95 % branch coverage (`build/gcc-coverage/coverage/index.html`) |
| `gcc-asan`      | AddressSanitizer + UndefinedBehaviorSanitizer |
| `gcc-tsan`      | ThreadSanitizer |
| `gcc-fuzz`      | AFL++ instrumented fuzz targets (`tools/fuzz.sh build/gcc-fuzz 60`) |

Further targets (after `gcc-debug` was built):

```bash
cmake --build build/gcc-debug --target tidy   # clang-tidy on all sources (runs through clangd, supports modules)
cmake --build --preset docs                   # Doxygen + Sphinx documentation -> build/gcc-debug/docs/html
pre-commit run --all-files                    # all pre-commit checks
```

## Project layout

```
src/core     gfc.core module: logger, environment, strong types, build info (no GUI / format dependencies)
src/cli      gfc-cli executable and its testable gfc.cli module
src/gui      GUI executable (GLFW + Vulkan + Dear ImGui - next step)
tests        GoogleTest unit tests, system tests, fuzz targets (AFL++), test support
cmake        CMake modules: warnings, contracts, hardening, sanitizers, coverage, docs, dependencies
tools        helper scripts (clang-tidy runner, fuzz runner)
docs         Sphinx + Doxygen documentation sources
.github      CI / docs / release workflows, issue and pull request templates
```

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
