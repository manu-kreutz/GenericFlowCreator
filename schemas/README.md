# JSON schemas

JSON schemas (draft 2020-12) of the files GFC reads and writes (DOC-005). An editor uses them to complete and explain members
and to mark mistakes; how to set this up is in `docs/getting_started.md`.

| Schema | Format |
|--------|--------|
| [gfc.library-1.schema.json](gfc.library-1.schema.json) | `gfc.library/1`: node types, link types, pin types, units |
| [gfc.flow-1.schema.json](gfc.flow-1.schema.json) | `gfc.flow/1`: nodes and links |
| [gfc.report-1.schema.json](gfc.report-1.schema.json) | `gfc.report/1`: what `gfc-cli --format json` prints |

They are published at `https://manu-kreutz.github.io/GenericFlowCreator/schemas/` and shipped in the release archive.

The decoder (`src/model/library_io.cppm`, `src/model/flow_io.cppm`) is the reference. The schemas check only the
structure and never refuse a file that GFC loads. `tests/system/compare_schemas.py` compares both.

The report is only written, never read. Its schema allows unknown members, because later releases may add some.
`tests/system/check_report.py` checks real reports with it.

```mermaid
flowchart LR
    file[/"library or flow file"/] -- "$schema" --> editor["Editor<br/>completes, explains, marks mistakes"]
    schemas["schemas/"] --> editor
    file --> cli["gfc-cli validate<br/>structure, units, formulas, references"]
    schemas <-. "compare_schemas.py" .-> cli
```
