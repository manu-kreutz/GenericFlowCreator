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

## Further targets

```bash
cmake --build build/gcc-debug --target tidy   # clang-tidy (through clangd, supports modules)
cmake --build --preset docs                   # this documentation -> build/gcc-debug/docs/html
tools/fuzz.sh build/gcc-fuzz 60               # run every fuzz target for 60 s
tools/check_format.sh [--fix]                 # check (or apply) clang-format and cmake-format
tools/check_docs.py src tests                 # check the function documentation (DOC-002)
pre-commit run --all-files                    # all pre-commit checks
```
