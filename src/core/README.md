# gfc.core

Foundation of all other modules. It contains what every layer needs and nothing domain specific:
located diagnostics, lookups that return optional references instead of pointers (LNG-011), number
parsing on string views, versions, strong types, the logger, environment access, safe file replacement and build
information.
`gfc.core` depends on no other GFC module; spdlog is linked privately.

| Partition | Purpose |
|-----------|---------|
| `:diagnostics` | `Severity`, `Location` (file, JSON pointer, column), `Diagnostic`, `format` |
| `:lookup` | `OptionalRef<T>`, `findFirst`, `findFirstIf`, `alternative`, `indexed`; `PositionIndex` for many lookups in one list |
| `:text` | `parseNumber`, `parseWholeNumber`, `prefixLength`, `suffixLength` |
| `:version` | `Version`, `parseVersion`, `isCompatible`: Semantic Versioning, e.g. for libraries |
| `:strong_type` | `StrongType<T, Tag>` for type-safe ids |
| `:logger` | `gfc::log::info/warn/error` with call-site capture (spdlog); see below for where the log is written |
| `:environment` | reading and setting environment variables |
| `:files` | `replaceFile`: writes a file completely or not at all; `FileLock`: tells running programs apart, released even after a crash |
| `:timestamp`, `:build_info` | time stamps, project name and version |
| `include/gfc/contracts.hpp` | `GFC_PRE`, `GFC_POST`, `GFC_ASSERT` (C++26 contracts) |
| `include/gfc/windows.hpp` | `windows.h` without the macros and declarations that clash with GFC's code; empty on other systems |
| `contract_violation_handler.cpp` | reports a violated contract; only for Windows on ARM64, where the linker does not find that of libstdc++ (D-38) |

## Where the log is written

The first of these that is set: `$GFC_LOG_PATH` (a directory ending in `/`, or a file), the CMake option
`GFC_LOG_PATH`, and the folder `GenericFlowCreator/log/` below `$XDG_STATE_HOME`, `%LOCALAPPDATA%` or
`$HOME/.local/state`. If the file cannot be written, the log goes to the error output, so a missing log never
stops the application.

## Component diagram

```mermaid
flowchart TB
    subgraph core["gfc.core (gfc_core)"]
        diagnostics[":diagnostics"]
        lookup[":lookup"]
        text[":text"]
        version[":version"]
        version --> text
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
