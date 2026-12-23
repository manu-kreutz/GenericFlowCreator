# gfc.io.json

The JSON file format: translates between JSON text and `data::Value` (ARC-008). It satisfies the
`data::FormatImplementation` concept, so front-ends add it to their `FormatSet`; no other module
knows about JSON. nlohmann/json is linked privately. Member order is kept (`ordered_json`), integral
numbers are written without fraction, and nesting deeper than 128 levels is rejected.

Reading builds the `data::Value` directly while nlohmann/json parses the text (its SAX interface): the
`TreeBuilder` receives every value and key, and stops at a duplicate key or at too deep nesting. A large
file is therefore held in memory once, not twice, and the time to read it grows with its size.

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
    text[/"JSON text"/] -- "sax_parse" --> builder["TreeBuilder<br/>depth ≤ 128, unique keys"]
    builder --> value["data::Value"]
    builder -- "syntax error, duplicate key, too deep" --> diag["core::Diagnostic<br/>file:line:column"]
    value -- "toJson" --> nl2["nlohmann::ordered_json"] -- "dump(2)" --> out[/"JSON text"/]
```
