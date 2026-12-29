# GenericFlowCreator (GFC) – Requirements

> **Status:** Draft v0.25 · **Scope:** Global requirements baseline for the entire project.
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
| `PRF`  | Performance |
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
| GEN-005 | A link MAY have a **link type** defined in a library, e.g. a cable with its length and cross section (#13). A link type is generic, like a node type: it carries one pin type and declares parameters, computed values, checks, a caption and optionally the connectors at both of its ends; variants define one type per standard size. Its formulas read its parameters and the fields that travel over the link, so its checks (e.g. a cable's current-carrying capacity, voltage drop and loop impedance) take part in the evaluation. A link type only checks: it changes nothing that flows. A link without a type stays a plain connection (v0.11). |
| GEN-006 | A flow MAY have **checks of its own** for what no single node knows, e.g. "the whole plan needs at most 40 kW" (#50). Their formulas read parameters, values and output fields of every node of the flow. They take part in the evaluation like the checks of a node: `gfc-cli evaluate`, the report and the node editor show them, and a failed one of severity error makes `evaluate` fail (v0.22). |
| GEN-007 | Documents SHALL name the **versions of the libraries** they were made with (#52). A flow stores id and version of its libraries; if a loaded library does not fit (JSN-092), GFC warns and still opens the flow, because its results may differ. A library lists the libraries it `requires`; GFC loads them first, whatever their files are called. A required library that is missing or does not fit, and libraries that require each other, SHALL be errors (v0.24). |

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
| ARC-007 | Polymorphism SHALL be achieved via **value semantics** – concepts, templates, `std::variant`, type erasure – instead of class inheritance hierarchies. Requirements on types are **concepts, not base classes** (LNG-014), also at plugin and back-end boundaries. Where a set of different types must be handled at run time, a **type-erased value wrapper constrained by a concept** holds them; any inheritance stays a private implementation detail of that wrapper (v0.9). |
| ARC-009 | **Every executable SHALL have a clean, small entry point** (v0.10), so a reader finds the starting point at once. `main` only wraps the C arguments (LNG-011), makes the composition choices that belong to the executable (e.g. the file formats, ARC-008) and hands over to one named entry function of its front-end (e.g. `gfc::cli::runMain`, `gfc::gui::runMain`), returning its exit code. Argument parsing, configuration, backend wiring, the main loop and the reporting of fatal errors live in modules. Drivers supplied by a test or fuzz framework (GoogleTest's `main`, the fuzz replay driver) are exempt. |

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
| PLT-001 | GFC SHALL build and run on **Windows, Linux and macOS**, each on **x86_64 and ARM64** (6 target combinations). They are added one by one (D-30); a target is supported once CI builds and tests it (PLT-006). As of 2026-12, **Linux is supported on x86_64 and ARM64, Windows on x86_64** (10 version 1903 or newer) **and macOS on ARM64** (15 or newer); Windows ARM64 is feasible, and **macOS x86_64 is blocked**, because there is no GCC 16 package for Intel Macs. It SHALL be checked again when GCC 17 is released (v0.16). |
| PLT-002 | The project SHALL use **C++26** (`CMAKE_CXX_STANDARD 26`, no compiler extensions). |
| PLT-003 | The build system SHALL be **CMake ≥ 4.5** with C++20 modules and **`import std;`** enabled (`CMAKE_CXX_MODULE_STD ON`). |
| PLT-004 | The project SHALL always target the **latest released compiler versions**. A compiler is only supported if it fulfils **all** language requirements (C++26 contracts, modules, `import std;`). As of 2026-12: **GCC 16.2 is the only supported compiler** (Clang 23.1 does not implement contracts yet). Clang SHALL be re-evaluated with every Clang release and added once it supports contracts. MSVC and Apple Clang are not targeted. |
| PLT-005 | On Windows and macOS the GCC toolchain SHALL be used as well (e.g. MinGW-w64 GCC / MSYS2 on Windows, Homebrew GCC on macOS). |
| PLT-006 | CI (GitHub Actions) SHALL build and test every supported platform/architecture combination on every pull request. This does not apply to a blocked target (PLT-001) until it is checked again with GCC 17 (v0.16). Linux CI jobs SHALL run inside the dev container image (DEV-001), so CI and local development use identical tools. |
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
| LNG-011 | **Ownership order: values before smart pointers before raw pointers and references.** Types SHALL be regular value types wherever possible; shared or polymorphic ownership uses smart pointers; `new` and `delete` SHALL never be used. Classes SHALL NOT have pointer or reference members (`std::reference_wrapper` included). Non-owning access is borrowing: `const&` parameters, `std::span`, `std::string_view`, range views, and lookup results of type `core::OptionalRef<T>` (`std::optional<const T&>`) instead of nullable pointers. Where copying would cost noticeable time or memory, performance takes precedence: a helper object that lives strictly inside the lifetime of the data it reads (e.g. a decoder walking a document) MAY store a `std::span`, `std::string_view` or view of it, and documents that bound (D-18). Raw pointers are allowed only at C interfaces (e.g. `std::getenv`, `main`, the libFuzzer entry point), wrapped once and converted immediately. Smart pointers express **ownership only**: a resource from a C interface that GFC owns is held in a `std::unique_ptr` with a deleter, and an object owned elsewhere is never wrapped in a smart pointer. Own interfaces take and return **references** for objects that always exist and `core::OptionalRef<T>` for objects that may be absent, never pointers; the address a C interface needs is taken only in the call to it (v0.9). |
| LNG-012 | **Modern C++ facilities SHALL be preferred over old style:** ranges, views and range algorithms instead of index loops and iterator pairs; `std::span` and `std::string_view` instead of pointer/length pairs; `std::optional`/`std::expected` instead of sentinel values; designated initializers for aggregates. |
| LNG-013 | **Names SHALL explain themselves.** Variables, functions and types get descriptive names, so code inside function bodies needs no comments explaining *what* it does; comments explain *why*. Every function, type and member is still documented for the API reference (DOC-002). |
| LNG-014 | **Requirements on types SHALL be concepts** (v0.9). Interfaces are concepts, not abstract base classes, and every template parameter is constrained by a concept or a `requires` clause that states what the template uses of it. Exempt are parameters with no interface to state: tag types that only make a type distinct, and arguments passed on to a facility that checks them itself (e.g. the arguments of `std::format_string`). Run-time variation follows ARC-007 (type-erased value wrappers). Types that are meant to satisfy a concept state it with a `static_assert` next to their definition, so a mismatch fails where the type is written, not where it is used. |
| LNG-015 | **No magic numbers** (v0.9). Every literal with a meaning – sizes, limits, factors, tolerances, thresholds, offsets, sentinel values, protocol constants – SHALL be a descriptive named constant: a `constexpr` local next to its use, a class constant, a namespace constant when shared, or a named field of an options or style struct. Self-evident values in plain arithmetic stay literal: 0, 1 and 2 (e.g. `+ 1` for "next", `/ 2` or `* 0.5` for halving or centring), 100 for percent, and the expected values of tests. |
| LNG-016 | **Closed sets of cases SHALL be scoped enumerations** (`enum class`, v0.9), not integer codes, strings or boolean mode parameters. A function that behaves differently depending on an argument takes an enumeration that names the behaviours instead of a `bool`; predicates that answer a yes/no question still return `bool`. When the cases are ranked (e.g. ratings, severities), the enumerators are declared in rank order, so they compare correctly and new cases can be inserted at the right place. |
| LNG-017 | **Formulas SHALL be explained** (v0.9). Every non-trivial computation – geometry, interpolation, transforms, statistics, physics, encodings – is preceded by a comment that states the formula in mathematical notation, what it computes and what the result is used for, with its derivation where it is not obvious. Plain additions, comparisons and similar trivial arithmetic need no comment. The comment refers to the named constants of LNG-015. |
| LNG-018 | **Functions SHALL be small and do one thing** (v0.9): at most four parameters, a low cognitive complexity (clang-tidy threshold, LNG-008) and a name that states the single job. Values that belong together are grouped into a parameter object or a strong type (LNG-005); state that several functions share is grouped into a class with one member function per step, instead of being passed from function to function. |
| LNG-019 | **Code layout beyond clang-format** (v0.9). Function, lambda and block bodies are never written on one line, even when they hold a single statement. Arguments of a call are simple expressions, so every call reads as one step: objects constructed for the call, arithmetic and calls that take results of further calls are named in `const` locals first. Simple accessors and conversions (e.g. `name.size()`, `toString(severity)`) may stay inline. Multi-line initializer lists end with a trailing comma, so clang-format keeps one element per line. |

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
| CLI-004 | The CLI SHALL provide human-readable output and a **machine-readable output** (`--format json`): one document `gfc.report/1` on standard output, with exact values in SI units, every diagnostic with its location, and the same findings and exit code as the text output (v0.14). |
| CLI-005 | The CLI SHALL provide `--help` and `--version`. |
| CLI-006 | The CLI MAY later be extended to execute flows headlessly. |

---

## 7. GUI Application

| ID | Requirement |
|----|-------------|
| GUI-001 | The initial GUI front-end SHALL be based on **Dear ImGui** (docking branch). |
| GUI-002 | The application window SHALL have a polished, custom look **inspired by Walnut** (custom title bar, except on Wayland and macOS, which keep the title bar of the system (D-32); clean borders, consistent dark theme, docking layout). Walnut is a design reference only, not a dependency (DEP-006). |
| GUI-003 | The node editor SHALL take the **overall look and feel of imgui-node-editor** as inspiration (pan/zoom canvas, nodes with typed pins, bezier links, selection, context menus), but SHALL be **GFC's own implementation**: modular, flexible and adaptable to GFC's needs (e.g. unit-aware pins, custom node renderers, own serialisation). imgui-node-editor is not a dependency (DEP-005). |
| GUI-004 | The GUI SHALL visually indicate pin types/units and SHALL prevent (or clearly flag) invalid connections (UNT-004). |
| GUI-005 | Flows SHALL be loadable from and savable to JSON. |
| GUI-006 | All user input paths (file dialogs, text fields, drag & drop, imported JSON) SHALL be validated and must never crash the application. |
| GUI-007 | Windowing SHALL use **GLFW** and rendering SHALL use **Vulkan** (macOS via MoltenVK, which the archive contains, D-32). SFML SHALL NOT be used. Without a display, the Vulkan loader or a suitable driver, the program SHALL say which of them is missing, in a dialog if it was started from the desktop; `--help` and `--version` SHALL work without any of them (v0.15). |
| GUI-008 | The node editor SHALL show a typed link's label, caption and state on the link (GEN-005). A link SHALL be selectable by its curve and by its label, and the ends of the selected link SHALL be movable to other pins, keeping its type and parameters, under the same rules as a new link; the Inspector SHALL let the user choose its type among the link types that fit its pins (or none) and edit its parameters, and SHALL show its computed values and failed checks (v0.11). |
| GUI-009 | The GUI SHALL NOT redraw while nothing changes. It SHALL draw a frame on input (plus the few frames the UI toolkit needs to settle), continuously while an interaction runs (a held mouse button or key), and when a timer or a layer asks for one (tooltips, text cursor blink, `AppContext::requestRedraw`); otherwise the main loop SHALL sleep, so that an editor at rest uses close to no CPU or GPU, also with a software renderer. |
| GUI-010 | **Unsaved changes SHALL survive a crash.** The GUI SHALL store them at most 10 s after an edit in a recovery file in the user's configuration folder, **never in the user's own files**. After an unexpected end, the next start SHALL offer to restore or discard them. Several running instances SHALL NOT share a recovery file (v0.12). If an error ends the program, its message SHALL tell whether the unsaved changes were stored (v0.25). |
| GUI-011 | The user SHALL be able to change the **name of a node**: in the Inspector, and with a Rename command (F2, menu, context menu) that leads there. A name MAY be empty (the id is shown instead) and need not be unique; the **id never changes** and stays visible in the Inspector. A change is one undo step. Wherever the editor lists nodes to the user, it SHALL show the name; a name of any length SHALL NOT break the layout of the node or the Inspector (v0.18). |
| GUI-012 | Open, Open folder and Save as SHALL use the **file dialog of the operating system** where GFC supports it (today: Windows, D-35), and a dialog of GFC everywhere else and whenever the one of the system cannot be shown. While it is open, the editor SHALL keep drawing and storing unsaved changes (GUI-010), and SHALL NOT take other input. An existing file SHALL never be replaced without a question, asked by one of the two dialogs. The paths are untrusted input like any other (GUI-006) (v0.23). |
| GUI-013 | The node editor SHALL **survive the loss of the graphics device** (an update or crash of the driver, a graphics card that is removed). It SHALL store unsaved changes first (GUI-010) and then replace everything it uses of the graphics driver, trying once per second for up to 30 s. After that the user goes on where they were and sees a short notice. If no device can be found in that time, or at the third loss within one minute, the program SHALL end with a message as in GUI-010; it SHALL never abort (v0.25). |

---

## 8. Testing & Quality

Testing is of **utmost importance** for this project.

| ID | Requirement |
|----|-------------|
| TST-001 | Every component and functionality SHALL be covered by automated tests. |
| TST-002 | **Branch coverage SHALL reach > 95 %** (goal); until it does, the CI gate is **94 %**, so coverage cannot drop further (v0.7). Coverage SHALL be published to **Codecov** (project and patch status checks on every pull request, badge in the README) (measured with gcov/gcovr over `core` and CLI; GUI logic that is separable from rendering is included). CI SHALL fail if coverage drops below the threshold. Throw branches and compiler-generated branches are excluded; a branch MAY only be excluded manually (`GCOVR_EXCL_BR_LINE`) with a written justification on the same line, and only if it cannot be reached by a test (e.g. static-initialisation guards, out-of-range values of exhaustive `enum class` switches, OS failures such as `ENOMEM`). |
| TST-003 | The following test levels SHALL exist: **unit tests**, **component tests**, **integration tests** and **system tests** (end-to-end, e.g. running the CLI on sample JSON files). |
| TST-004 | **Fuzz tests** SHALL exist wherever a human (or external data) can provide input – at minimum: JSON parsing, unit/quantity string parsing, formulas, library and flow loading (user files), CLI argument handling and edit operations (user interactions, v0.8). Targets SHALL check invariants beyond "no crash", e.g. that save and load give back the same flow. Fuzz targets SHALL use the libFuzzer-compatible entry point (`LLVMFuzzerTestOneInput`) so the fuzzing engine can be exchanged. The fuzzing engine is **AFL++** (GCC plugin mode, `afl-g++-fast -fsanitize=fuzzer`, preset `gcc-fuzz`). Every fuzz target SHALL additionally be built in all regular presets with a replay driver that runs its corpus as an ordinary CTest test (regression + coverage). CI SHALL run every fuzz target for a bounded time: **60 s per target** on pull requests, **10 min per target** on `main` and release tags; `tools/fuzz.sh` runs the targets in parallel, one per CPU (v0.8). Fuzz targets SHALL use **dictionaries** of right and wrong tokens (units, kinds, functions, JSON keys, CLI options and their typical typos such as `kw` for `kW`), generated from the code by `tools/make_fuzz_dictionaries.py` and kept up to date by a pre-commit check; a unit test SHALL parse every quantity token deterministically (v0.8). |
| TST-005 | Contract violations (LNG-003) SHALL be testable: the test binaries install a contract-violation handler that throws, so tests verify with `EXPECT_THROW` that invalid inputs trigger the expected contract failure. |
| TST-006 | All tests SHALL run in CI on all platforms (PLT-006); a test that cannot run on one of them SHALL be skipped with a reason and listed in `docs/platforms.md` (v0.19); sanitizer builds SHALL run the test suite as well. |
| TST-007 | Tests SHALL be deterministic, written with **GoogleTest** (DEP-009) and runnable via `ctest`. |

### Performance

| ID | Requirement |
|----|-------------|
| PRF-001 | Loading, saving, evaluating, editing and drawing SHALL take a time that grows **in proportion to the size of the flow**, not with its square, so a file within the size limit cannot block the program for minutes (v0.12). |
| PRF-002 | With a flow of **1,000 nodes**, a release build on a current desktop computer SHALL **load the files in under 100 ms**, show **an edit in under 33 ms** (until its frame is ready) and **draw a frame without an edit in under 2 ms**, without the time of the GPU (v0.12). |
| PRF-003 | An **undo step** SHALL store only what the edit changed, not a copy of the flow (v0.12). |
| PRF-004 | The benchmark `tests/benchmark` SHALL measure PRF-001 to PRF-003. Its times depend on the computer, so CI only checks that it runs; it SHALL be run by hand for changes that can affect the times (v0.12). |

---

## 9. Developer Environment & Workflow

| ID | Requirement |
|----|-------------|
| DEV-001 | A reproducible **dev container** SHALL provide the full toolchain: GCC (latest), CMake 4.x, Ninja, clang-tidy, clang-format, clangd, gdb, gcovr, pre-commit, cmake-format, actionlint, Doxygen, Sphinx (+ extensions), Python jsonschema, AFL++, Vulkan/GLFW development packages, Node.js + Claude Code CLI. Tool versions are pinned as build arguments in `.devcontainer/Dockerfile`. The container SHALL allow `ptrace` (debugger, ThreadSanitizer). |
| DEV-002 | **The host system SHALL stay clean**: the only host prerequisites are Docker and VS Code (with the Dev Containers extension). No compilers, libraries or tools are installed on the host. |
| DEV-003 | The dev container SHALL include the VS Code extensions: **Claude Code**, **clangd**, the **Microsoft C/C++** extension (IntelliSense disabled in favour of clangd to avoid conflicts; the extension is used for debugging), and the **Microsoft Python** extension for the scripts in `tools/` and `docs/`. |
| DEV-004 | **Pre-commit checks** SHALL run before each commit and block it on failure: clang-format, cmake-format, whitespace/EOF/merge-conflict checks, JSON/YAML syntax checks, and commit-message linting. Checks that require a build (clang-tidy, tests, JSON validation via `gfc-cli`) SHALL run in CI and MAY additionally run as a `pre-push` hook. |
| DEV-005 | Commit messages SHALL follow the **Conventional Commits** style with a **mandatory, non-empty scope**: `type(scope): description` with types `feat`, `fix`, `docs`, `test`, `refactor`, `build`, `ci`, `chore`, `perf`, `style`, `revert`. |
| DEV-006 | Configure, build, test and coverage SHALL be possible with single commands (`cmake --workflow --preset <name>`). |
| DEV-008 | **Issues and pull requests SHALL follow templates**: issue forms for bug reports, documentation issues and feature requests (blank issues disabled) and a pull request template (summary, linked issue, type of change, testing, checklist incl. requirement IDs). |
| DEV-009 | Pull requests are merged by **squash merge**; the PR title therefore becomes the commit message and SHALL follow DEV-005. CI SHALL check the PR title and label the PR automatically by its type (`feat` → `enhancement`, `fix` → `bug`, `!` → `breaking-change`, …). |
| DEV-010 | **Releases SHALL be automated**: pushing a tag `vX.Y.Z` (which must equal the CMake project version) creates a GitHub release whose notes are generated automatically, grouped by PR label, and list every merged PR with its author (`@user`) as well as all first-time contributors. The release is created as a draft with install instructions and SHALL carry two tested archives for each supported platform (PLT-001) with their SHA-256 checksums, one of `gfc-cli` and one of the node editor (each with the C++ runtime compiled in (D-25), the examples, the schemas and the licence texts (DEP-014), built by `tools/package.sh`). `gfc-cli` needs only the C library; the node editor also uses the Vulkan loader, the graphics driver and the X11 or Wayland libraries of the system, and brings a menu entry and an icon. The archives for Windows are zip files whose programs need only libraries of Windows; those for macOS need only libraries of macOS and contain MoltenVK. Before every release the packaged node editor SHALL open the example, on Linux on a virtual display, draw it and quit without an error (`tools/smoke_test_gui.sh`, `tools/smoke_test_gui_windows.sh`, `tools/smoke_test_gui_macos.sh`, D-29). The maintainer adds the highlights and publishes the release (v0.8, node editor v0.15, ARM64 v0.16, Windows v0.19, macOS v0.20). |
| DEV-011 | GitHub Actions workflow files SHALL be checked with **actionlint** (pre-commit). |
| DEV-012 | CI SHALL be split into the workflows **CI** (build, tests, coverage) and **Quality** (pre-commit, clang-tidy, sanitizers, fuzzing), each ending in one aggregate job (`ci-ok`, `quality-ok`) that is the required status check of `main`. Pull requests that change only documentation SHALL skip the build, sanitizer and fuzz jobs and still pass both checks (v0.8). |
| DEV-013 | A **container image** of `gfc-cli` SHALL be published to GHCR (`ghcr.io/<owner>/gfc`): `latest` and `sha-<commit>` from `main`, `X.Y.Z` and `X.Y` from release tags. It SHALL contain the same archive as the release (DEV-010) and pass a smoke test before it is pushed; pull requests that change the image are built and smoke-tested without pushing (v0.8). The image SHALL be for **x86_64 and ARM64** under the same tags, each built and tested on a computer with that processor; the tags SHALL be set only when both have passed (v0.17). |
| DEV-014 | The repository SHALL contain a **security policy** (`SECURITY.md`, private reporting through GitHub security advisories) and a **code of conduct** (`CODE_OF_CONDUCT.md`, Contributor Covenant 2.1) (v0.8). |
| DEV-015 | GitHub Actions SHALL be **pinned to the full commit**, with the version as a comment, because a tag can be moved to other code. A pre-commit hook checks this, and Dependabot proposes updates once a week. Workflows SHALL get only read access; a job that publishes something gets the additional permissions it needs (v0.13). |
| DEV-007 | The project setup SHALL offer the feature set of **ModernCppStarter** (TheLartians/ModernCppStarter): CMake best practices, CPM dependency management, separated library/executable/test targets, CI workflows per platform, code coverage reporting, sanitizer and static-analysis options, auto-formatting, and automatic documentation generation. |

---

## 10. Documentation

| ID | Requirement |
|----|-------------|
| DOC-001 | Documentation SHALL be generated with **Doxygen** (C++ API, XML output, latest release – 1.18 supports C++20 modules) and **Sphinx** (Read-the-Docs theme, Breathe for the Doxygen XML, MyST for Markdown pages such as this file) and SHALL be published on **GitHub Pages** on every push to `main`. |
| DOC-002 | **Every** function, type, enumerator and member – public, private and in `detail` namespaces – SHALL be documented with Doxygen: `@brief`, every parameter with its direction (`@param[in]`, `@param[out]`, `@param[in,out]`), `@tparam`, `@return`, and contracts (`@pre`/`@post`). The docs build SHALL fail on undocumented entities (`EXTRACT_PRIVATE`, `WARN_AS_ERROR`; v0.6). The same applies to test code and to **all code in every language** (v0.8): Python functions need a docstring with `:param name:` for every parameter and `:returns:` if they return a value; shell functions need a comment block that names every positional argument they use. `tools/check_docs.py` checks all of it for `src`, `tests`, `tools` and `docs` and runs as the CTest test `docs.function_documentation` (v0.7, v0.8). |
| DOC-003 | Documentation SHALL be built in CI on every pull request and fail on warnings (undocumented public API in Doxygen, broken references in Sphinx). |
| DOC-004 | *Deprecated (v0.6):* ADRs under `docs/adr/` were required. Decisions are recorded in the Decisions table (§12) and in `docs/architecture.md` instead; separate ADR files would duplicate them (D-13). |
| DOC-005 | The JSON format (node/pin/flow definitions, supported units) SHALL be documented with examples and a JSON schema. The schemas SHALL be published with the documentation and shipped with each release. A document MAY name its schema in `$schema`. An automated test SHALL compare the schemas with the decoder, which stays the reference (v0.13). |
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
| DEP-012 | Vulkan (loader and headers; on macOS [MoltenVK](https://github.com/KhronosGroup/MoltenVK)) | Rendering (GUI-007) | system package; MoltenVK: CPM |

General rules:

- All dependencies SHALL be pinned to a version/tag and fetched via CPM.cmake.
- **DEP-014:** The licences of all dependencies SHALL be compatible with GFC's MIT License and listed in `THIRD_PARTY_LICENSES.md` with the version the build uses. Every release archive and container image SHALL contain the list and the original licence text of all third-party code in its programs. Both are checked automatically by `tools/check_licenses.py` (v0.13).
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
| D-16 | Contracts on templates | GCC 16.2 drops the `pre`/`post` conditions of exported function templates when another translation unit instantiates them; `contract_assert` in the body is kept. Templates therefore check their preconditions with `GFC_ASSERT` as the first statement of the body and document them with `@pre`, until GCC is fixed (LNG-003). Contracts of exported `constexpr` functions – `pre`, `post` and `contract_assert` alike – cannot be evaluated at compile time in an importing translation unit ("contract condition is not constant") and leave an undefined run-time symbol in programs without a violation handler; such functions document their preconditions with `@pre` only and are kept total where possible (returning `std::optional` instead of requiring valid input). |
| D-17 | Contracts and `noexcept` | Functions with preconditions are not `noexcept`: the test handler reports a violation by throwing (TST-005), which a `noexcept` function would turn into `std::terminate`. Value parameters named in a postcondition are declared `const`, as the contracts proposal requires. |
| D-18 | Stored views for performance | LNG-011 is the baseline, not a reason to copy large data. Views (`std::span`, `std::string_view`, range views) keep lifetimes explicit, unlike raw pointers, so they may be stored by helper objects that never outlive the viewed data, e.g. the `ObjectReader` of the document decoders keeps a `std::span` of the members of the object it reads instead of copying whole subtrees. Such members are documented with the object they borrow from. References and `std::reference_wrapper` are still not stored. |
| D-12 | Linear algebra | No linear-algebra library (LNG-007, DEP-007 deprecated). Radial trees are evaluated by aggregation and closed formulas; phasors use `std::complex`. A library is re-evaluated (ADR) only if meshed networks or optimisation become a requirement. |
| D-19 | GUI commands as data | Every GUI action that a menu, the context menu or a shortcut can trigger is a `ui::Command<Target>` value in one `ui::CommandRegistry` per target: presentation (`CommandInfo`: id, label, menu, group, default shortcut) plus a type-erased action with `enabled`, `run` and optionally `checked` (ARC-007). Menus, context menus, shortcut handling, the Shortcuts panel and the saved shortcuts are generated from it, so a new command is one registration. Ids are stable strings `menu.action` (e.g. `edit.undo`); they are stored in the settings file, so renaming an id drops a user's shortcut for it. Commands that need a parameter (place a node type at a position, remove a link) are values built where the parameter is known. |
| D-20 | One edit path in the GUI | Every change of a flow is a `FlowEdit` value (`PlaceNode`, `RemoveNodes`, `ConnectPins`, `DisconnectPin`, `SetParameter`, `SetNodeLabel`, `SetLinkType`, `SetLinkParameter`) built from the `gfc.model` edit operations and applied by `Document::apply`: refused with the model's reason, or recorded in the undo history, re-evaluated and redrawn. Gestures only produce edits. `Document::check` tries an edit without recording it, which the link preview uses to show a refused link and its reason while dragging (GUI-004). |
| D-21 | GUI panels and docking | Panels are values of any type satisfying the `Panel` concept, stored as `AnyPanel` (ARC-007). `PanelInfo` gives an id, a title, a default dock place and whether the panel starts shown. ImGui's docking keeps the user's arrangement in `layout.ini`; the default arrangement is built with `DockBuilder` on the first start and on View > Reset layout. Windows are named `Title###id`, so a changed title keeps the saved place. |
| D-22 | GUI settings | Theme, recent files, panel visibility and changed shortcuts are stored as `settings.json` (versioned, through `data::FormatSet`) in the user's configuration folder, next to ImGui's `layout.ini`. The file is read leniently: an entry that cannot be read is skipped with a warning, so one bad entry never resets the rest (GUI-006); it is written when the application ends. Only shortcuts that differ from the defaults are stored, so new defaults reach users who never changed them. |
| D-23 | Contracts in instantiating units | GCC 16.2 also fails to link a translation unit that instantiates an imported template containing `contract_assert` but uses no contract itself (`__tu_has_violation` undefined). Such templates are instantiated behind a non-template function in a unit that uses contracts (e.g. `gui::Workbench::run(const ui::Command<Workbench> &)`), and tests call that function. Documented in `gfc/contracts.hpp`; to be removed when GCC is fixed. |
| D-24 | Unsaved changes after a crash | Autosave writes recovery files in the configuration folder, never the user's own files, so a half-finished edit cannot replace a good plan (GUI-010). A recovery file holds the changed flows as flow documents plus the open paths, and restoring applies them on top of the reloaded files as one undo step. Each instance claims `recovery-N.json` with a lock on `recovery-N.lock` (`core::FileLock`); the operating system releases it even after a crash, so a file without a lock is one that was left behind. Whatever cannot be restored is set aside, not deleted. |
| D-25 | C++ runtime in releases | The released programs have `libstdc++` and `libgcc` compiled in (`GFC_STATIC_RUNTIME`, preset `gcc-release`). GCC's Runtime Library Exception allows this under any licence, whereas shipping the two libraries as files, as before, would mean distributing them under the GPL, with its text and a reference to their source code. The archive also gets simpler: no `lib/` and no RUNPATH. Graphics drivers may load the shared `libstdc++` of the system into the node editor. That is safe: Vulkan is a C interface, so no C++ object or exception passes between the two, and the program exports no C++ symbols a driver could pick up by mistake. Tried with Mesa's software driver, which loads one, on X11 and Wayland. |
| D-26 | JSON schemas | Written by hand, not generated: the decoder is ordinary code without a table of members. `tests/system/compare_schemas.py` derives thousands of slightly changed documents and compares the verdicts of the schema and of `gfc-cli validate`. A schema never refuses a document that GFC loads; rules the decoder does not enforce yet are only mentioned in descriptions. |
| D-27 | Libraries of a flow opened on its own | A library that a flow names but that was not opened is looked for in the flow's folder, then in a folder `libraries` next to that. So a project can keep `flows/` and `libraries/` apart, as `examples/` does. No other folder is searched, so it stays clear where a library comes from; a library that was opened always wins. |
| D-28 | Report of `gfc-cli` | `--format json` writes values in the SI unit without a prefix, not in the unit the text output chooses, because that one changes with the size of a value. `gfc.cli` builds the report as a `data::Value` and knows nothing about JSON (ARC-008): `--format` accepts the name of every file format the program was given. The schema of the report allows unknown members, unlike those of libraries and flows, so members can be added without breaking a script that checks reports; the system test refuses members the schema does not describe. |
| D-29 | Package of the node editor | A plain archive laid out like an installation (`bin/`, `share/`): it runs where it is unpacked, and copied to `/usr/local` its menu entry and icon are found. AppImage, Flatpak and distribution packages would each need their own tools and tests. The program does not link the Vulkan loader but opens it at run time; otherwise the system would refuse to start it without Vulkan, with a message nobody sees on a desktop. `--quit-after-frames` is an option of the released program, so the test runs exactly the file that is shipped. |
| D-30 | Further platforms | A trial (issue #28, former OP-4) tried GCC 16.2 on the five targets of PLT-001 that were not supported yet, and built GFC on all of them except macOS x86_64. Linux ARM64 needs no change to the code and was added right away; macOS ARM64 and Windows need small ones; Windows ARM64 can only be built with a cross compiler, as there is no GCC that runs on it. Order of the others: Windows x86_64 (supported since v0.19, D-31), macOS ARM64 (since v0.20, D-32), Windows ARM64, one issue each. macOS x86_64 is blocked: Homebrew builds no GCC package for Intel Macs, and Homebrew and GitHub both end their support for them in 2027. If GCC 17 does not change that, the target is removed from PLT-001. Results, versions and runs: `docs/platforms.md`. |
| D-31 | Windows | GCC 16 from MSYS2 (UCRT64, PLT-005). It is installed new in every CI run in its newest version, because MSYS2 keeps no older ones. **UTF-8:** a manifest in every program makes UTF-8 its code page, so arguments, environment variables and file names arrive as on Linux and the code needs no conversions; this needs Windows 10 version 1903. **Runtime:** linked completely statically, so an archive needs no DLL of MSYS2 (D-25). **Node editor:** a program of the desktop, so a double click opens no terminal; started in a terminal, it connects to it, and an error without a terminal is shown with `MessageBoxW`. **Linker:** `--allow-multiple-definition` works around a bug of GCC with modules ([125301](https://gcc.gnu.org/PR125301)); the Linux builds link the same code without it, so a function defined twice is still found. |
| D-32 | macOS | GCC 16 from Homebrew (PLT-005) with presets of their own, `macos-debug` and `macos-release`, because `g++` is Apple's compiler there. **Minimum version:** macOS 15, the oldest one for which Homebrew's C++ runtime, which is compiled into the programs (D-25), is built in CI. **Vulkan:** MoltenVK is downloaded at a pinned version like every other dependency and put into the archive, so nothing has to be installed. It stands in for the Vulkan loader under the loader's file name: the loader only chooses among several drivers, and would need a second library, a configuration file and an environment variable. **Window:** the title bar of the system, because users of a Mac expect its buttons, tiling and full screen, and a window without it has none of them. **Archive:** `.tar.gz` as on Linux. The programs are not signed, which needs a paid Apple account; the docs say how to start them. **Error dialog:** `osascript`, which every Mac has. |
| D-33 | Simultaneity factor | Part of the library `power.events`, as a parameter of every node type that adds up loads; the file formats and the C++ code know nothing about it (GEN-002). The demand is the factor times the connected load, but **at least the largest load on one outlet**: that load can run on its own, and a feeder planned below it would be too small. Consumers have no factor, because the cable to a consumer must always carry its full load. The default is 1, and GFC suggests no other value, because the right one depends on the event. The lower limit needs the largest of a pin group and a value, so `min` and `max` take two arguments (v0.21). |
| D-34 | Checks of a flow | They are written like the checks of a library (`condition`, `severity`, `message`), in the member `checks` of `gfc.flow/1`, and name a node by its **id**: `main.P`, `main.I_rated`, `sound.supply.P`. The label would read better, but it may be missing, occur twice or change at any time. An id that is no name in formulas (`food court`) stays valid; only a formula that uses it asks for another id. The flow keeps the **text** of its checks, and the formulas are compiled for the nodes it has at each evaluation. So a check whose node was deleted is **kept and reported** until the node is back: removing it with the node would drop a safety rule unnoticed. For the same reason a formula that does not fit does not keep a flow from being opened; `gfc-cli validate` reports it as an error with its place in the file. Several nodes are added with `+`; formulas over all nodes of a type, values of links and an editor for the checks MAY follow (v0.22). |
| D-35 | File dialog of the system | **Windows first** (#51), as own code on the interface of Windows (`IFileDialog`). **No library:** nativefiledialog-extended blocks until the user has answered, on macOS in the main thread, where the editor could not go on drawing; its macOS part is Objective-C with headers GCC cannot read; and on Linux it links `libdbus`, so the editor would not start without it. **Thread:** the dialog runs in a thread of its own; Windows locks the editor's window meanwhile, and GFC ignores dropped files and closing. **Files and folders:** the dialog of Windows chooses only one kind, so there are two commands; GFC's own dialog takes both in either. **Replacing a file:** Windows asks itself, after adding a missing extension, so GFC does not ask again. **Linux and macOS** keep GFC's own dialog, which is needed as a fallback anyway; the desktop portal (`libdbus` opened at run time, like the Vulkan loader) and `osascript` MAY follow behind the same interface, `ShowFileDialog`. |
| D-36 | Versions of libraries | Semantic Versioning, because library authors know it and it says which changes break something. A version is a **minimum**, not a range: the same major number and not older (while it is 0, the same second number) covers what ranges are mostly used for, with nothing to learn. References are objects `{ "id", "version" }`; the plain id stays valid, so older files load as before. **Flows warn** instead of refusing, because the user has to open a flow to repair it, and an unsuitable library shows itself in errors anyway. GFC writes the version in use on every save. Not included: downloading libraries, and several versions of one library at once. **`requires` is strict**, because a library with the wrong foundation is wrong for every flow. Libraries that need each other are reported once with the whole circle, and none of them is loaded. Without `requires` the order stays the path order, as before (v0.24). |
| D-37 | Lost graphics device | Every error that the driver reports while drawing counts as a loss, not only `VK_ERROR_DEVICE_LOST`: the remedy is the same, and drivers differ in what they report after a restart. **Everything is replaced**, from the Vulkan instance to the swapchain, and the graphics card is chosen anew, because the old one may be gone or have a new driver. Windows, layout, undo history and the state of Dear ImGui do not depend on the device and stay. **Time:** a driver needs some seconds to restart, so failed attempts are repeated; but an editor that shows nothing is of no use, and one whose device is lost again and again even less, hence the two limits. Input that arrives meanwhile is dropped, because the user cannot see what it would hit; closing the window is not. The limits are in `gfc.ui`, free of Vulkan, and tested there. **Test:** a Vulkan layer that is part of the tests only (`tests/vulkan_layer`) lets the device of the real editor fail on a virtual display, while the validation layer of Vulkan watches (v0.25). |

### Open points

| # | Topic | Note |
|---|-------|------|
| OP-2 | Coverage scope | Define precisely which targets count towards the 95 % branch coverage (e.g. exclude generated code and pure rendering code). |
| OP-5 | Static reflection | Decide when to adopt C++26 reflection for the units registry (UNT-006). |
| OP-6 | Vulkan in WSL dev container | GUI runtime inside a WSL2 dev container needs a Vulkan driver (Mesa `dzn` via WSLg, or `lavapipe` software fallback). Verify when the GUI is implemented. |
| OP-7 | mp-units as C++ module | mp-units 2.5.0's module (`import mp_units;`) does not compile with GCC 16 ("partial specialization in unbraced export-declaration", `chrono.h`). Until fixed upstream, mp-units headers are included in the global module fragment, with `MP_UNITS_IMPORT_STD` removed. |
| OP-9 | Lint coverage gap | `contract_violation_handler.cpp` is not linted (D-6) until Clang supports the contracts API. |
| OP-12 | Doxygen parameter check | Doxygen 1.18 emits false "parameters / return type not documented" warnings for some exported module functions although `@param`/`@return` are present in the generated XML. `WARN_NO_PARAMDOC` is therefore disabled; undocumented members and documentation errors still fail the build, and `tools/check_docs.py` (CTest `docs.function_documentation`) checks parameters and return values instead. Re-enable with the next Doxygen release. |
| OP-10 | Repository settings | Must be configured once on GitHub by the owner: GitHub Pages source "GitHub Actions", `CODECOV_TOKEN` secret, squash merge only (default message: PR title), branch protection for `main` requiring the CI checks. |
| OP-11 | Requirements traceability | ros2_medkit uses `sphinx-needs` to link requirements, specifications, implementation and tests. This file could be migrated to `sphinx-needs` directives to get a generated traceability matrix (requirement → tests). |
