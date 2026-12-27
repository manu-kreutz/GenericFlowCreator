# gfc.cli

The command-line front-end (§6 of the requirements). `gfc-cli validate PATH...` loads libraries and
flows and reports every error; `gfc-cli evaluate PATH...` additionally evaluates every flow and prints
values and failed checks as a tree. The first 32 levels of the tree are indented; deeper nodes show
their level as a number (`[level 33] …`), so the output of a long chain stays small. The logic lives in the testable module `gfc.cli`
(`gfc_cli_lib`); `main.cpp` is the composition root that injects the file formats.

| Exit code | Meaning |
|-----------|---------|
| 0 | success (warnings allowed) |
| 1 | errors in the files or failed checks with severity error |
| 2 | usage error |

## Output for scripts

With `--format json`, standard output is one document (`gfc.report/1`, partition `:report`) and nothing else,
also if files are missing or broken. The exit codes are the same. A wrong command line still gives text on
standard error.

```bash
gfc-cli evaluate --format json examples > report.json   # shortened below
```

```json
{
  "format": "gfc.report/1",
  "command": "evaluate",
  "valid": true,
  "library_files": 1,
  "flow_files": 1,
  "diagnostics": [],
  "flows": [
    {
      "path": "examples/flows/festival.json",
      "nodes": [
        {
          "id": "food",
          "type": "distributor.sub_32a",
          "label": "Food court distributor",
          "values": [
            { "name": "P", "kind": "power", "value": { "L1": 6000, "L2": 5000, "L3": 2000 }, "unit": "W" }
          ],
          "outputs": [],
          "checks": [ { "severity": "warning", "passed": false, "message": "phase imbalance of 4 kW exceeds 3 kW" } ],
          "diagnostics": []
        }
      ],
      "links": [],
      "checks": [ { "severity": "error", "passed": true } ],
      "diagnostics": []
    }
  ]
}
```

- **Values** are exact and in the SI unit without a prefix (`W`, not `kW`), so a script can calculate with them. A
  value over an index set has one element per label.
- **Problems** in files are in the `diagnostics` of the report, with file, JSON pointer and formula column. A node or
  link that could not be evaluated has its own `diagnostics`; failed rules are in `checks`. The
  `checks` and `diagnostics` next to `nodes` and `links` belong to the checks of the flow itself.
- **Order:** nodes and links are listed as in the flow, not as a tree.
- Every member is described in `schemas/gfc.report-1.schema.json`. Later releases may add members.

## Component diagram

```mermaid
flowchart TB
    main["main.cpp<br/>FormatSet{ io::json::format() }"] --> cli["gfc.cli (gfc_cli_lib)<br/>parseArguments · run · runMain<br/>:report (encodeReport)"]
    main --> json["gfc.io.json"]
    cli --> app["gfc.app"] & engine["gfc.engine"]
```

## Flow diagram

```mermaid
flowchart LR
    argv[/"argv"/] -- "parseArguments" --> command{"Command"}
    command -- "help / version" --> text[/"stdout"/]
    command -- "validate / evaluate" --> inspect["inspect<br/>app::load · engine::evaluate"] --> findings[/"Findings"/]
    findings -- "--format text" --> tree["textReport<br/>diagnostics → stderr, results → stdout"]
    findings -- "--format json" --> document["documentReport<br/>encodeReport · data::Format → stdout"]
    tree --> exit(["exit code"])
    document --> exit
```
