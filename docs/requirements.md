# GenericFlowCreator (GFC) – Requirements

> **Status:** Draft v0.8 · **Scope:** Global requirements baseline for the entire project.
> All design decisions, implementations and tests shall trace back to the requirement IDs in this document.

## 0. Conventions

- **SHALL** = mandatory, **SHOULD** = strongly recommended, **MAY** = optional.
- Every requirement has a stable ID (`<AREA>-<NNN>`). IDs are never reused; obsolete requirements are marked *deprecated* instead of deleted.
- Changes to this document are committed with the `docs(requirements): …` commit type.

| Prefix | Area |
|--------|------|
| `GEN`  | General / product vision |
| `ARC`  | Architecture & modularity |
| `PLT`  | Platforms & toolchain |
| `LNG`  | Language & coding rules |
| `UNT`  | Physical units & type verification |
| `CLI`  | Command-line tool |
| `GUI`  | Graphical user interface |
| `TST`  | Testing & quality |
| `DEV`  | Developer environment & workflow |
| `DOC`  | Documentation |
| `DEP`  | Third-party dependencies |

---

## 1. Product Vision

| ID | Requirement |
|----|-------------|
| GEN-001 | GFC SHALL be a **generic, node-based tool** in which users build flows (graphs of nodes connected via typed pins/links) for arbitrary domains. |
| GEN-002 | Node types, pin types and flows SHALL be **defined in JSON files**, so new domains can be supported without recompiling the application where possible. |
| GEN-003 | Every value flowing through a pin that represents a physical quantity SHALL be **dimensionally checked** (see §5). |
| GEN-004 | The software SHALL be **production-ready**: no hacks, no "temporary" workarounds without a tracked issue, no undefined behaviour. |

---

## 2. Architecture & Modularity

| ID | Requirement |
|----|-------------|
| ARC-001 | The code base SHALL be split into independent C++ modules / CMake targets with explicit, one-directional dependencies. |
| ARC-002 | Everything that is UI- and format-independent SHALL live in separate library modules below the front-ends, each its own CMake target (v0.6, replaces the single `core` module): `gfc.core` (diagnostics, lookups, text parsing, strong types, logger, environment, build info), `gfc.units` (type system of physical quantities, §5), `gfc.data` (format-neutral document tree, file-format abstraction), `gfc.expr` (formula language), `gfc.model` (definitions, flows, edit operations, decoding), `gfc.engine` (flow evaluation) and `gfc.app` (use cases shared by all front-ends). In this document, "`core`" means these modules together. |
| ARC-003 | The `core` modules SHALL NOT depend on any GUI library (ImGui, GLFW, Vulkan, …) nor on any serialisation library (nlohmann/json, …). mp-units is used only by `gfc.units`. |
| ARC-004 | The GUI SHALL be a **replaceable front-end**: GFC must not be locked into Dear ImGui. Front-ends communicate with `core` only via its public module interface. |
| ARC-005 | Windowing and rendering (GLFW + Vulkan, see GUI-007) SHALL be encapsulated behind the GUI layer so they can be swapped without touching `core`. |
| ARC-006 | At least two executables SHALL exist on top of `core`: the **GUI application** (§7) and the **CLI tool** (§6). |
| ARC-008 | **Serialisation SHALL be separated from `core`.** `core` defines a format-agnostic interface for reading and writing node/pin/flow definitions (a concept plus a type-erased value type, see ARC-007). Each file format is implemented in its own module and CMake target – initially `gfc.io.json` (nlohmann/json). Further formats (e.g. YAML, TOML, a binary format) SHALL be addable, and the JSON implementation replaceable, without changing `core`, the CLI or the GUI logic. Format modules only translate between their syntax and the `core` model; validation against the type system (§5) happens in `core`, so it is identical for every format. |
| ARC-007 | Polymorphism SHALL preferably be achieved via **value semantics** – concepts, templates, `std::variant`, type erasure – rather than class inheritance hierarchies. Deep inheritance trees are not allowed; virtual interfaces are only permitted at true plugin/back-end boundaries and must be justified in the design docs. |

Target dependency graph (arrows point to dependencies):

```mermaid
flowchart TB
    gui["gfc_gui"] --> app["gfc.app"] & engine["gfc.engine"]
    cli["gfc.cli"] --> app & engine & json["gfc.io.json"]
    tests["tests"] -.-> cli
    other["gfc.io.&lt;format&gt;<br/>(replaceable, ARC-008)"] --> data
    app --> model["gfc.model"]
    engine --> model
    json --> data["gfc.data"]
    model --> expr["gfc.expr"] & data
    expr --> units["gfc.units"]
    units --> core["gfc.core"]
    data --> core
```

---

## 3. Platforms & Toolchain

| ID | Requirement |
|----|-------------|
| PLT-001 | GFC SHALL build and run on **Windows, Linux and macOS**, each on **x86_64 and ARM64** (6 target combinations). |
| PLT-002 | The project SHALL use **C++26** (`CMAKE_CXX_STANDARD 26`, no compiler extensions). |
| PLT-003 | The build system SHALL be **CMake ≥ 4.5** with C++20 modules and **`import std;`** enabled (`CMAKE_CXX_MODULE_STD ON`). |
| PLT-004 | The project SHALL always target the **latest released compiler versions**. A compiler is only supported if it fulfils **all** language requirements (C++26 contracts, modules, `import std;`). As of 2026-12: **GCC 16.2 is the only supported compiler** (Clang 23.1 does not implement contracts yet). Clang SHALL be re-evaluated with every Clang release and added once it supports contracts. MSVC and Apple Clang are not targeted. |
| PLT-005 | On Windows and macOS the GCC toolchain SHALL be used as well (e.g. MinGW-w64 GCC / MSYS2 on Windows, Homebrew GCC on macOS). |
| PLT-006 | CI (GitHub Actions) SHALL build and test every supported platform/architecture combination on every pull request. Linux CI jobs SHALL run inside the dev container image (DEV-001), so CI and local development use identical tools. |
| PLT-007 | Third-party dependencies SHALL be fetched reproducibly with pinned versions (CPM.cmake, see §11). |
| PLT-008 | All build configurations SHALL be available as **CMake presets** (`CMakePresets.json`). |
| PLT-009 | Every CMake file (`CMakeLists.txt`, `cmake/*.cmake`) SHALL follow the common layout described in `cmake/README.md`: a header box (purpose, inputs, provides, dependencies, usage), sections in a fixed order, and an explanation of every special compiler or linker flag where it is set. CMake files SHALL be formatted with **cmake-format** (`.cmake-format`) (v0.7). |

---

## 4. Language & Coding Rules

| ID | Requirement |
|----|-------------|
| LNG-001 | Code SHALL follow the **C++ Core Guidelines** and general modern C++ best practices (RAII, rule of zero, `const`-correctness, no owning raw pointers, no naked `new`/`delete`). Code SHALL be **`constexpr`/`consteval` wherever possible**, so that as many errors as possible are detected at compile time (e.g. compile-time validated format strings, units, IDs, lookup tables, `static_assert`s). |
| LNG-002 | Code SHALL use **move semantics and value types** by default (see ARC-007). |
| LNG-003 | Every function SHALL specify its contract with **C++26 contracts**: preconditions (`pre`), postconditions (`post`) and, inside function bodies, `contract_assert` for invariants and intermediate assumptions. |
| LNG-004 | The contract evaluation semantic per build type SHALL be defined centrally (default: `enforce` in all builds; configurable via `GFC_CONTRACT_SEMANTIC`) and documented. |
| LNG-005 | Function signatures SHALL use **strong types** instead of long lists of primitive parameters (e.g. `NodeId`, `PinId`, `FilePath`, `quantity<si::metre>` instead of `int, int, std::string, double`). Parameter objects SHALL be used where a function would otherwise take many arguments. |
| LNG-006 | Errors SHALL be reported via `std::expected` (or exceptions only at well-defined boundaries); error handling strategy SHALL be documented and consistent. |
| LNG-007 | *Deprecated (v0.5):* Eigen was required for linear algebra. Removed because the planned domains (radial power distribution trees) need no linear algebra; see D-12. |
| LNG-008 | All code SHALL pass the project's **clang-tidy** configuration with zero warnings and be formatted with **clang-format** (`.clang-format`). Formatting of C++ and CMake files is checked by `tools/check_format.sh`, which runs as the CTest test `format.check` (v0.7). clang-tidy runs through clangd (`tools/clang-tidy.sh`, target `tidy`), because standalone clang-tidy cannot build C++ modules (D-6). |
| LNG-009 | Build types SHALL include sanitizer configurations: **AddressSanitizer together with UndefinedBehaviorSanitizer** (preset `gcc-asan-ubsan`, `-fsanitize=address,undefined -fno-sanitize-recover=all`, so the first finding fails the test) and ThreadSanitizer (`gcc-tsan`). Both SHALL run the complete test suite in CI (TST-006). |
| LNG-010 | The compiler SHALL be run with **as many warnings as reasonably possible**, all treated as errors (`-Werror`): at least `-Wall -Wextra -Wpedantic -pedantic-errors -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast -Wcast-align -Wcast-qual -Wunused -Woverloaded-virtual -Wnon-virtual-dtor -Wnull-dereference -Wdouble-promotion -Wformat=2 -Wimplicit-fallthrough -Wmisleading-indentation -Wduplicated-cond -Wduplicated-branches -Wlogical-op -Wuseless-cast -Wredundant-decls -Wextra-semi -Wundef`. Hardening flags (`-D_GLIBCXX_ASSERTIONS`, `-fstack-protector-strong`, `-D_FORTIFY_SOURCE=3` in optimized builds) SHALL be enabled. Warnings SHALL be suppressed only locally, with a justification comment. Third-party code is compiled without these flags. |
| LNG-011 | **Ownership order: values before smart pointers before raw pointers and references.** Types SHALL be regular value types wherever possible; shared or polymorphic ownership uses smart pointers; `new` and `delete` SHALL never be used. Classes SHALL NOT have pointer or reference members (`std::reference_wrapper` included). Non-owning access is allowed only as short-lived borrowing that is never stored: `const&` parameters, `std::span`, `std::string_view`, and lookup results of type `core::OptionalRef<T>` (`std::optional<const T&>`) instead of nullable pointers. Raw pointers are allowed only at C interfaces (e.g. `std::getenv`, `main`, the libFuzzer entry point), wrapped once and converted immediately. |
| LNG-012 | **Modern C++ facilities SHALL be preferred over old style:** ranges, views and range algorithms instead of index loops and iterator pairs; `std::span` and `std::string_view` instead of pointer/length pairs; `std::optional`/`std::expected` instead of sentinel values; designated initializers for aggregates. |
| LNG-013 | **Names SHALL explain themselves.** Variables, functions and types get descriptive names, so code inside function bodies needs no comments explaining *what* it does; comments explain *why*. Every function, type and member is still documented for the API reference (DOC-002). |

---

## 5. Physical Units & Type Verification ("Reflection System")

| ID | Requirement |
|----|-------------|
| UNT-001 | The **compile-time type system** SHALL be built on **mp-units**: a catalogue lists every base dimension, quantity kind and unit once; each dimension SHALL be verified against mp-units with a `static_assert`, and each conversion factor SHALL be computed by mp-units, so a unit that does not fit its quantity kind does not compile (v0.6). |
| UNT-002 | The **runtime representation** of quantities (value in coherent SI units + dimension + optional kind) SHALL be generated from this catalogue, so it cannot disagree with mp-units. Every pin field, parameter and value declared in a definition file SHALL refer to a kind or unit of the catalogue or to one derived from it in a library (e.g. `"unit": "ohm/m"`). Values SHALL never cross module boundaries as plain `double`s without their dimension and kind (v0.6). |
| UNT-003 | When a definition file (JSON or any other supported format, ARC-008) is loaded, its contents SHALL be **verified against the compiled-in type system**: unknown units, mismatched dimensions or incompatible quantity kinds SHALL be rejected with a precise, located error message (file, JSON pointer, expected vs. actual). |
| UNT-004 | Connections between pins SHALL only be allowed when the quantities are dimensionally compatible; necessary unit conversions SHALL be performed by mp-units, never manually. |
| UNT-005 | A **registry** SHALL map the textual kind and unit names used in definition files to their dimensions and SI factors – the runtime-queryable bridge to the compile-time catalogue ("kind of a reflection system"). It is generated from the catalogue (UNT-001) and SHALL be extensible by libraries (new kinds and units expressed in known ones) without modifying the C++ code (v0.6). |
| UNT-006 | The registry SHOULD make use of C++26 static reflection (P2996) once it is available in the supported compiler. |

---

## 6. CLI Tool

| ID | Requirement |
|----|-------------|
| CLI-001 | A CLI executable (`gfc-cli`) SHALL run `core` **without any GUI dependency**. |
| CLI-002 | The CLI SHALL **validate definition files** (JSON and every other supported format) (single file, multiple files, or a directory recursively): syntactic validity, schema conformity and physical correctness according to §5. |
| CLI-003 | The CLI SHALL return well-defined exit codes (`0` = all valid, non-zero = validation/usage errors) so it can be used in CI and pre-commit hooks. |
| CLI-004 | The CLI SHALL provide human-readable output and SHOULD provide a machine-readable output format (e.g. JSON). |
| CLI-005 | The CLI SHALL provide `--help` and `--version`. |
| CLI-006 | The CLI MAY later be extended to execute flows headlessly. |

---

## 7. GUI Application

| ID | Requirement |
|----|-------------|
| GUI-001 | The initial GUI front-end SHALL be based on **Dear ImGui** (docking branch). |
| GUI-002 | The application window SHALL have a polished, custom look **inspired by Walnut** (custom title bar, clean borders, consistent dark theme, docking layout). Walnut is a design reference only, not a dependency (DEP-006). |
| GUI-003 | The node editor SHALL take the **overall look and feel of imgui-node-editor** as inspiration (pan/zoom canvas, nodes with typed pins, bezier links, selection, context menus), but SHALL be **GFC's own implementation**: modular, flexible and adaptable to GFC's needs (e.g. unit-aware pins, custom node renderers, own serialisation). imgui-node-editor is not a dependency (DEP-005). |
| GUI-004 | The GUI SHALL visually indicate pin types/units and SHALL prevent (or clearly flag) invalid connections (UNT-004). |
| GUI-005 | Flows SHALL be loadable from and savable to JSON. |
| GUI-006 | All user input paths (file dialogs, text fields, drag & drop, imported JSON) SHALL be validated and must never crash the application. |
| GUI-007 | Windowing SHALL use **GLFW** and rendering SHALL use **Vulkan** (macOS via MoltenVK). SFML SHALL NOT be used. |

---

## 8. Testing & Quality

Testing is of **utmost importance** for this project.

| ID | Requirement |
|----|-------------|
| TST-001 | Every component and functionality SHALL be covered by automated tests. |
| TST-002 | **Branch coverage SHALL reach > 95 %** (goal); until it does, the CI gate is **94 %**, so coverage cannot drop further (v0.7). Coverage SHALL be published to **Codecov** (project and patch status checks on every pull request, badge in the README) (measured with gcov/gcovr over `core` and CLI; GUI logic that is separable from rendering is included). CI SHALL fail if coverage drops below the threshold. Throw branches and compiler-generated branches are excluded; a branch MAY only be excluded manually (`GCOVR_EXCL_BR_LINE`) with a written justification on the same line, and only if it cannot be reached by a test (e.g. static-initialisation guards, out-of-range values of exhaustive `enum class` switches, OS failures such as `ENOMEM`). |
| TST-003 | The following test levels SHALL exist: **unit tests**, **component tests**, **integration tests** and **system tests** (end-to-end, e.g. running the CLI on sample JSON files). |
| TST-004 | **Fuzz tests** SHALL exist wherever a human (or external data) can provide input – at minimum: JSON parsing, unit/quantity string parsing, formulas, library and flow loading (user files), CLI argument handling and edit operations (user interactions, v0.8). Targets SHALL check invariants beyond "no crash", e.g. that save and load give back the same flow. Fuzz targets SHALL use the libFuzzer-compatible entry point (`LLVMFuzzerTestOneInput`) so the fuzzing engine can be exchanged. The fuzzing engine is **AFL++** (GCC plugin mode, `afl-g++-fast -fsanitize=fuzzer`, preset `gcc-fuzz`). Every fuzz target SHALL additionally be built in all regular presets with a replay driver that runs its corpus as an ordinary CTest test (regression + coverage). CI SHALL run every fuzz target for a bounded time: **120 s per target** on pull requests, **10 min per target** on `main` and release tags; `tools/fuzz.sh` runs the targets in parallel, one per CPU (v0.8). Fuzz targets SHALL use **dictionaries** of right and wrong tokens (units, kinds, functions, JSON keys, CLI options and their typical typos such as `kw` for `kW`), generated from the code by `tools/make_fuzz_dictionaries.py` and kept up to date by a pre-commit check; a unit test SHALL parse every quantity token deterministically (v0.8). |
| TST-005 | Contract violations (LNG-003) SHALL be testable: the test binaries install a contract-violation handler that throws, so tests verify with `EXPECT_THROW` that invalid inputs trigger the expected contract failure. |
| TST-006 | All tests SHALL run in CI on all platforms (PLT-006); sanitizer builds SHALL run the test suite as well. |
| TST-007 | Tests SHALL be deterministic, written with **GoogleTest** (DEP-009) and runnable via `ctest`. |

---

## 9. Developer Environment & Workflow

| ID | Requirement |
|----|-------------|
| DEV-001 | A reproducible **dev container** SHALL provide the full toolchain: GCC (latest), CMake 4.x, Ninja, clang-tidy, clang-format, clangd, gdb, gcovr, pre-commit, cmake-format, actionlint, Doxygen, Sphinx (+ extensions), AFL++, Vulkan/GLFW development packages, Node.js + Claude Code CLI. Tool versions are pinned as build arguments in `.devcontainer/Dockerfile`. The container SHALL allow `ptrace` (debugger, ThreadSanitizer). |
| DEV-002 | **The host system SHALL stay clean**: the only host prerequisites are Docker and VS Code (with the Dev Containers extension). No compilers, libraries or tools are installed on the host. |
| DEV-003 | The dev container SHALL include the VS Code extensions: **Claude Code**, **clangd**, and the **Microsoft C/C++** extension (IntelliSense disabled in favour of clangd to avoid conflicts; the extension is used for debugging). |
| DEV-004 | **Pre-commit checks** SHALL run before each commit and block it on failure: clang-format, cmake-format, whitespace/EOF/merge-conflict checks, JSON/YAML syntax checks, and commit-message linting. Checks that require a build (clang-tidy, tests, JSON validation via `gfc-cli`) SHALL run in CI and MAY additionally run as a `pre-push` hook. |
| DEV-005 | Commit messages SHALL follow the **Conventional Commits** style with a **mandatory, non-empty scope**: `type(scope): description` with types `feat`, `fix`, `docs`, `test`, `refactor`, `build`, `ci`, `chore`, `perf`, `style`, `revert`. |
| DEV-006 | Configure, build, test and coverage SHALL be possible with single commands (`cmake --workflow --preset <name>`). |
| DEV-008 | **Issues and pull requests SHALL follow templates**: issue forms for bug reports and feature requests (blank issues disabled) and a pull request template (summary, linked issue, type of change, testing, checklist incl. requirement IDs). |
| DEV-009 | Pull requests are merged by **squash merge**; the PR title therefore becomes the commit message and SHALL follow DEV-005. CI SHALL check the PR title and label the PR automatically by its type (`feat` → `enhancement`, `fix` → `bug`, `!` → `breaking-change`, …). |
| DEV-010 | **Releases SHALL be automated**: pushing a tag `vX.Y.Z` (which must equal the CMake project version) creates a GitHub release whose notes are generated automatically, grouped by PR label, and list every merged PR with its author (`@user`) as well as all first-time contributors. The release is created as a draft with install instructions and SHALL carry a self-contained, tested Linux archive of `gfc-cli` (own C++ runtime, RUNPATH `$ORIGIN/../lib`, built by `tools/package.sh`) and its SHA-256 checksum; the maintainer adds the highlights and publishes it (v0.8). |
| DEV-011 | GitHub Actions workflow files SHALL be checked with **actionlint** (pre-commit). |
| DEV-012 | CI SHALL be split into the workflows **CI** (build, tests, coverage) and **Quality** (pre-commit, clang-tidy, sanitizers, fuzzing), each ending in one aggregate job (`ci-ok`, `quality-ok`) that is the required status check of `main`. Pull requests that change only documentation SHALL skip the build, sanitizer and fuzz jobs and still pass both checks (v0.8). |
| DEV-013 | A **container image** of `gfc-cli` SHALL be published to GHCR (`ghcr.io/<owner>/gfc`): `latest` and `sha-<commit>` from `main`, `X.Y.Z` and `X.Y` from release tags. It SHALL contain the same archive as the release (DEV-010) and pass a smoke test before it is pushed; pull requests that change the image are built and smoke-tested without pushing (v0.8). |
| DEV-014 | The repository SHALL contain a **security policy** (`SECURITY.md`, private reporting through GitHub security advisories) and a **code of conduct** (`CODE_OF_CONDUCT.md`, Contributor Covenant 2.1) (v0.8). |
| DEV-007 | The project setup SHALL offer the feature set of **ModernCppStarter** (TheLartians/ModernCppStarter): CMake best practices, CPM dependency management, separated library/executable/test targets, CI workflows per platform, code coverage reporting, sanitizer and static-analysis options, auto-formatting, and automatic documentation generation. |

---

## 10. Documentation

| ID | Requirement |
|----|-------------|
| DOC-001 | Documentation SHALL be generated with **Doxygen** (C++ API, XML output, latest release – 1.18 supports C++20 modules) and **Sphinx** (Read-the-Docs theme, Breathe for the Doxygen XML, MyST for Markdown pages such as this file) and SHALL be published on **GitHub Pages** on every push to `main`. |
| DOC-002 | **Every** function, type, enumerator and member – public, private and in `detail` namespaces – SHALL be documented with Doxygen: `@brief`, every parameter with its direction (`@param[in]`, `@param[out]`, `@param[in,out]`), `@tparam`, `@return`, and contracts (`@pre`/`@post`). The docs build SHALL fail on undocumented entities (`EXTRACT_PRIVATE`, `WARN_AS_ERROR`; v0.6). The same applies to test code and to **all code in every language** (v0.8): Python functions need a docstring with `:param name:` for every parameter and `:returns:` if they return a value; shell functions need a comment block that names every positional argument they use. `tools/check_docs.py` checks all of it for `src`, `tests`, `tools` and `docs` and runs as the CTest test `docs.function_documentation` (v0.7, v0.8). |
| DOC-003 | Documentation SHALL be built in CI on every pull request and fail on warnings (undocumented public API in Doxygen, broken references in Sphinx). |
| DOC-004 | *Deprecated (v0.6):* ADRs under `docs/adr/` were required. Decisions are recorded in the Decisions table (§12) and in `docs/architecture.md` instead; separate ADR files would duplicate them (D-13). |
| DOC-005 | The JSON format (node/pin/flow definitions, supported units) SHALL be documented with examples and a JSON schema. |
| DOC-007 | **Mermaid SHALL be the default for all diagrams** (Markdown files, Sphinx pages, READMEs): diagrams are written as ```` ```mermaid ```` code blocks, which render on GitHub and in Sphinx (`sphinxcontrib-mermaid`). ASCII art and image files are only allowed where Mermaid cannot express the content. |
| DOC-008 | Every component directory (`src/<module>`) and every test directory (`tests/<level>`) SHALL contain a `README.md` describing its purpose. Component READMEs SHALL include a Mermaid **component diagram** (the module, its partitions and dependencies) and a Mermaid **flow diagram** (how data moves through the component). |
| DOC-009 | Data files (libraries, flows) SHALL follow the **JSON rulebook** (`docs/json_rules.md`): lowercase definitions, underscores between words in bindings, quantities as `"<number> <unit>"` strings, a fixed member order and layout. Every rule has an ID (`JSN-nnn`) and is marked *enforced*, *planned* or *style*. The rulebook and the decoder SHALL be changed together (v0.7). |
| DOC-006 | Projects that inspired GFC (mp-units, imgui-node-editor, Walnut, ros2_medkit for the documentation/CI/release setup, ManyForge, ModernCppStarter) SHALL be credited with name, author and link in the README's *Thank you* section (v0.8). |

---

## 11. Third-Party Dependencies

| ID | Library | Purpose | Integration |
|----|---------|---------|-------------|
| DEP-001 | [mp-units](https://github.com/mpusz/mp-units) | Physical quantities & dimensional type safety (§5) | CPM |
| DEP-002 | [spdlog](https://github.com/gabime/spdlog) | Logging – wrapped by the `core` logger; SHALL capture `std::source_location` automatically at the call site and use compile-time checked `std::format` strings (`SPDLOG_USE_STD_FORMAT`) | CPM |
| DEP-003 | [nlohmann/json](https://github.com/nlohmann/json) | JSON reading/writing, used only inside `gfc.io.json` (ARC-008) | CPM |
| DEP-004 | [Dear ImGui](https://github.com/ocornut/imgui) (docking) | GUI front-end, only in the GUI module (ARC-003) | CPM |
| DEP-005 | [imgui-node-editor](https://github.com/thedmd/imgui-node-editor) | **Inspiration only** for the node editor look & feel (GUI-003) | none – credited in docs |
| DEP-006 | [Walnut](https://github.com/StudioCherno/Walnut) | **Inspiration only** for window styling (GUI-002) | none – credited in docs |
| DEP-007 | ~~Eigen~~ | *Deprecated (v0.5)*, removed with LNG-007 (D-12) | – |
| DEP-008 | [Doxygen](https://github.com/doxygen/doxygen), [Sphinx](https://www.sphinx-doc.org) + Breathe, sphinx-rtd-theme, MyST, sphinxcontrib-mermaid | Documentation generation (DOC-001) | tools in dev container |
| DEP-009 | [GoogleTest](https://github.com/google/googletest) | Unit … system tests (TST-007) | CPM |
| DEP-010 | [AFL++](https://github.com/AFLplusplus/AFLplusplus) | Fuzzing engine (TST-004) | built from source in the dev container (GCC plugin) |
| DEP-013 | [Codecov](https://codecov.io) | Coverage reporting (TST-002) | GitHub Action, needs `CODECOV_TOKEN` secret |
| DEP-011 | [GLFW](https://github.com/glfw/glfw) | Windowing (GUI-007) | CPM |
| DEP-012 | Vulkan (SDK / loader, MoltenVK on macOS) | Rendering (GUI-007) | system package / SDK |

General rules:

- All dependencies SHALL be pinned to a version/tag and fetched via CPM.cmake.
- Licenses of all dependencies SHALL be compatible with the project license and listed in the repository.
- Third-party code SHALL NOT leak into public `core` interfaces unless it is part of the domain (mp-units quantities are allowed).

---

## 12. Decisions & Open Points

### Decisions

| # | Topic | Decision |
|---|-------|----------|
| D-1 | Compiler | GCC 16.2 is the only build compiler (PLT-004). Verified 2026-12: GCC 16.2 supports contracts (`-fcontracts`, `__cpp_contracts == 202502`), modules and `import std;` with CMake 4.5.1. Clang 23.1.8 rejects contract syntax. |
| D-2 | Contracts & Clang tooling | clangd/clang-tidy cannot parse contract syntax yet. Contracts are therefore written via the project macros `GFC_PRE`, `GFC_POST` and `GFC_ASSERT` (`gfc/contracts.hpp`), which expand to native `pre`/`post`/`contract_assert` whenever `__cpp_contracts` is defined. The macros SHALL be removed once the Clang tooling supports contracts. |
| D-3 | Modules + GoogleTest | Kept: test files are ordinary translation units that `#include <gtest/gtest.h>` and `import gfc.core;`. Contract violations are tested via a throwing violation handler (TST-005). |
| D-4 | Graphics | GLFW + Vulkan (GUI-007). Rationale: both are cross-platform on all 6 targets, ImGui ships maintained backends for both, Vulkan is the modern explicit API (MoltenVK on macOS). |
| D-5 | Node editor / window style | Own implementation, inspired by imgui-node-editor and Walnut (GUI-002, GUI-003). |
| D-6 | clang-tidy with modules | Standalone clang-tidy 23 cannot build C++ module BMIs from a compile database. clangd can (`--experimental-modules-support`, verified with GCC 16 compile database incl. `import std;`), and it applies the same `.clang-tidy` configuration. Linting therefore runs via `tools/clang-tidy.sh`. Files using GCC-only features (native contracts API) are marked `gfc-lint: gcc-only` and skipped. |
| D-7 | Contract violation handler | GCC 16 ships the default handler in `libstdc++exp`, which is linked to every target. Tests replace it with a throwing handler (TST-005). |
| D-8 | Single `std` module | All targets (including dependencies such as spdlog) are compiled as C++26, so only one `std` BMI exists; otherwise clangd may load an incompatible one. |
| D-9 | Documentation | Doxygen 1.18 + Sphinx (Breathe, RTD theme, MyST) on GitHub Pages, modelled on selfpatch/ros2_medkit. Replaces mrdocs, which crashes on C++ modules (former OP-8). Verified 2026-12: Doxygen 1.18 extracts all GFC module entities, incl. module compounds. |
| D-10 | Fuzzing engine | AFL++ v5.03c in GCC plugin mode (former OP-3). Verified 2026-12: the plugin builds against GCC 16.2 and `-fsanitize=fuzzer` links libFuzzer-style harnesses with `libAFLDriver`. |
| D-11 | mp-units integration | Headers in the global module fragment for now (OP-7 accepted as is). |
| D-13 | Architecture decisions | No separate ADR files (DOC-004 deprecated): the Decisions table and `docs/architecture.md` are the single place for decisions. |
| D-14 | Lookups without pointers | Lookups return `core::OptionalRef<T>` = `std::optional<const T&>` (C++26, supported by GCC 16). It cannot be null-dereferenced unnoticed, composes with `and_then`/`transform` and documents "borrowed, may be absent" (LNG-011). |
| D-15 | Shared diagnostics while decoding | Decoders and their `ObjectReader`s share one `std::shared_ptr<core::Diagnostics>` instead of storing a reference (LNG-011); the decoder moves the collected diagnostics out at the end. |
| D-12 | Linear algebra | No linear-algebra library (LNG-007, DEP-007 deprecated). Radial trees are evaluated by aggregation and closed formulas; phasors use `std::complex`. A library is re-evaluated (ADR) only if meshed networks or optimisation become a requirement. |

### Open points

| # | Topic | Note |
|---|-------|------|
| OP-2 | Coverage scope | Define precisely which targets count towards the 95 % branch coverage (e.g. exclude generated code and pure rendering code). |
| OP-4 | Cross-platform GCC toolchains | Verify GCC 16 + `import std;` + contracts on Windows (MinGW-w64) and macOS (Homebrew GCC), x86_64 and ARM64, when setting up CI. |
| OP-5 | Static reflection | Decide when to adopt C++26 reflection for the units registry (UNT-006). |
| OP-6 | Vulkan in WSL dev container | GUI runtime inside a WSL2 dev container needs a Vulkan driver (Mesa `dzn` via WSLg, or `lavapipe` software fallback). Verify when the GUI is implemented. |
| OP-7 | mp-units as C++ module | mp-units 2.5.0's module (`import mp_units;`) does not compile with GCC 16 ("partial specialization in unbraced export-declaration", `chrono.h`). Until fixed upstream, mp-units headers are included in the global module fragment, with `MP_UNITS_IMPORT_STD` removed. |
| OP-9 | Lint coverage gap | `contract_violation_handler.cpp` is not linted (D-6) until Clang supports the contracts API. |
| OP-12 | Doxygen parameter check | Doxygen 1.18 emits false "parameters / return type not documented" warnings for some exported module functions although `@param`/`@return` are present in the generated XML. `WARN_NO_PARAMDOC` is therefore disabled; undocumented members and documentation errors still fail the build, and `tools/check_docs.py` (CTest `docs.function_documentation`) checks parameters and return values instead. Re-enable with the next Doxygen release. |
| OP-10 | Repository settings | Must be configured once on GitHub by the owner: GitHub Pages source "GitHub Actions", `CODECOV_TOKEN` secret, squash merge only (default message: PR title), branch protection for `main` requiring the CI checks. |
| OP-11 | Requirements traceability | ros2_medkit uses `sphinx-needs` to link requirements, specifications, implementation and tests. This file could be migrated to `sphinx-needs` directives to get a generated traceability matrix (requirement → tests). |
