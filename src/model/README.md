# gfc.model

The domain model as plain values: libraries with pin types, node types and link types (`Catalog`),
flows with nodes, links and checks (`Flow`; a link may have a type with its own parameters, e.g. a cable), and the edit operations that turn one flow into the next. Decoders read
`data::Value` trees, reject unknown members and collect every error with its location. Loading a
flow and interactive editing add nodes and links with the same `FlowBuilder`, so a loaded flow obeys the same
rules. The operations that add a node or give a link a type also add the library of the type to
`Flow::libraries`.

| Partition | Purpose |
|-----------|---------|
| `:definitions` | `PinType`, `Parameter`, `PinDeclaration`, `NodeType`, `LinkType`, `Library`, `Catalog` |
| `:flow` | `Node`, `PinRef`, `Link`, `FlowCheck`, `Flow`; `IndexedNodes` for many lookups |
| `:flow_checks` | `compileCheck`, `checkErrors`: the checks of a flow, compiled for the nodes it has now |
| `:edit` | `FlowBuilder`, `addNode`, `removeNodes`, `setParameter`, `connect`, `disconnect`, `setLinkType`, `setLinkParameter`, `fittingLinkTypes`, `linkName`, `evaluationOrder`, `cycleClosingLinks` |
| `:reader` | `ObjectReader`: typed member access with collected diagnostics |
| `:rules` | what checks in libraries and flows have in common: their members, conditions and messages |
| `:library_reference` | `LibraryReference`: a library named by a document, by id or by id and version |
| `:library_io` | `addLibrary`: decodes `gfc.library/1`, checks what it requires and compiles every formula; `requiredLibraries` |
| `:flow_io` | `decodeFlow`, `encodeFlow`, `versionWarnings`, `namedLibraries` for `gfc.flow/1` |

## Component diagram

```mermaid
flowchart TB
    subgraph model["gfc.model (gfc_model)"]
        definitions[":definitions"]
        flow[":flow"]
        edit[":edit"]
        reader[":reader"]
        libio[":library_io"]
        reference[":library_reference"]
        flowio[":flow_io"]
        rules[":rules"]
        flowchecks[":flow_checks"]
        edit --> definitions & flow
        libio --> rules & reference
        flowio --> rules & edit & reference
        reference --> reader & definitions
        flowchecks --> rules & flow
        rules --> reader & definitions
    end
    model --> expr["gfc.expr"] & data["gfc.data"]
    engine["gfc.engine · gfc.app"] --> model
```

## Flow diagram

```mermaid
flowchart TB
    lib[/"data::Value (library)"/] -- "addLibrary(Catalog, doc)" --> catalog["Catalog"]
    lib -- "errors" --> diag["Diagnostics<br/>file:/pointer:column"]
    doc[/"data::Value (flow)"/] -- "decodeFlow(Catalog, doc)" --> flow["Flow"]
    catalog --> flow
    flow -- "addNode · connect · setParameter<br/>setLinkType · setLinkParameter" --> next["new Flow"]
    next -- "refused" --> reason["reason (string)"]
    next -- "encodeFlow" --> out[/"data::Value"/]
```
