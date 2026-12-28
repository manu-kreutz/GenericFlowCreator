# src

The source code of GFC. It consists of small components: each has its own folder, C++ module and CMake target, and is
described in a `README.md`. Two programs are built from them: `gfc-cli` for the command line and `GenericFlowCreator`,
the node editor. Both use the same components to load, check and evaluate flows, so they always agree.

This page is the overview. [docs/architecture.md](../docs/architecture.md) explains the ideas behind it.

## How the components fit together

An arrow means "uses". Links that follow from others are left out: `gfc.engine`, for example, also reaches `gfc.core`.

```mermaid
flowchart TB
    subgraph programs["Programs"]
        cli["cli<br/>gfc-cli"]
        gui["gui/app<br/>GenericFlowCreator"]
    end
    subgraph guiparts["Parts of the node editor"]
        editor["gui/editor"]
        settings["gui/settings"]
        backend["gui/backend"]
        ui["gui/ui"]
    end
    subgraph logic["Flows and their evaluation"]
        app["app"]
        engine["engine"]
        model["model"]
        expr["expr"]
        units["units"]
    end
    subgraph files["Files"]
        json["io/json"]
        data["data"]
    end
    core["core"]

    cli --> app & engine & json
    gui --> editor & settings & backend & json
    editor --> ui & app & engine
    settings --> ui & data
    backend --> ui
    app --> model
    engine --> model
    model --> expr & data
    expr --> units
    json --> data
    units --> core
    data --> core
    ui --> core
```

## Components

From the bottom to the top: each one uses only components listed above it.

| Folder | Module | What it does | Uses |
|--------|--------|--------------|------|
| [core](core) | `gfc.core` | Basics for everyone: error messages with their location, lookups, versions, log, safe writing of files, contracts | – |
| [units](units) | `gfc.units` | Physical quantities: knows the units, reads and writes `2.5 kW`, tells power from current | core |
| [data](data) | `gfc.data` | The content of a file as a tree of values, independent of the file format | core |
| [expr](expr) | `gfc.expr` | The formula language: reads, checks and evaluates `sum(outlets[*].P)` | units |
| [model](model) | `gfc.model` | Libraries, node types, link types and flows; reads them from the tree, and changes flows by the rules | expr, data |
| [engine](engine) | `gfc.engine` | Evaluates a flow: the values and checks of all nodes and links, and the checks of the flow | model |
| [app](app) | `gfc.app` | Finds, loads and saves files; loads libraries before the flows that need them | model |
| [io/json](io/json) | `gfc.io.json` | Translates between JSON text and the tree of `gfc.data` | data |
| [gui/ui](gui/ui) | `gfc.ui` | Basics of the user interface: geometry, colours, events, commands and shortcuts | core |
| [gui/editor](gui/editor) | `gfc.editor` | The node editor without a window: open flows, edits, undo, mouse actions, painting | ui, app, engine |
| [gui/settings](gui/settings) | `gfc.gui.settings` | The settings of the user: theme, shortcuts, recent files | ui, data |
| [gui/backend](gui/backend) | `gfc.ui.glfw`, `gfc.ui.vulkan`, `gfc.ui.imgui` | Window, graphics card and Dear ImGui | ui |
| [cli](cli) | `gfc.cli` | The program `gfc-cli`: `validate` and `evaluate`, as text or as JSON | app, engine, io/json |
| [gui/app](gui/app) | `gfc.gui.app`, `gfc.gui.desktop` | The program `GenericFlowCreator`: panels, menus, dialogs, recovery after a crash | editor, settings, backend, io/json |

The folders below `gui` share one description, [gui/README.md](gui/README.md).

## What happens to a file

```mermaid
flowchart LR
    file[/"flow.json"/] -- "app reads it" --> json["io/json"]
    json -- "tree of values (data)" --> model["model"]
    units["units"] & expr["expr"] -. "check quantities and formulas" .-> model
    model -- "flow" --> engine["engine"]
    engine -- "values, failed checks" --> cli["cli"] & gui["gui"]
    gui -- "edit" --> model
```

## Where do I change what?

| I want to … | Look in |
|-------------|---------|
| add a unit or a kind of quantity | a library in [examples/libraries](../examples/libraries) if possible, otherwise [units](units) |
| add a function to the formulas | [expr](expr) |
| add a member to the library or flow files | [model](model), and the schema in [schemas](../schemas) |
| support another file format | a new folder next to [io/json](io/json) |
| change the output of `gfc-cli` | [cli](cli) |
| add a panel, a command or an edit to the node editor | [gui](gui/README.md#extending-the-gui) |

## Rules

- **Dependencies go one way.** A component uses only those above it in the table, so there are no circles.
- **File formats are chosen in `main.cpp`** of each program. No other component calls the JSON code.
- **Dear ImGui, GLFW and Vulkan** are used only in `gui/app` and `gui/backend`. So everything else can be tested without a window.
- **Other libraries stay inside one component:** spdlog in `core`, nlohmann/json in `io/json`, mp-units in `units`.

## Adding a component

1. Create a folder with a `CMakeLists.txt` in the [common layout](../cmake/README.md) and the target `gfc_<name>` with the alias `gfc::<name>`.
2. Add it to [CMakeLists.txt](CMakeLists.txt), after the components it uses.
3. Write a `README.md` with a component diagram and a flow diagram (DOC-008), and add the component to this page and to
   the [architecture](../docs/architecture.md).
4. Add its tests in [tests/unit](../tests/unit).
