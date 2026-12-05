# gfc.data

The format-neutral document tree and the file-format abstraction (ARC-008). Every file format is
translated into `data::Value`; `gfc.model` validates only this tree, so validation is identical for
every format. A format is any type that satisfies the `FormatImplementation` concept; `Format` stores
it as a regular value (type erasure) and `FormatSet` picks one by file extension.

| Partition | Purpose |
|-----------|---------|
| `:value` | `Value` (null, bool, number, string, array, object with ordered members) |
| `:format` | `FormatImplementation` concept, `Format`, `FormatSet` |

## Component diagram

```mermaid
flowchart TB
    subgraph data["gfc.data (gfc_data)"]
        value[":value"]
        format[":format"]
        format --> value
    end
    data --> core["gfc.core"]
    json["gfc.io.json"] -- "implements FormatImplementation" --> data
    model["gfc.model · gfc.app"] --> data
```

## Flow diagram

```mermaid
flowchart LR
    path[/"festival.json"/] -- "FormatSet::forPath" --> format["Format (JSON)"]
    text[/"file text"/] -- "Format::parse" --> value["data::Value"]
    format --> value
    value -- "decoded by gfc.model" --> model["Catalog / Flow"]
    model -- "encoded by gfc.model" --> value2["data::Value"] -- "Format::write" --> out[/"file text"/]
```
