# gfc.io.json

The JSON file format: translates between JSON text and `data::Value` (ARC-008). It satisfies the
`data::FormatImplementation` concept, so front-ends add it to their `FormatSet`; no other module
knows about JSON. nlohmann/json is linked privately. Member order is kept (`ordered_json`), integral
numbers are written without fraction, and nesting deeper than 128 levels is rejected.

## Component diagram

```mermaid
flowchart TB
    json["gfc.io.json (gfc_io_json)<br/>Json · format()"] --> data["gfc.data"]
    json -. private .-> nlohmann[("nlohmann/json")]
    cli["gfc.cli main.cpp<br/>(composition root)"] --> json
```

## Flow diagram

```mermaid
flowchart LR
    text[/"JSON text"/] -- "parse (depth ≤ 128)" --> nl["nlohmann::ordered_json"]
    nl -- "toValue" --> value["data::Value"]
    nl -- "syntax error" --> diag["core::Diagnostic<br/>file:line:column"]
    value -- "toJson" --> nl2["nlohmann::ordered_json"] -- "dump(2)" --> out[/"JSON text"/]
```
