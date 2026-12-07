# gfc_gui

The graphical front-end (§7 of the requirements): a node editor in which users place nodes from the
loaded libraries, connect pins and see results and failed checks while they build. Today it is a stub
that only starts and logs; the editor is the next step (GLFW + Vulkan + Dear ImGui, GUI-007). It will
use the same modules as the CLI, so every rule is identical in both front-ends.

## Component diagram

```mermaid
flowchart TB
    gui["gfc_gui (planned)"] --> app["gfc.app"] & engine["gfc.engine"] & model["gfc.model (edit operations)"]
    gui --> json["gfc.io.json"]
    gui -. "planned" .-> imgui[("Dear ImGui · GLFW · Vulkan")]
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
