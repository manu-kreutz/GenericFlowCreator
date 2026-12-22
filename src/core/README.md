# gfc.core

Foundation of all other modules. It contains what every layer needs and nothing domain specific:
located diagnostics, lookups that return optional references instead of pointers (LNG-011), number
parsing on string views, strong types, the logger, environment access, safe file replacement and build
information.
`gfc.core` depends on no other GFC module; spdlog is linked privately.

| Partition | Purpose |
|-----------|---------|
| `:diagnostics` | `Severity`, `Location` (file, JSON pointer, column), `Diagnostic`, `format` |
| `:lookup` | `OptionalRef<T>`, `findFirst`, `findFirstIf`, `alternative`, `indexed` |
| `:text` | `parseNumber`, `parseWholeNumber`, `prefixLength`, `suffixLength` |
| `:strong_type` | `StrongType<T, Tag>` for type-safe ids |
| `:logger` | `gfc::log::info/warn/error` with call-site capture (spdlog) |
| `:environment` | reading and setting environment variables |
| `:files` | `replaceFile`: writes a file completely or not at all |
| `:timestamp`, `:build_info` | time stamps, project name and version |
| `include/gfc/contracts.hpp` | `GFC_PRE`, `GFC_POST`, `GFC_ASSERT` (C++26 contracts) |

## Component diagram

```mermaid
flowchart TB
    subgraph core["gfc.core (gfc_core)"]
        diagnostics[":diagnostics"]
        lookup[":lookup"]
        text[":text"]
        strong[":strong_type"]
        logger[":logger"]
        environment[":environment"]
        files[":files"]
        info[":timestamp · :build_info"]
        contracts["contracts.hpp"]
    end
    users["gfc.units · gfc.data · gfc.expr · gfc.model · gfc.engine · gfc.app · front-ends"] --> core
    logger -.private.-> spdlog[("spdlog")]
```

## Flow diagram

How a value is looked up and how an error travels to the user:

```mermaid
flowchart LR
    range["container or view<br/>(e.g. catalog.libraries)"] -- "findFirst(range, id, &T::id)" --> ref{"OptionalRef&lt;T&gt;"}
    ref -- "has value" --> use["use right away<br/>(never stored)"]
    ref -- "std::nullopt" --> error["core::error(location, message)"]
    error --> diagnostics["Diagnostics"] --> format["core::format<br/>file:/json/pointer:column: error: message"] --> user(["CLI / GUI"])
```
