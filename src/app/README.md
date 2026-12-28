# gfc.app

Use cases shared by all front-ends: find files in directories, read and parse them with the injected
formats, load all libraries first and then every flow, and save flows. Libraries are loaded after those they
require, otherwise in path order. A library that a flow or another library needs but that none of the given paths
holds is looked for in the folder of that document and then in a folder `libraries` next to that folder (not in
sub-folders), so `flows/festival.json` opened on its own finds `libraries/power.events.json`. `gfc.app` depends on no file format;
front-ends pass a `data::FormatSet`. Files larger than 16 MiB are rejected before reading.

- **Saving** never damages a file: `saveFlow` writes with `core::replaceFile`, so a failed save (e.g. a full
  disk) leaves the old content in place.
- **Folders that cannot be read** are errors in the diagnostics; the files of all other folders are loaded.
- **A library that a flow uses but does not list** is a warning: the flow loads, but only together with that
  library. The loaded flow lists it, so saving the flow repairs the file.

- **Another version of a library than the one a flow was made with** (GEN-007) is a warning, if the loaded one is older
  or has a breaking change since. It comes before the errors of the flow, because it explains them.
- **Libraries that require each other** are reported once with the whole circle, and none of them is loaded.

## Component diagram

```mermaid
flowchart TB
    app["gfc.app (gfc_app)<br/>load · readDocument · saveFlow · Workspace"] --> model["gfc.model"] & data["gfc.data"]
    front["gfc.cli · GUI"] -- "inject FormatSet" --> app
```

## Flow diagram

```mermaid
flowchart TB
    paths[/"files and directories"/] -- "collectFiles (sorted)" --> files["files with a supported extension"]
    files -- "readDocument" --> docs["Documents"]
    docs -- "format: gfc.library/1" --> order["add required libraries nearby,<br/>order by requires"]
    order --> libs["addLibrary"] --> catalog["Catalog"]
    docs -- "format: gfc.flow/1" --> flows["decodeFlow, after all libraries"]
    catalog --> flows
    flows --> workspace["Workspace<br/>catalog · flows · diagnostics"]
    docs -- "other format" --> diag["diagnostic"] --> workspace
```
