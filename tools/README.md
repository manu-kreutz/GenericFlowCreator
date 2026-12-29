# tools

Scripts that check, fuzz and package GFC. The dev container has everything they need, except for packaging on
Windows and macOS. You rarely have to start one by hand: the Git hooks, `ctest` and the CI workflows do it.

| Script | What it does | Started automatically by |
|--------|--------------|--------------------------|
| [check_format.sh](check_format.sh) | Checks or applies the formatting of C++ and CMake files | `ctest` (`format.check`) |
| [check_docs.py](check_docs.py) | Finds functions without complete documentation | `ctest` (`docs.function_documentation`) |
| [clang-tidy.sh](clang-tidy.sh) | Static analysis of all C++ files | hook before a push, CI (*Quality*) |
| [check_licenses.py](check_licenses.py) | Compares the licence list with the libraries in use | hook before a commit, CI (*Quality*), `package.sh` |
| [make_fuzz_dictionaries.py](make_fuzz_dictionaries.py) | Generates the word lists of the fuzzer | hook before a commit and CI (*Quality*), both only with `--check` |
| [fuzz.sh](fuzz.sh) | Runs all fuzz targets for a limited time | CI (*Quality*) |
| [package.sh](package.sh) | Builds and tests the archive of a program | CI (*Packages*; for macOS *CI*), release |
| [smoke_test_gui.sh](smoke_test_gui.sh) | Starts the node editor on Linux and quits it again | `package.sh` |
| [smoke_test_gui_windows.sh](smoke_test_gui_windows.sh) | The same on Windows | `package.sh` |
| [smoke_test_gui_macos.sh](smoke_test_gui_macos.sh) | The same on macOS | `package.sh` |

Run the commands below from the root of the repository. Every script ends with exit code 0 if all is well, and with
another one if it found a problem or was called wrongly.

```mermaid
flowchart LR
    commit(["git commit"]) --> licenses["check_licenses.py"] & dictionaries["make_fuzz_dictionaries.py --check"]
    push(["git push"]) --> ctest["ctest"] & tidy["clang-tidy.sh"]
    ctest --> format["check_format.sh"] & docs["check_docs.py"]
    quality(["CI: Quality"]) --> tidy & fuzz["fuzz.sh"] & licenses & dictionaries
    dictionaries -. "word lists" .-> fuzz
    packages(["CI: Packages · CI (macOS) · release"]) --> package["package.sh"]
    package --> licenses & smoke["smoke_test_gui*.sh"]
```

## Checks of the source code

### check_format.sh

```bash
tools/check_format.sh          # name the files that are not formatted
tools/check_format.sh --fix    # format all files in place
```

Uses `clang-format` for the C++ files in `src` and `tests`, and `cmake-format` for all CMake files (LNG-008).

### check_docs.py

```bash
python3 tools/check_docs.py src tests tools docs    # files or folders
```

Every function needs a description of its purpose, its parameters and its result (DOC-002), in C++, Python and shell
scripts. Doxygen cannot check this reliably for modules, and it does not read the tests.

### clang-tidy.sh

```bash
tools/clang-tidy.sh                                              # all files, about 5 minutes
tools/clang-tidy.sh build/gcc-debug src/core/version.cppm        # only some files
```

- **Before:** build the preset `gcc-debug`; the script reads its compile commands.
- **Runs through `clangd`**, because clang-tidy alone cannot read C++ modules (decision D-6). If clangd crashes or hangs, the
  script deletes clangd's module cache and checks the files concerned once more.
- **Skipped files** contain the comment `gfc-lint: gcc-only`. They use features that only GCC knows.
- `GFC_TIDY_JOBS` sets how many files are checked at once (default: one per CPU), `GFC_TIDY_TIMEOUT` the seconds for one
  file (default: 300).

### check_licenses.py

```bash
python3 tools/check_licenses.py                                             # the list against the build
python3 tools/check_licenses.py --package dist/gfc-linux-x86_64 --used-in CLI    # an unpacked release
```

The first form compares [THIRD_PARTY_LICENSES.md](../THIRD_PARTY_LICENSES.md) with the versions in
[cmake](../cmake) and accepts only licences that are compatible with MIT. The second one checks that a release
contains all licence texts (DEP-014).

## Fuzzing

### fuzz.sh

```bash
cmake --workflow --preset gcc-fuzz    # build the targets first
tools/fuzz.sh build/gcc-fuzz 60       # 60 s for each target
tools/fuzz.sh build/gcc-fuzz 60 4     # the same with 4 targets at a time (default: one per CPU)
```

Runs AFL++ and fails if a target crashed or hung (TST-004). The inputs that caused it are in
`build/gcc-fuzz/fuzz-findings/<target>/`. **The next run deletes them**, so copy what you still need.
[tests/fuzz](../tests/fuzz) describes the targets.

### make_fuzz_dictionaries.py

```bash
python3 tools/make_fuzz_dictionaries.py            # write the word lists again
python3 tools/make_fuzz_dictionaries.py --check    # only tell whether they are up to date
```

Collects units, formula functions, JSON keys, commands and names from the code and the examples, adds typical typing
errors and writes [tests/fuzz/dictionaries](../tests/fuzz/dictionaries). Run it after you changed one of these, and commit
the result.

## Packages

### package.sh

```bash
cmake --workflow --preset gcc-release                                  # build first (other systems: see CONTRIBUTING.md)
tools/package.sh build/gcc-release cli gfc-linux-x86_64                # gfc-cli
tools/package.sh build/gcc-release gui gfc-gui-linux-x86_64            # the node editor
```

Writes a folder, an archive (`.tar.gz`, on Windows `.zip`) and its SHA-256 checksum to `dist`, or to the folder given as
fourth argument (DEV-010). Files of the same name there are replaced. The archive contains the program, the examples,
the schemas and the licence texts. Before it is written, the script checks that

- all licence texts are there (`check_licenses.py`);
- the program does not need the libraries of the compiler, which other computers do not have;
- the program runs: `gfc-cli` validates the examples, and the node editor passes its smoke test.

On Windows, use a shell of MSYS2: *UCRT64*, or *CLANGARM64* on ARM64. The preset for ARM64 is `windows-arm64-release`.

### smoke_test_gui.sh, smoke_test_gui_windows.sh, smoke_test_gui_macos.sh

```bash
tools/smoke_test_gui.sh build/gcc-debug/src/gui/app/GenericFlowCreator examples
```

Each one starts the node editor with the given files, lets it draw 10 frames and expects a clean end.

| System | Needs | Also checks |
|--------|-------|-------------|
| Linux | `Xvfb` (a virtual display) and Mesa's software driver; no screen or graphics card | the messages for a missing display and a missing Vulkan driver; with `--lost-device`, also a graphics device that fails (see [tests/vulkan_layer](../tests/vulkan_layer)) |
| Windows | a driver with Vulkan 1.3; Mesa's software driver works, too | that the program starts without the folders of MSYS2 |
| macOS | a packaged program, with the folder `lib` next to `bin` | the message for a missing Vulkan library |

## Adding a script

1. Start it with a comment that says what it does, how to call it and what it needs.
2. Describe every function and its arguments; `check_docs.py` checks this folder, too.
3. Make it executable, let it end with an exit code other than 0 on a problem, and add it to the table above.
