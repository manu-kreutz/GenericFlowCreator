# cmake

CMake modules of the build: global flags (contracts, hardening, sanitizers, coverage), compiler
warnings, dependencies and the tool targets `docs`, `tidy` and `coverage`. The top-level
`CMakeLists.txt` includes them; every flag is explained where it is set.

| File | What it does | Requirements |
|------|--------------|--------------|
| [CPM.cmake](CPM.cmake) | Downloads the pinned CPM.cmake package manager | PLT-007 |
| [Dependencies.cmake](Dependencies.cmake) | Fetches spdlog, nlohmann/json, mp-units, GoogleTest and, for the GUI, GLFW, Dear ImGui, the fonts and MoltenVK (macOS) at fixed versions | PLT-007, §11 |
| [Licenses.cmake](Licenses.cmake) | Installs the licence texts of the libraries a program contains | DEP-014 |
| [Contracts.cmake](Contracts.cmake) | Enables C++26 contracts and selects the evaluation semantic | LNG-003, LNG-004 |
| [Hardening.cmake](Hardening.cmake) | Standard library assertions, stack protection, CET (x86_64), PAC and BTI (ARM64), full RELRO (Linux), ASLR and DEP (Windows) | LNG-010 |
| [Programs.cmake](Programs.cmake) | Settings of the executables: UTF-8 on Windows ([windows](windows)), MoltenVK on macOS, C++ runtime inside released programs | PLT-001, D-25 |
| [windows/arm64.cmake](windows/arm64.cmake) | Toolchain file: the cross compiler for Windows on ARM64 | PLT-001, D-38 |
| [Sanitizers.cmake](Sanitizers.cmake) | AddressSanitizer, UndefinedBehaviorSanitizer, ThreadSanitizer | LNG-009 |
| [Coverage.cmake](Coverage.cmake) | gcov instrumentation and the `coverage` report target (goal 95 %, gate 94 %) | TST-002 |
| [ResetCoverage.cmake](ResetCoverage.cmake) | Script: deletes old coverage counters before a test run | TST-002 |
| [CompilerWarnings.cmake](CompilerWarnings.cmake) | `gfc::project_warnings`: strict warnings as errors for GFC's own code | LNG-010 |
| [Docs.cmake](Docs.cmake) | `docs` target: Doxygen + Sphinx | DOC-001, DOC-003 |
| [StaticAnalysis.cmake](StaticAnalysis.cmake) | `tidy` target: clang-tidy through clangd | LNG-008 |

```mermaid
flowchart TD
    top["CMakeLists.txt"] --> flags["Global flags<br/>Contracts · Hardening · Sanitizers · Coverage · Programs"]
    top --> deps["CPM → Dependencies → Licenses"]
    top --> tools["CompilerWarnings · Docs · StaticAnalysis"]
    top --> src["src/ (libraries, front-ends)"]
    top --> tests["tests/ (unit, system, fuzz, checks)"]
    flags -.applies to.-> src & tests & deps
    tools -.gfc::project_warnings.-> src & tests
```

## Layout of every CMake file (PLT-009)

Every `CMakeLists.txt` and `*.cmake` file has the same structure, so any of them can be read the
same way:

1. **Header box** stating what the file is and how it fits in:

   ```cmake
   # ==================================================================================================
   # <file or module> - <one line: what it is> (<requirement IDs>)
   # ==================================================================================================
   # Purpose  : what the file achieves and why
   # Inputs   : options, cache variables or tools it reads
   # Provides : targets, aliases, functions, options or files it creates
   # Depends  : (libraries) public and private dependencies
   # Usage    : how it is used, e.g. include(...) or target_link_libraries(... PRIVATE gfc::units)
   # Notes    : (optional) deliberate omissions, pitfalls
   # ==================================================================================================
   ```

2. **Sections**, each introduced by `# --- <Title> ---...` (filled to 100 columns), in a fixed order:
   guards and validation, options, compile/link options, target, generated sources, sources,
   dependencies, install. Sections that a file does not need are left out.

3. **Every special flag is explained** where it is set: what it does and why GFC needs it, one
   comment per flag or group of flags (see [Hardening.cmake](Hardening.cmake) and
   [CompilerWarnings.cmake](CompilerWarnings.cmake)). Plain, self-explanatory calls need no comment.

4. **Formatting** with `cmake-format` and the project's [.cmake-format](../.cmake-format): 4 spaces,
   100 columns, `if ()` with a space. `tools/check_format.sh` checks it, and so does the CTest test
   `format.check`; `tools/check_format.sh --fix` formats all files.

5. **Names:** GFC targets are `gfc_<name>` with the alias `gfc::<name>`; GFC options and cache
   variables start with `GFC_`; private helper variables in modules start with `_gfc_`.
