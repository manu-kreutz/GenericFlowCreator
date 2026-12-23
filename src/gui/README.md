# gfc_gui

The graphical front-end (§7 of the requirements): a node editor in which users place nodes from the
loaded libraries, connect pins and see results and failed checks while they build. It runs on GLFW +
Vulkan + Dear ImGui with docking (GUI-001, GUI-007) and uses the same modules as the CLI, so every rule
is identical in both front-ends.

Start it with the files or folders to open, e.g. `build/gcc-debug/src/gui/app/GenericFlowCreator
examples/power`. Files and folders can also be dropped onto the window or opened with File > Open.

What a user can do today:

- open, reload, create (File > New flow), save and save under another name (File > Save as); Open and
  Save as show a file browser with an address bar to type or paste a path into. Save as asks before it
  replaces an existing file, and a failed save keeps the old file;
- move around by dragging the empty canvas (left, middle or right button) or with the arrow keys, zoom
  with the wheel, select a box with a Ctrl- or Shift-drag;
- place nodes from the Library panel (click or drag onto the canvas) or the canvas context menu;
- connect pins by dragging from a pin; a refused link is drawn red and its reason is shown at the
  pointer (GUI-004);
- remove links and nodes, edit parameters in the Inspector, undo and redo every change;
- click a link or its label to select it (a double click brings the Inspector to the front): the
  Inspector chooses its type among the link types that fit its pins (e.g. a cable size) and edits its
  parameters; a typed link shows its label and caption on the wire and takes the colour of a failed
  check; drag a handle at an end of the selected link onto another pin to move that end, with its
  type and parameters (GUI-008);
- rearrange the docked panels, hide and show them in the View menu, and change every shortcut in the
  Shortcuts panel. Layout, theme, recent files and shortcuts are kept between sessions.

## Folders and modules

| Folder | Module | Responsibility | ImGui |
|--------|--------|----------------|-------|
| `ui/` | `gfc.ui` | Platform-neutral GUI values: geometry, colours, themes, draw lists, events, window chrome, layers and their stack, the command registry (`:command`) | no |
| `editor/` | `gfc.editor` | The node editor: document (flows, undo history, evaluation), edits (`:edits`), interaction (gestures), hit testing, layout, painting, session, editor commands (`:commands`) | no |
| `settings/` | `gfc.gui.settings` | User settings: what they hold, how they are read and written, where they live | no |
| `app/` | `gfc.gui.app`, `gfc.gui.desktop` | The application: workbench, panels, docking, menus, dialogs, title bar. The executable's entry point `main.cpp` only chooses the file formats and calls `gui::runMain` (ARC-009); `desktop.cppm` wires the backends and the configuration folder | yes |
| `backend/` | `gfc.ui.glfw`, `gfc.ui.vulkan`, `gfc.ui.imgui` | Window, renderer and ImGui backends (ARC-005); not measured by coverage, as they need a window and a GPU | yes |

Everything outside `app/` and `backend/` is free of ImGui, so the editor's logic is unit-tested
without a window. `app/` is tested headless: the tests draw real ImGui frames without a renderer and
drive them with mouse and keyboard events.

## Component diagram

```mermaid
flowchart TB
    subgraph app["gfc.gui.app"]
        main["main.cpp<br/>file formats → runMain"]
        desktop["gfc.gui.desktop<br/>backends · config folder · main loop"]
        layer["EditorLayer<br/>(app.cppm)"]
        workbench[":workbench<br/>Workbench · PanelInfo · AppRequest"]
        panel[":panel<br/>Panel concept · AnyPanel"]
        panels[":panels · :canvas_view · :shortcuts_panel<br/>Flows · Problems · Library · Inspector · Canvas · Shortcuts"]
        dock[":dock<br/>Dockspace · default arrangement"]
        menus[":menus · :keys<br/>menus and shortcuts from the registry"]
        dialogs[":path_dialog · :replace_dialog · :unsaved_dialog · :title_bar"]
    end
    subgraph editor["gfc.editor"]
        session[":session<br/>Session"]
        commands[":commands<br/>editor commands"]
        edits[":edits<br/>PlaceNode · RemoveNodes · ConnectPins · DisconnectPin · SetParameter"]
        document[":document<br/>flows · history · evaluation"]
        interaction[":interaction · :hit_test · :painter · :layout · :flow_change"]
    end
    subgraph ui["gfc.ui"]
        command[":command<br/>Command · CommandRegistry · Shortcut"]
        uirest[":layer · :draw · :theme · :chrome · …"]
    end
    settings["gfc.gui.settings<br/>Settings · loadSettings · saveSettings"]
    backends["gfc.ui.glfw · gfc.ui.vulkan · gfc.ui.imgui"]
    model["gfc.model (edit operations)"]
    engine["gfc.engine"]
    gfcapp["gfc.app"]

    main --> desktop
    desktop --> layer & settings & backends
    layer --> workbench & panels & dock & menus & dialogs
    panels --> panel
    workbench --> session & commands & command & settings
    commands --> session & command
    session --> edits & document & interaction
    edits --> model
    document --> gfcapp & engine
    settings --> command
    menus --> command
```

## Flow diagram

Every user action takes one of two paths. Commands (menus, shortcuts, context menu) come from one
registry; edits of the flow go through one function, so each is checked, undoable and re-evaluated in
the same way.

```mermaid
flowchart LR
    key(["shortcut"]) & item(["menu · context menu"]) --> registry["CommandRegistry&lt;Workbench&gt;<br/>enabled? → run"]
    gesture(["drag a pin · drop a node type<br/>edit a field"]) --> edit["edit value<br/>PlaceNode · ConnectPins · SetParameter …"]
    registry --> session["Session"]
    edit --> apply["Document::apply(edit)"]
    session --> apply
    apply -- "refused" --> notice["reason: at the pointer while dragging (GUI-004),<br/>in the status bar otherwise"]
    apply -- "new Flow" --> history["undo history<br/>(FlowChange per step)"]
    history --> eval["engine::evaluate"] --> views["node views · problems · inspector"]
    history -- "save" --> save["app::saveFlow"]
```

The settings travel once per session:

```mermaid
flowchart LR
    file[("settings.json<br/>+ layout.ini")] -- "loadSettings: lenient, warns" --> start["Workbench<br/>theme · recent · panels · shortcuts"]
    start --> use["session"]
    use -- "onDetach: saveSettings" --> file
```

## Extending the GUI

| To add | Do this | Nothing else changes |
|--------|---------|----------------------|
| A command (menu item and shortcut) | Add a `ui::Command` to the registry: a `CommandInfo` (id, label, menu, group = section of the menu, default shortcut) and an action with `enabled` and `run` (optionally `checked`) | Menus, shortcut handling, the Shortcuts panel and the settings pick it up |
| A panel | Write a movable type with `PanelInfo info() const` and `void draw(Workbench &, const ui::Palette &)` (concept `Panel`) and pass it to `EditorLayer::addPanel` | It gets a dock place, a View menu toggle and a saved visibility |
| A kind of flow edit | Write a type with `model::EditResult apply(const model::Catalog &, model::Flow) const` (concept `FlowEdit`), usually built from the `gfc.model` edit operations | `Session::apply` refuses it with its reason or records it, re-evaluates and redraws; `Document::check` tries it without recording (used for the link preview) |
| A setting | Add a member to `Settings`, read it leniently in `decodeSettings` and write it in `encodeSettings`; extend the fuzz round trip | – |

## Where the settings live

`settings.json` and `layout.ini` (ImGui's dock layout) are stored in the first of `$GFC_CONFIG_PATH`,
`$XDG_CONFIG_HOME/GenericFlowCreator`, `%APPDATA%/GenericFlowCreator` and
`$HOME/.config/GenericFlowCreator`. A missing file gives the defaults. A damaged, unknown or too large
file (over 1 MiB) gives the defaults and a warning in the log; entries that cannot be read are skipped
one by one, so one bad shortcut does not reset the rest (GUI-006).
