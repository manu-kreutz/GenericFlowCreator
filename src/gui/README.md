# gfc_gui

The graphical front-end (§7 of the requirements): a node editor in which users place nodes from the
loaded libraries, connect pins and see results and failed checks while they build. It runs on GLFW +
Vulkan + Dear ImGui with docking (GUI-001, GUI-007) and uses the same modules as the CLI, so every rule
is identical in both front-ends.

Start it with the files or folders to open, e.g. `build/gcc-debug/src/gui/app/GenericFlowCreator
examples`. Files and folders can also be dropped onto the window or opened with File > Open. `--help`
and `--version` answer without a window. If the display, the Vulkan loader or the graphics driver is
missing, the program names the missing part on the error output, in the log and, when it was started from the
desktop, in a dialog. `tools/smoke_test_gui.sh <program> examples` tests a build on a virtual display
(`--quit-after-frames N`: draw N frames, then quit); on Windows, `tools/smoke_test_gui_windows.sh` does, and on macOS
`tools/smoke_test_gui_macos.sh`.

On macOS and Wayland, the window keeps the title bar of the system. On a Mac, shortcuts use Cmd instead of Ctrl, and
menus show them that way; the settings file says `Ctrl` on every system.

What a user can do today:

- open, reload, create (File > New flow), save and save under another name (File > Save as). Open,
  Open folder and Save as show the file dialog of Windows; on Linux and macOS, and if that one fails, a file
  browser of GFC with an address bar to type or paste a path into (GUI-012). Save as asks before it
  replaces an existing file, and a failed save keeps the old file;
- get unsaved changes back after a crash: the next start offers to restore or discard them (GUI-010);
- go on working after the graphics driver was updated or crashed: the picture comes back by itself (GUI-013);
- move around by dragging the empty canvas (left, middle or right button) or with the arrow keys, zoom
  with the wheel, select a box with a Ctrl- or Shift-drag;
- place nodes from the Library panel (click or drag onto the canvas) or the canvas context menu;
- connect pins by dragging from a pin; a refused link is drawn red and its reason is shown at the
  pointer (GUI-004);
- remove links and nodes, edit parameters in the Inspector, undo and redo every change; Enter or leaving a
  field applies the value to the node or link it was typed for, also when another one is clicked meanwhile;
- rename the selected node in the Inspector's Name field, which Rename (F2, menu Edit, context menu) enters:
  Enter or leaving the field applies the name, Esc keeps the old one, and without a name the id is shown.
  The id, to which the links refer, never changes;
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
| `app/` | `gfc.gui.app`, `gfc.gui.desktop`, `gfc.gui.system_file_dialog` | The application: workbench, panels, docking, menus, dialogs, title bar. The executable's entry point `main.cpp` only chooses the file formats and calls `gui::runMain` (ARC-009); `desktop.cppm` carries out the command line and wires the backends and the configuration folder; `system_file_dialog.cppm` shows the file dialog of Windows | yes |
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
        filedialogs[":file_dialogs · :system_dialog · :path_dialog<br/>dialog of the system, else GFC's own"]
        systemdialog["gfc.gui.system_file_dialog<br/>file dialog of Windows"]
        dialogs[":replace_dialog · :unsaved_dialog · :restore_dialog · :title_bar"]
        autosave[":autosave<br/>Autosave · RecoveryFile"]
        start[":start_options · :frame_limit · :error_dialog<br/>command line · quit after N frames · start-up errors"]
    end
    subgraph editor["gfc.editor"]
        session[":session<br/>Session"]
        commands[":commands<br/>editor commands"]
        edits[":edits<br/>PlaceNode · RemoveNodes · ConnectPins · DisconnectPin · SetParameter"]
        document[":document<br/>flows · history · evaluation"]
        interaction[":interaction · :hit_test · :painter · :layout · :flow_change · :recovery"]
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
    desktop --> start & layer & settings & backends & systemdialog
    layer --> workbench & panels & dock & menus & filedialogs & dialogs & autosave
    systemdialog -. "ShowFileDialog" .-> filedialogs
    autosave --> session & gfcapp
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

Unsaved changes take their own way (GUI-010). A recovery file holds the changed flows and the paths that were
open. It never replaces a file of the user, and restoring applies the changes on top of the files as one undo step:

```mermaid
flowchart LR
    edit(["edit"]) -- "at most 10 s later" --> store["Autosave::update"] --> file[("recovery/recovery-N.json")]
    saved(["saved · undone · user quit"]) -- "remove" --> file
    crash(["crash · kill · GPU error"]) -. "file stays" .-> file
    file -- "next start: RecoveryFile::claim" --> ask{"Restore?"}
    ask -- "Restore" --> restore["Session::restore<br/>open the paths, apply the changes"]
    ask -- "Discard" --> gone(["removed"])
    restore -- "something does not fit" --> kept[("recovery/kept-….json")]
```

A lost graphics device is replaced while the editor runs (GUI-013). `ui::Application` leads the way, `ui::GraphicsRecovery`
decides when to try and when to give up, and the backend does the work. Nothing is drawn meanwhile:

```mermaid
flowchart LR
    draw["draw a frame"] -- "error of the driver" --> tell["GraphicsLost to every layer<br/>EditorLayer stores unsaved changes"]
    tell -- "third loss within a minute" --> stop
    tell --> attempt["restoreGraphics<br/>new instance · device · swapchain"]
    attempt -- "failed: again in 1 s" --> attempt
    attempt -- "failed for 30 s" --> stop(["end with a message"])
    attempt -- "done" --> back["GraphicsRestored to every layer<br/>EditorLayer shows a notice"] --> draw
```

## Extending the GUI

| To add | Do this | Nothing else changes |
|--------|---------|----------------------|
| A command (menu item and shortcut) | Add a `ui::Command` to the registry: a `CommandInfo` (id, label, menu, group = section of the menu, default shortcut) and an action with `enabled` and `run` (optionally `checked`) | Menus, shortcut handling, the Shortcuts panel and the settings pick it up |
| A panel | Write a movable type with `PanelInfo info() const` and `void draw(Workbench &, const ui::Palette &)` (concept `Panel`) and pass it to `EditorLayer::addPanel` | It gets a dock place, a View menu toggle and a saved visibility |
| A kind of flow edit | Write a type with `model::EditResult apply(const model::Catalog &, model::Flow) const` (concept `FlowEdit`), usually built from the `gfc.model` edit operations | `Session::apply` refuses it with its reason or records it, re-evaluates and redraws; `Document::check` tries it without recording (used for the link preview) |
| The file dialog of another system | Return a function of type `ShowFileDialog` for it in `systemFileDialog()` (`system_file_dialog.cppm`). It runs in a thread of its own, blocks until the user has answered, and has asked before a file is replaced | The notice, the lock of the editor, opening, saving and GFC's own dialog as a fallback are shared (`:file_dialogs`) |
| A setting | Add a member to `Settings`, read it leniently in `decodeSettings` and write it in `encodeSettings`; extend the fuzz round trip | – |

## Where the settings live

`settings.json` and `layout.ini` (ImGui's dock layout) are stored in the first of `$GFC_CONFIG_PATH`,
`$XDG_CONFIG_HOME/GenericFlowCreator`, `%APPDATA%/GenericFlowCreator` and
`$HOME/.config/GenericFlowCreator`. A missing file gives the defaults. A damaged, unknown or too large
file (over 1 MiB) gives the defaults and a warning in the log; entries that cannot be read are skipped
one by one, so one bad shortcut does not reset the rest (GUI-006).

The subfolder `recovery/` holds unsaved changes: `recovery-N.json` for each running instance (up to 16), and next to
it `recovery-N.lock`, whose lock tells whether that instance still runs. Files called `kept-….json` could not be
read or restored completely; the application never deletes them, and the log names each one.
