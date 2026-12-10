# gfc_gui

The graphical front-end (§7 of the requirements): a node editor in which users place nodes from the
loaded libraries, connect pins and see results and failed checks while they build. It runs on GLFW +
Vulkan + Dear ImGui (GUI-007) and uses the same modules as the CLI, so every rule is identical in both
front-ends.

Start it with the files or folders to open, e.g. `build/gcc-debug/src/gui/app/GenericFlowCreator
examples/power`. Files and folders can also be dropped onto the window or opened with File > Open.
Today the editor shows the loaded flows with their results and problems; nodes can be moved, selected,
arranged and saved with their layout, and every change can be undone. Placing nodes and connecting pins
come next.

## Component diagram

```mermaid
flowchart TB
    gui["gfc_gui"] --> app["gfc.app"] & engine["gfc.engine"] & model["gfc.model (edit operations)"]
    gui --> json["gfc.io.json"]
    gui --> imgui[("Dear ImGui · GLFW · Vulkan")]
```

## Flow diagram

```mermaid
flowchart LR
    user(["user action<br/>place node · connect · edit parameter"]) --> edit["model edit<br/>Flow → Flow"]
    edit -- "refused" --> hint["show reason at the pin"]
    edit -- "new Flow" --> history["undo history<br/>(list of Flow values)"]
    history --> eval["engine::evaluate"] --> view["colour nodes, show values"]
    history -- "save" --> save["app::saveFlow"]
```
