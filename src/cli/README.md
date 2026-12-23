# gfc.cli

The command-line front-end (§6 of the requirements). `gfc-cli validate PATH...` loads libraries and
flows and reports every error; `gfc-cli evaluate PATH...` additionally evaluates every flow and prints
values, outputs and failed checks as a tree. The first 32 levels of the tree are indented; deeper nodes show
their level as a number (`[level 33] …`), so the output of a long chain stays small. The logic lives in the testable module `gfc.cli`
(`gfc_cli_lib`); `main.cpp` is the composition root that injects the file formats.

| Exit code | Meaning |
|-----------|---------|
| 0 | success (warnings allowed) |
| 1 | errors in the files or failed checks with severity error |
| 2 | usage error |

## Component diagram

```mermaid
flowchart TB
    main["main.cpp<br/>FormatSet{ io::json::format() }"] --> cli["gfc.cli (gfc_cli_lib)<br/>parseArguments · run · runMain"]
    main --> json["gfc.io.json"]
    cli --> app["gfc.app"] & engine["gfc.engine"]
```

## Flow diagram

```mermaid
flowchart LR
    argv[/"argv"/] -- "parseArguments" --> command{"Command"}
    command -- "help / version" --> text[/"stdout"/]
    command -- "validate" --> load["app::load"] --> report["diagnostics → stderr"]
    command -- "evaluate" --> load2["app::load"] --> eval["engine::evaluate"] --> tree["printEvaluation → stdout"]
    report --> exit(["exit code"])
    tree --> exit
```
