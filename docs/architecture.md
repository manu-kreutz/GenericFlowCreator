# GenericFlowCreator (GFC) – Architecture

> **Status:** Draft v0.1 · Traces to [requirements.md](requirements.md) (Draft v0.5).
> Decisions marked **(ADR)** get their own record under `docs/adr/` (DOC-004) once accepted.

## 1. Goal and first use case

GFC lets users assemble **flows** out of **nodes** whose pins carry physical quantities. Node types are
not compiled into the application: they are described in JSON files and collected into **libraries**.
The application checks every connection for physical compatibility and evaluates formulas that are
also defined in JSON, so problems become visible while the flow is being built (GEN-001…003).

The first use case is the **power plan of a festival**:

```
 Generator 250 kVA ── Main distributor 125 A ──┬── Sub-distributor 63 A (stage) ──┬── Sound system  3 × 6 kW
                                               │                                   └── Lighting      3 × 4 kW
                                               └── Sub-distributor 32 A (food) ──┬── Food stand A  3 × 2 kW
                                                                                  ├── Food stand B  1 × 3 kW (L2)
                                                                                  └── Coffee bar    1 × 2.5 kW (L1)
```

The user drags consumers, distributors, cables and supplies from the library onto the canvas and
connects them. GFC then shows on every node and on the supply:

- the load per phase (L1/L2/L3), the current per phase and the apparent power,
- whether a breaker, socket, cable or generator is overloaded,
- the phase imbalance, i.e. whether one phase carries too many consumers,
- later, optionally: voltage drop over cable length, simultaneity factors, energy per day.

Nothing in this list is specific to electricity. The same engine shall later serve water supply,
data networks or any other domain that can be described as typed nodes with formulas.

## 2. Concepts

| Term | Meaning | Defined in |
|------|---------|------------|
| **Base dimension** | One of the SI base dimensions (length, mass, time, current, temperature, amount, luminous intensity). Fixed. | C++ (`gfc.core:units`) |
| **Quantity kind** | A physical meaning with a dimension, e.g. `voltage`, `active_power`, `apparent_power`. Two kinds can share a dimension (W and VA are both kg·m²·s⁻³) and still must not be mixed. | C++ catalogue, JSON may add derived kinds |
| **Unit** | A named scale of a quantity kind, e.g. `V`, `kW`, `kVA`, `mm²`. | C++ catalogue, JSON may add scaled units |
| **Pin type** | A named record of quantity fields that travels over a link, e.g. `ac3_demand` = active power and power factor per phase. Pin types carry a *connector* tag (e.g. `CEE-32A-5p`) for mechanical compatibility. | JSON (library) |
| **Node type** | A template: parameters, pins, formulas and checks. Example: *food stand*, *sub-distributor 32 A*. | JSON (library) |
| **Library** | A versioned set of pin types, node types and unit extensions, e.g. `power.events`. | directory of JSON files |
| **Node** | An instance of a node type in a flow, with concrete parameter values. | flow file |
| **Link** | A connection from an output pin to an input pin. | flow file |
| **Flow** | The document the user edits and saves: nodes, links, layout, referenced libraries. | flow file (JSON) |
| **Diagnostic** | A located error, warning or info produced while loading, connecting or evaluating. | runtime |

## 3. Modules and dependencies

The module split follows ARC-001…008. `core` knows neither JSON nor ImGui.

```
 gfc_gui (ImGui, GLFW, Vulkan)      gfc_cli                gfc_tests
        │                              │                       │
        └──────────────┬───────────────┴───────────────────────┘
                       ▼
             gfc_io_json (gfc.io.json)        ← translates JSON ⇄ core model, nothing else (ARC-008)
                       ▼
 gfc_core (gfc.core)
   :units      dimensions, quantity kinds, units, runtime Quantity, registry
   :model      PinType, NodeType, Library, Flow, Node, Link (plain value types)
   :expr       formula parser, dimension inference, evaluator
   :validate   loading checks (UNT-003), connection checks (UNT-004)
   :engine     evaluation order, incremental re-evaluation, results + diagnostics
   :logger, :environment, :strong_type, :timestamp, :build_info   (exist today)
```

Domain knowledge (electricity, phases, CEE connectors) lives **only in JSON libraries**, never in C++.
If a domain ever needs an algorithm that formulas cannot express (e.g. a meshed-network solver), it is
added as a *function* that formulas can call (§6.3), not as special-cased node types.

## 4. Units: compile-time catalogue, runtime values

### 4.1 The problem

mp-units checks dimensions **at compile time**: `quantity<si::volt>` and `quantity<si::ampere>` are
different C++ types. A JSON file is read **at runtime**. Its content cannot become a new C++ type.

### 4.2 What works: a compiled-in catalogue (registry)

All quantity kinds and units that GFC knows are listed once in C++, using mp-units:

```cpp
// gfc.core:units – the catalogue (sketch)
inline constexpr auto catalogue = std::tuple{
    kind<"voltage",        isq::voltage>        { units<"V", "kV", "mV">(si::volt) },
    kind<"current",        isq::electric_current>{ units<"A", "kA", "mA">(si::ampere) },
    kind<"active_power",   isq::active_power>   { units<"W", "kW", "MW">(si::watt) },
    kind<"apparent_power", isq::apparent_power> { units<"VA", "kVA">(si::volt * si::ampere) },
    kind<"length",         isq::length>         { units<"m", "km">(si::metre) },
    kind<"area",           isq::area>           { units<"mm2", "m2">(square(si::metre)) },
    // … extended by adding a line and recompiling
};
```

At compile time this catalogue is turned into a **runtime registry**: for every kind its name, its
dimension as exponents of the base dimensions and its parent kind; for every unit its symbol and its
exact scale factor relative to the SI unit. mp-units computes all of these values, so they cannot
disagree with the library (UNT-004, UNT-005). A unit test asserts the round trip for every entry.

When a JSON file says `"unit": "kW"`, the parser looks the symbol up in this registry. Unknown
symbols and wrong kinds are rejected with file and JSON pointer (UNT-003).

So far this is exactly the "parser that knows all base units and maps JSON onto mp-units" idea, and
it is the right foundation: the catalogue is the library of known physics, users only write JSON.

### 4.3 What does not work: one mp-units type per runtime value

The registry tells *which* type a JSON value has, but the C++ program still needs **one** type to
store values whose kind is only known at runtime: in a node, in a link, in the result of a formula.
The obvious attempt is `std::variant<quantity<V>, quantity<A>, quantity<W>, …>`. It fails because:

- every formula operator needs a visitor over all N × N combinations, which explodes compile time;
- results such as `U * I`, `P / U`, `I * I * R` or `P * t / (U * A)` produce types that are not in
  the variant, and a user can always write one that is not;
- units added by a library in JSON cannot be variant alternatives at all.

### 4.4 Decision (ADR): runtime quantities, defined by mp-units

Values that cross the JSON / formula boundary use one runtime type:

```cpp
struct Dimension { std::array<std::int8_t, 7> exponent; };   // L M T I Θ N J
struct Quantity  {
    double   value;        // always stored in the coherent SI unit
    KindId   kind;         // from the registry: voltage, active_power, …
    // dimension is a property of the kind; it is checked on every operation
};
```

- Arithmetic on `Quantity` combines dimensions at runtime (`×` adds exponents, `÷` subtracts, `+`/`−`
  and comparisons require equal kinds). A mismatch is a diagnostic, not a crash.
- Conversions to and from display units use the scale factors that mp-units produced (4.2), never
  hand-written factors.
- Inside C++ code where the kind *is* known at compile time (tests, built-in functions, future native
  algorithms), values are converted into real `mp_units::quantity` types at the boundary and the
  computation stays fully compile-time checked. `Quantity` is the strong type that crosses module
  boundaries, so UNT-001 ("never plain doubles") still holds.
- Formulas are type-checked **once when a library is loaded** (dimension inference, §6.2), not only
  when they run. A wrong formula in a node type is reported before the user places the node.

Extending the physics therefore has two levels:

| Extension | How | Recompile? |
|-----------|-----|-----------|
| New unit of a known kind (`kWh`, `hp`) | JSON: symbol + factor + base unit | no |
| New kind built from known dimensions (`energy_price`, `cable_resistance_per_length`) | JSON: name + defining expression (`ohm / m`) | no |
| New base dimension (e.g. currency) or a kind with special mp-units semantics | C++ catalogue | yes |

### 4.5 Multi-phase and other structured values

Phases are not a physics concept, they are a **shape**: a field can be a vector over a named index set.

```json
{ "name": "P", "kind": "active_power", "over": "phases" }
```

This field holds three values, `P[L1]`, `P[L2]` and `P[L3]`.

Index sets (`phases = [L1, L2, L3]`) are declared in the library. Formulas can index them (`P[L2]`) and
reduce over them (`max(P) - min(P)`). This keeps the engine free of electrical knowledge.

## 5. JSON files

All JSON shapes get a JSON schema (DOC-005). `gfc-cli validate` checks syntax, schema and physics
(CLI-002). Every file carries a `"format"` version so files can be migrated later.

### 5.1 Library: pin types

```json
{
  "format": "gfc.library/1",
  "library": { "id": "power.events", "version": "0.1.0" },
  "index_sets": { "phases": ["L1", "L2", "L3"] },
  "units": [ { "symbol": "kWh", "factor": 3600000, "of": "J" } ],
  "pin_types": [
    {
      "id": "ac3",
      "description": "Three-phase AC supply / demand, 230/400 V",
      "fields": [
        { "name": "P",   "kind": "active_power", "over": "phases" },
        { "name": "cos", "kind": "dimensionless", "over": "phases" },
        { "name": "U",   "kind": "voltage" }
      ]
    }
  ]
}
```

### 5.2 Library: node types

```json
{
  "id": "consumer.three_phase",
  "title": "Three-phase consumer",
  "parameters": [
    { "name": "P_phase", "kind": "active_power",  "default": "2 kW" },
    { "name": "cos_phi", "kind": "dimensionless", "default": 0.95 }
  ],
  "pins": [
    { "name": "supply", "direction": "in", "type": "ac3", "connector": "CEE-16A-5p" }
  ],
  "outputs": {
    "supply.P[*]":   "P_phase",
    "supply.cos[*]": "cos_phi"
  }
}
```

```json
{
  "id": "distributor.sub_32a",
  "title": "Sub-distributor 32 A",
  "parameters": [
    { "name": "I_rated",     "kind": "current",       "default": "32 A" },
    { "name": "max_imbalance","kind": "active_power", "default": "3 kW" }
  ],
  "pins": [
    { "name": "in",  "direction": "out", "type": "ac3", "connector": "CEE-32A-5p" },
    { "name": "out", "direction": "in",  "type": "ac3", "connector": "CEE-16A-5p", "count": 6 }
  ],
  "outputs": {
    "in.P[p]": "sum(out[*].P[p])",
    "in.U":    "230 V"
  },
  "values": {
    "I[p]": "in.P[p] / (in.U * avg(out[*].cos[p]))"
  },
  "checks": [
    { "expr": "max(I) <= I_rated",              "severity": "error",
      "message": "Phase current {max(I)} exceeds rating {I_rated}" },
    { "expr": "max(in.P) - min(in.P) <= max_imbalance", "severity": "warning",
      "message": "Phase imbalance {max(in.P) - min(in.P)}" }
  ]
}
```

Notes on the example:

- **Demand flows upstream.** In the power domain the consumer *produces* its demand on the pin that
  physically receives power, so pin `direction` describes the data flow, not the energy flow. A
  library chooses its convention; the engine only needs a directed graph.
- `out` with `"count": 6` creates six pins; `out[*]` addresses all of them, unconnected ones yield the
  neutral element (0 W for `sum`).
- A single-phase consumer has a parameter `phase` (`L1`/`L2`/`L3`) and writes its power into that
  component only, so moving it to another phase is one parameter change in the GUI.

### 5.3 Flow file (what the user saves)

```json
{
  "format": "gfc.flow/1",
  "libraries": [ { "id": "power.events", "version": "^0.1" } ],
  "nodes": [
    { "id": "n1", "type": "supply.generator", "params": { "S_rated": "250 kVA" } },
    { "id": "n7", "type": "consumer.three_phase", "params": { "P_phase": "2 kW" }, "label": "Food stand A" }
  ],
  "links": [ { "from": "n7.supply", "to": "n4.out[0]" } ],
  "layout": { "n1": { "x": 40, "y": 120 }, "n7": { "x": 620, "y": 300 } }
}
```

- Nodes reference node types by library id and version. Only parameter values that differ from the
  defaults are stored, so library updates propagate.
- `layout` is GUI data. `core` keeps it opaque so the CLI can evaluate a flow without a GUI (CLI-006).
- Results are never stored. They are recomputed when the flow is loaded.

## 6. Formulas

### 6.1 Language

A small expression language, deliberately not Turing-complete:

- literals with units (`2 kW`, `230 V`, `0.95`), parameters, pin fields (`in.P[L1]`), named values
- `+ - * / ^`, comparisons, `and or not`, `if(c, a, b)`
- reductions over index sets and pin groups: `sum`, `min`, `max`, `avg`, `count`
- functions: `sqrt`, `abs`, …, and registered native functions (§3)

**(ADR)** GFC implements its own parser instead of embedding muparser or ExprTk: the parser must
infer dimensions and kinds, report errors with exact source positions, and be fuzzed (TST-004).
A recursive-descent parser for this grammar is small and has no dependency.

### 6.2 Checking when a library is loaded

Every expression is parsed into a typed syntax tree. The checker infers the kind of each
sub-expression from the registry and rejects, with JSON pointer and column:

- `+`, `−`, comparisons between different kinds (`2 kW + 3 kVA`),
- assignments whose kind does not match the target field,
- references to unknown parameters, pins, fields or index names,
- cycles between `values` of one node type.

### 6.3 Evaluation

- The flow graph must be **acyclic** (v1). Cycles are rejected when the user tries to create the link.
- The engine evaluates nodes in topological order, from the leaves (consumers) to the root (supply).
- When one parameter or link changes, only the affected node and its downstream path are recomputed,
  so the GUI updates on every edit.
- Each node gets a result record (field values, named values, check outcomes) plus diagnostics.
  The GUI renders them; the CLI prints them.

## 7. Checks at the three moments

| Moment | What is checked | Result |
|--------|-----------------|--------|
| **Loading a library** | schema, unknown units/kinds, formula dimensions (UNT-003) | library rejected or node type disabled, located diagnostic |
| **Connecting two pins** | same pin type (or registered conversion), compatible connector, no cycle (UNT-004, GUI-004) | link refused, reason shown at the pin |
| **Evaluating** | `checks` of every node: overload, imbalance, … | link allowed, node marked red/yellow, message with values |

The difference matters: a 16 A plug on a 32 A socket is a *type* error and cannot be connected; five
food stands on L1 is a *rule* violation the user must be able to build and then see.

## 8. Errors

- Everything fallible returns `std::expected<T, Diagnostics>` (LNG-006). Exceptions only at module
  boundaries towards third-party code (nlohmann/json).
- A `Diagnostic` holds severity, a source location (file + JSON pointer + column for formulas, or
  node/pin id for runtime), a message and the values involved.
- Invalid input never crashes the program (GUI-006). Contracts (LNG-003) guard programming errors,
  not user input.

## 9. Testing focus

- `:units`: registry round trip against mp-units for every catalogue entry, dimension arithmetic.
- `:expr`: parser and checker unit tests and a fuzz target (formula strings).
- `:engine`: the festival flow of §1 as a golden test (expected currents, warnings).
- `gfc.io.json`: fuzz targets for library and flow files; schema conformity of all shipped libraries.
- System test: `gfc-cli validate` and `gfc-cli evaluate` on the shipped example libraries and flows.

## 10. Roadmap

1. `:units`: catalogue, registry, `Quantity`, unit parsing (`"2.5 kW"`).
2. `:model` + `gfc.io.json`: load libraries and flows, `gfc-cli validate`.
3. `:expr`: parser, checker, evaluator.
4. `:engine`: evaluation and checks, `gfc-cli evaluate` printing the result tree.
5. Library `power.events` with the festival example.
6. GUI node editor on top of the same model.

## 11. Impact on the requirements

| ID | Change |
|----|--------|
| UNT-001 | Clarify: mp-units defines the units and is used where kinds are known at compile time; values whose kind is only known at runtime use `gfc::core::Quantity` (4.4). |
| UNT-002 | Clarify: JSON maps to a kind in the compile-time-generated registry, not to a C++ type. |
| UNT-004 | Unchanged in meaning: conversion factors come from mp-units, at compile time. |
| GEN-002 | New units and derived kinds can be added in JSON without recompiling (4.4). |
| new | Formula language and its load-time checking (§6), structured fields over index sets (4.5), the three check moments (§7). |

## 12. Open points

| # | Topic |
|---|-------|
| A-1 | Offset units (°C, °F): does the runtime `Quantity` need affine points, or are temperatures out of scope for v1? |
| A-2 | Should pin types allow registered conversions (e.g. `ac3` → `ac1` with phase selection) or is that always a dedicated adapter node? |
| A-3 | Library versioning: how a flow behaves when a referenced node type changes incompatibly. |
| A-4 | Cyclic flows (feedback loops) in later domains: iterative solver or forbidden. |
| A-5 | Whether checks may also be defined on the flow itself (e.g. "total ≤ grid connection") or only in node types. |
