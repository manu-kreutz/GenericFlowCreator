<!-- Images live in docs/media. hero-*.svg shows the festival flow in examples/flows with the values
     printed by `gfc-cli evaluate examples`; keep both themes and the alt text in step with that output. -->

<p align="center">
  <img src="docs/media/logo.svg" alt="GenericFlowCreator logo" width="112">
</p>

<h1 align="center">GenericFlowCreator</h1>

<p align="center">
  <b>Build flows of typed, unit-aware nodes and see what breaks before you wire it up.</b><br>
  Node types live in data files, physics is checked at compile time with mp-units, and nothing in the
  C++ code knows your domain.
</p>

<p align="center">
  <a href="https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/ci.yml"><img src="https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/quality.yml"><img src="https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/quality.yml/badge.svg" alt="Quality"></a>
  <a href="https://codecov.io/gh/manu-kreutz/GenericFlowCreator"><img src="https://codecov.io/gh/manu-kreutz/GenericFlowCreator/graph/badge.svg" alt="codecov"></a>
  <a href="https://manu-kreutz.github.io/GenericFlowCreator/"><img src="https://github.com/manu-kreutz/GenericFlowCreator/actions/workflows/docs.yml/badge.svg" alt="Documentation"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue" alt="License: MIT"></a>
  <img src="https://img.shields.io/badge/C%2B%2B-26-00599C?logo=cplusplus" alt="C++26">
</p>

<p align="center">
  <a href="#quick-start">Quick start</a> ·
  <a href="#how-it-works">How it works</a> ·
  <a href="https://manu-kreutz.github.io/GenericFlowCreator/">Documentation</a> ·
  <a href="docs/architecture.md">Architecture</a> ·
  <a href="docs/requirements.md">Requirements</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/media/hero-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="docs/media/hero-light.svg">
  <img src="docs/media/hero-light.svg" width="100%" alt="The festival power plan as a node flow: six consumers feed a stage and a food court distributor, both feed a 125 A main distributor and a 100 kVA generator. Every distributor shows its current per phase; the food court warns about a phase imbalance of 4 kW, and its 75 m cable about a voltage drop of 7.8 %.">
</picture>

## What is GFC?

GFC lets you assemble **flows** from **nodes** whose pins carry physical quantities. Node types are
not compiled into the application: they are described in JSON files (other formats are pluggable) and
collected into **libraries**. GFC checks every connection for physical compatibility and evaluates the
formulas and rules from the library, so problems show up while the flow is being built.

The first use case is the **power plan of a festival** ([library](examples/libraries/power.events.json), [flow](examples/flows/festival.json)), shown above:
phases, connectors, ratings and rules all come from `power.events.json`. Water, data networks or any
other domain get their own library, with no change to the C++ code.

### Why this project?

GFC is my playground for two things I enjoy:

- **Modern C++ together with AI.** I build GFC side by side with an AI assistant to try out the
  newest C++ features in real code rather than in toy examples: modules, `import std;`, contracts,
  compile-time unit checking with mp-units, and a strict CI around all of it.
- **Festival power planning.** I plan festivals (power distribution in my case) with friends, and GFC checks my plans (loads per phase, ratings, imbalance) before the first cable is laid.

### Highlights

- **Data-defined node types**: parameters, pins, output formulas and checks are written in the library file ([JSON rulebook](docs/json_rules.md)), with completion and explanations in VS Code ([JSON schemas](schemas)).
- **Unit-aware by construction**: quantities are verified against a compile-time catalogue built on [mp-units](https://github.com/mpusz/mp-units); `2 kW` and `16 A` can never be mixed up.
- **Formula language**: parse, type-check and evaluate expressions such as `P_phase / cos_phi`, including indexed values like phases.
- **Checks with clear messages**: rules such as *"phase imbalance of 4 kW exceeds 3 kW"* are reported per node as errors or warnings.
- **Modern C++26**: modules, `import std;` and contracts, with sanitizer, fuzzing and ≥ 94 % branch coverage gates in CI.
- **Two front-ends on the same rules**: `gfc-cli` for scripts and CI, and **GenericFlowCreator**, a node editor (GLFW + Vulkan + Dear ImGui) that shows results and failed checks while you build.

## Quick start

Everything runs inside the **dev container**. The host only needs Docker and VS Code with the
*Dev Containers* extension (requirement DEV-002).

1. Open the repository in VS Code and choose **Reopen in Container**.
2. Build and test in the container terminal:

   ```bash
   cmake --workflow --preset gcc-debug
   ```

3. Run the example:

   ```bash
   build/gcc-debug/src/cli/gfc-cli validate examples   # load and check the power library and the festival flow
   build/gcc-debug/src/cli/gfc-cli evaluate examples   # loads, currents and failed checks per node
   ```

> [!TIP]
> For scripts, `--format json` prints one document with exact values in SI units ([example](src/cli/README.md)).
>
> `evaluate` prints the tree from the generator down to every consumer and ends with
> `10 node(s), 8 link(s) with a type, 0 error(s), 2 warning(s)`: the food court's phase imbalance and the voltage
> drop on its 75 m cable, both in the picture above.

4. Open the example in the node editor (the dev container forwards the window to your desktop, e.g. through WSLg):

   ```bash
   build/gcc-debug/src/gui/app/GenericFlowCreator examples
   ```

   On a Linux desktop the host's X server must accept the container: the dev container runs
   `xhost +SI:localuser:$(id -un)` on the host when it starts. If the editor reports
   `Authorization required` (e.g. after logging in again), run that command on the host once more.

**No build needed?** Every release has archives for Linux on x86_64 and ARM64 (Ubuntu 24.04, Debian 13 or newer), for
Windows on x86_64 (10 or 11) and ARM64 (11) and for macOS on Apple Silicon (15 or newer): `gfc-gui-…` with the node editor and `gfc-…`
with the command line. Unpack and start; on Linux and Windows, the editor needs a graphics driver with Vulkan 1.3
([details](docs/getting_started.md#install-a-release)). `gfc-cli` is also
published as a container image for Linux, for both processors:

```bash
docker run --rm -v "$PWD:/data" ghcr.io/manu-kreutz/gfc validate .   # checks the libraries and flows in the current folder
```

<details>
<summary><b>The node editor</b> (what you can do, shortcuts, settings)</summary>
<br>

On a Mac, use Cmd instead of Ctrl. Start it with the files or folders to open, or none and use **File > Open** (Ctrl+O) or drop files onto the window.

- **Move around** by dragging the empty canvas with the left mouse button (or any button), or with the
  arrow keys while the *Flow* panel has the focus; zoom with the wheel. Ctrl- or Shift-drag selects a box.
- **Place nodes** from the *Library* panel (click, or drag onto the canvas) or with a right click on the canvas.
- **Connect pins** by dragging from a pin. A link that does not fit turns red and shows why at the pointer.
- **Edit** parameters in the *Inspector* (double-click a node to open it there), rename the selected node (F2;
  an empty name shows its id again), delete nodes and links, undo and redo everything (Ctrl+Z / Ctrl+Y).
  Values and failed checks update as you edit; the *Problems* panel lists them, also those of the whole flow
  (written in the flow file, [example](examples/README.md)).
- **Open** (Ctrl+O) takes library and flow files, **Open folder** (Ctrl+Shift+O) a folder with both. On Windows, they
  show the dialog of the system; elsewhere a file browser of GFC, which takes files and folders alike: double-click
  them, or type or paste a path into the address bar. **Save** (Ctrl+S), **Save as** (Ctrl+Shift+S), **New flow** (Ctrl+N), **Open recent** in the File menu.
- **Arrange** the panels by dragging their tabs; hide and show them in the View menu; **View > Reset layout** restores the default.
- **Change any shortcut** in the *Shortcuts* panel (View menu).

Theme, recent files, panels, shortcuts and the layout are kept in `~/.config/GenericFlowCreator/`
(or `$GFC_CONFIG_PATH`, `$XDG_CONFIG_HOME/GenericFlowCreator`, `%APPDATA%\GenericFlowCreator`).
Delete that folder to start fresh. [src/gui/README.md](src/gui/README.md) explains the structure and how to add commands, panels and edits.

</details>

<details>
<summary><b>Workflow presets</b> (configure, build and test in one command)</summary>
<br>

Everything is driven by [CMakePresets.json](CMakePresets.json); every build lands in `build/<preset>`.

| Workflow preset  | Purpose |
|------------------|---------|
| `gcc-debug`      | Debug build, all tests |
| `gcc-release`    | Optimised, hardened build, all tests |
| `gcc-coverage`   | Tests + gcovr report, fails below 94 % branch coverage (goal: 95 %) (`build/gcc-coverage/coverage/index.html`) |
| `gcc-asan-ubsan` | All tests under AddressSanitizer + UndefinedBehaviorSanitizer; the first finding aborts the test |
| `gcc-tsan`       | ThreadSanitizer |
| `gcc-fuzz`       | AFL++ instrumented fuzz targets only, no unit tests (run them with `tools/fuzz.sh build/gcc-fuzz 60`) |
| `macos-debug`, `macos-release` | The first two on a Mac, outside of the dev container ([how](CONTRIBUTING.md#on-macos)) |

</details>

<details>
<summary><b>Individual steps</b> (configure, build, test, filter tests)</summary>
<br>

The workflow presets are also available as configure, build and test presets with the same names,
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

</details>

<details>
<summary><b>Coverage report and documentation</b> (local pages)</summary>
<br>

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

</details>

<details>
<summary><b>Further checks</b> (clang-tidy, formatting, documentation, pre-commit)</summary>
<br>

```bash
cmake --build --preset gcc-debug --target tidy   # clang-tidy on all sources (through clangd, ~5 minutes)
tools/check_format.sh [--fix]                    # check (or apply) clang-format and cmake-format
tools/check_docs.py src tests                    # check the function documentation (DOC-002)
pre-commit run --all-files                       # all pre-commit checks
```

`ctest` runs the format and documentation checks as well (`format.check`, `docs.function_documentation`).

</details>

<details>
<summary><b>What's in the dev container</b></summary>
<br>

GCC 16, CMake 4.5, Ninja, clangd/clang-tidy/clang-format 23, gdb, gcovr, pre-commit, actionlint,
Doxygen 1.18 + Sphinx, AFL++ and the Vulkan/GLFW development packages. The pre-commit hooks are
installed automatically.

</details>

## How it works

```mermaid
flowchart LR
    lib["Library<br/>power.events.json"] --> load["gfc.app<br/>load + validate"]
    flow["Flow<br/>festival.json"] --> load
    load --> model["gfc.model<br/>node types, flows"]
    model --> engine["gfc.engine<br/>evaluate formulas + checks"]
    units["gfc.units<br/>mp-units catalogue"] -.-> model
    expr["gfc.expr<br/>formula language"] -.-> model
    expr -.-> engine
    engine --> cli["gfc-cli"]
    engine --> gui["GenericFlowCreator<br/>node editor"]
```

A file format (`gfc.io.json`) turns each file into a format-neutral document tree (`gfc.data`). The
model builds libraries, node types and flows from it, resolving every quantity against the unit
registry. The engine then evaluates the flow along its data direction and collects the failed checks.
[docs/architecture.md](docs/architecture.md) describes every module with diagrams.

<details>
<summary><b>Project layout</b></summary>
<br>

Every directory below has its own `README.md` with its purpose and Mermaid diagrams (DOC-008).

| Directory | Contents |
|-----------|----------|
| [src](src)                 | the source code: overview of all components and how they fit together |
| [src/core](src/core)       | `gfc.core`: diagnostics, lookups, number parsing, strong types, logger, environment, build info |
| [src/units](src/units)     | `gfc.units`: physical quantities, compile-time catalogue verified by mp-units, runtime registry |
| [src/data](src/data)       | `gfc.data`: format-neutral document tree and the file-format abstraction |
| [src/io/json](src/io/json) | `gfc.io.json`: the JSON file format |
| [src/expr](src/expr)       | `gfc.expr`: formula language – parse, check, evaluate |
| [src/model](src/model)     | `gfc.model`: libraries, node types, flows, edit operations |
| [src/engine](src/engine)   | `gfc.engine`: evaluation of flows |
| [src/app](src/app)         | `gfc.app`: loading, validating and saving, shared by all front-ends |
| [src/cli](src/cli)         | `gfc-cli` and its testable `gfc.cli` module |
| [src/gui](src/gui)         | GenericFlowCreator, the node editor: `gfc.ui` (GUI values, commands), `gfc.editor` (editing, undo, painting), `gfc.gui.settings`, `gfc.gui.app` (panels, docking, menus) and the GLFW + Vulkan + Dear ImGui backends |
| [schemas](schemas)         | JSON schemas of library and flow files, for editors, and of the `gfc-cli` report |
| [examples](examples)       | `libraries/` with node and link types, `flows/` that use them; starting with the festival power plan |
| [tests](tests)             | unit, system and fuzz tests |
| [docker](docker)           | runtime container image of `gfc-cli` (published to GHCR) |
| [cmake](cmake)             | CMake modules: global flags, warnings, dependencies, tool targets – and the layout every CMake file follows |
| [tools](tools)             | scripts for formatting, documentation check, clang-tidy, licences, fuzzing, packaging and smoke tests |
| [docs](docs)               | sources of the documentation, and how to build and view it |
| `.github`                  | CI workflows, issue and pull request templates |

</details>

## Documentation

- [Online documentation](https://manu-kreutz.github.io/GenericFlowCreator/): guides and the API reference (Doxygen + Sphinx).
- [Requirements](docs/requirements.md), [architecture](docs/architecture.md) and the [JSON rulebook](docs/json_rules.md).

## Contributing

Contributions are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md). In short:

- C++26 with modules and `import std;`, built with GCC (the only compiler with C++26 contracts today).
- Contracts are written with `GFC_PRE`, `GFC_POST`, `GFC_ASSERT` from `gfc/contracts.hpp`.
- Commit messages follow Conventional Commits with a mandatory scope: `type(scope): description`,
  e.g. `docs(requirements): add GUI requirements`.

## Thank you

GFC stands on the shoulders of these projects. Thank you for the inspiration and the great work!

- [mp-units](https://github.com/mpusz/mp-units) by `Mateusz Pusz` – the compile-time physical units library behind GFC's type system.
- [imgui-node-editor](https://github.com/thedmd/imgui-node-editor) by `Michał Cichoń` – look and feel of the node editor.
- [Walnut](https://github.com/StudioCherno/Walnut) by `Yan Chernikov` – window styling and custom title bar.
- [ros2_medkit](https://github.com/selfpatch/ros2_medkit) by `selfpatch.ai` – documentation, CI, release and contribution workflow, README layout.
- [ManyForge](https://github.com/pastoriomarco/manyforge) by `Marco Pastorio` – README layout.
- [ModernCppStarter](https://github.com/TheLartians/ModernCppStarter) by `Lars Melchior` – project setup features.

## License

GenericFlowCreator is released under the [MIT License](LICENSE). The licences of the libraries and fonts
it contains are listed in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
