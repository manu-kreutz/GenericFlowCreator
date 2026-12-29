# GenericFlowCreator (GFC) – Architecture

> **Status:** Draft v0.4 · Traces to [requirements.md](requirements.md) (Draft v0.14).
> Describes the code as it is; change this document together with the code. All diagrams are
> [Mermaid](https://mermaid.js.org) (DOC-007); they render on GitHub and in the Sphinx documentation.

## 1. Goal and first use case

GFC lets users assemble **flows** from **nodes** whose pins carry physical quantities. Node types
are not compiled into the application. They are described in JSON files and collected into
**libraries**. GFC checks every connection for physical compatibility and evaluates formulas that are
also defined in JSON, so problems become visible while the flow is being built (GEN-001…003).

The first use case is the **power plan of a festival** ([library](https://github.com/manu-kreutz/GenericFlowCreator/blob/main/examples/libraries/power.events.json),
[flow](https://github.com/manu-kreutz/GenericFlowCreator/blob/main/examples/flows/festival.json)):

```mermaid
flowchart RL
    sound["Sound system<br/>3 × 3 kW"] --> stage["Stage distributor<br/>32 A"]
    light["Lighting<br/>3 × 2 kW"] --> stage
    standA["Food stand A<br/>3 × 2 kW"] --> food["Food court<br/>32 A"]
    standB["Food stand B<br/>3 kW on L2"] --> food
    coffee["Coffee bar<br/>2.5 kW on L1"] --> food
    cooling["Cooling<br/>1.5 kW on L1"] --> food
    stage --> main["Main distributor<br/>125 A"]
    food --> main
    main --> gen["Generator<br/>100 kVA"]
```

Arrows show the **data flow**: every consumer publishes its demand, and each distributor and the
generator add up what arrives at their outlets. `gfc-cli evaluate examples` prints the load per
phase, the current per phase, the generator load and every failed check. Here it reports the phase
imbalance of the food court as a warning.

Not all loads run at full power at the same time. Every node that adds up loads (distributors and the generator)
therefore has a **simultaneity factor** `f_simultaneity`: demand = factor × connected load, but at least the largest
load on one of its outlets, because that one can run on its own. The factors of several levels multiply. The
default 1 plans with everything at once. Currents, ratings and the cable that feeds a distributor use the demand;
the imbalance is judged on the connected load.

Nothing in the C++ code knows about electricity. Phases, connectors, ratings and the rules all live in
the library `power.events.json`. Other domains (water, data networks, …) get their own libraries.

## 2. Design principles

| Principle | How the code follows it |
|-----------|-------------------------|
| **Modular, one-directional dependencies** (ARC-001) | Every layer is its own CMake target and C++ module; a module only imports modules below it (§3). |
| **Exchangeable components** (ARC-004, ARC-008) | File formats, front-ends and the unit catalogue are behind value-type interfaces (§4). |
| **Value semantics** (ARC-007, LNG-002) | All model types are regular: copyable, comparable, no shared ownership. Edits return a new `Flow`. Polymorphism uses `std::variant`, concepts and type erasure (`data::Format`), never inheritance. |
| **Errors are values** (LNG-006) | Fallible functions return `std::expected`. Every error carries a location (file, JSON pointer, formula column). Exceptions are only caught at the boundary to nlohmann/json. |
| **Bulletproof input handling** (GUI-006, TST-004) | Untrusted input (files, formulas, quantity strings, command lines) never reaches a contract or an unchecked operation. It has hard limits: file size, JSON depth, formula length and nesting, dimension exponents. Parsers and evaluators of trees work without unbounded recursion. Every input path has a fuzz target. |
| **Check early** (UNT-003) | Formulas are type-checked once, when a library is loaded. A wrong formula is reported before anyone places the node. Connections are checked when they are made. |
| **Contracts for programming errors** (LNG-003) | `GFC_PRE`/`GFC_POST`/`GFC_ASSERT` guard internal invariants. User input is validated before it can violate one. |
| **Ownership: values first** (LNG-011) | Values before smart pointers before raw pointers; no `new`/`delete`, no pointer or reference members. Lookups return `core::OptionalRef<T>` (`std::optional<const T&>`), a short-lived borrow like `std::string_view`. Helper objects (parser, checker, evaluator) own their inputs or receive them as parameters. The only raw pointers are at C interfaces (`std::getenv`, libFuzzer), each wrapped once. |
| **Modern C++** (LNG-012) | Ranges, views, `std::span` and `std::string_view` instead of index loops and pointer arithmetic: `core::findFirst`, `core::indexed`, `core::prefixLength`, `core::parseNumber`. |
| **Self-explaining code, complete API docs** (LNG-013, DOC-002) | Descriptive names instead of comments in function bodies. Every function, type and member, private ones included, has Doxygen documentation with `@param[in]`/`[out]`/`[in,out]`; the docs build fails otherwise. |

## 3. Modules

```mermaid
flowchart TB
    subgraph frontends["Front-ends (replaceable, ARC-004)"]
        cli["gfc.cli<br/>gfc-cli · composition root injects the file formats"]
        gui["gfc_gui<br/>GenericFlowCreator · node editor (src/gui)"]
    end
    app["gfc.app<br/>find · load · validate · save"]
    engine["gfc.engine<br/>evaluate a flow in data-flow order"]
    json["gfc.io.json<br/>JSON ⇄ data::Value"]
    subgraph model["gfc.model"]
        definitions[":definitions<br/>PinType · NodeType · Library · Catalog"]
        flow[":flow<br/>Node · Link · PinRef · Flow"]
        libio[":library_io<br/>data::Value → Catalog"]
        flowio[":flow_io<br/>data::Value ⇄ Flow"]
        edit[":edit<br/>Flow in → Flow out"]
    end
    subgraph expr["gfc.expr"]
        syntax[":syntax<br/>lexer · parser · flat AST"]
        types[":types<br/>Type · Scope · Value"]
        check[":check<br/>dimension & kind inference"]
        evaluate[":evaluate"]
    end
    subgraph units["gfc.units"]
        catalogue[":catalogue<br/>kinds & units verified by mp-units"]
        dimension[":dimension"]
        registry[":registry<br/>runtime Registry"]
        quantity[":quantity<br/>parse · format"]
    end
    data["gfc.data<br/>Value tree · Format (type erasure) · FormatSet"]
    core["gfc.core<br/>diagnostics · lookup · text · strong types · logger · environment"]
    mpunits[("mp-units")]
    nlohmann[("nlohmann/json")]

    cli --> app & engine & json
    gui --> app & engine & json
    app --> model
    engine --> model
    json --> data
    json -.private.-> nlohmann
    model --> expr & data
    expr --> units
    units --> core
    data --> core
    catalogue -.compile time.-> mpunits
```

| Module (target) | Responsibility | Depends on | Third-party |
|-----------------|----------------|------------|-------------|
| `gfc.core` (`gfc_core`) | Foundation: `Diagnostic`/`Location`, lookups returning `OptionalRef`, number parsing on string views, `StrongType`, logger, environment, build info | – | spdlog (private) |
| `gfc.units` (`gfc_units`) | Runtime type system of physical quantities, generated from the mp-units catalogue | core | mp-units |
| `gfc.data` (`gfc_data`) | Format-neutral document tree and the file-format abstraction | core | – |
| `gfc.expr` (`gfc_expr`) | Formula language: parse, check, evaluate | units | – |
| `gfc.model` (`gfc_model`) | Definitions, flows, decoding/encoding, edit operations | expr, data | – |
| `gfc.engine` (`gfc_engine`) | Evaluation of flows | model | – |
| `gfc.app` (`gfc_app`) | Use cases shared by front-ends: load, validate, save | model | – |
| `gfc.io.json` (`gfc_io_json`) | JSON format | data | nlohmann/json (private) |
| `gfc.cli` (`gfc_cli_lib`, `gfc-cli`) | Command-line front-end: text for people, a report document for scripts | app, engine | – |
| `gfc_gui` (`gfc.ui`, `gfc.editor`, `gfc.gui.settings`, `gfc.gui.app`, backends) | GUI front-end: node editor, panels, commands, settings (see `src/gui/README.md`) | app, engine, model, io.json | Dear ImGui (docking), GLFW, Vulkan (private to the backends and `gfc.gui.app`) |

Only `gfc.units` exposes a third-party library (mp-units) to its users, because quantities are the
domain (see the dependency rules in requirements §11). nlohmann/json and spdlog are private.

## 4. Exchange points

| What | Interface | Current implementation | To exchange or add |
|------|-----------|------------------------|--------------------|
| **File format** (ARC-008) | `data::FormatImplementation` concept, stored as `data::Format` (type-erased value) in a `data::FormatSet` | `io::json::Json` | Write a type with `name`, `extensions`, `parse`, `write`; add it to the `FormatSet` in the front-end's `main`. Nothing else changes, because validation happens on `data::Value`. |
| **Front-end** (ARC-004) | `gfc.app` + `gfc.engine` + `gfc.model` edit operations | `gfc-cli` | A new front-end calls the same functions. Undo/redo keeps the current `Flow` and what each edit changed. |
| **Units and kinds** (UNT-005) | `units::Registry` | Built-in catalogue (`:catalogue`) + `kinds`/`units` sections of libraries | New unit or derived kind: JSON. New base dimension or kind with special semantics: one line in the catalogue. |
| **Domain knowledge** | Libraries (`gfc.library/1`) | `power.events` | New JSON library; no code change. |
| **Formula functions** | Built-in function set in `gfc.expr` | `sum min max avg abs sqrt if positions` | Add a case to `:check` and `:evaluate` (pure functions over `Value`). |
| **GUI command** | `ui::Command<Target>` (presentation + type-erased action) in a `ui::CommandRegistry` | editor commands (`gfc.editor:commands`), application commands (`Workbench`) | Register a command; menus, shortcuts, the Shortcuts panel and the settings follow. |
| **GUI panel** | `Panel` concept, stored as `AnyPanel` | Flows, Problems, Library, Inspector, Canvas, Shortcuts | `EditorLayer::addPanel`; it gets a dock place, a View menu toggle and saved visibility. |
| **Flow edit in the GUI** | `FlowEdit` concept, applied by `Session::apply` / `Document::apply` | `PlaceNode`, `RemoveNodes`, `ConnectPins`, `DisconnectPin`, `SetParameter` | A value type with `apply(catalog, flow)`; undo, re-evaluation and refusal reasons come for free. |

## 5. Units: mp-units at compile time, safe runtime values

### 5.1 Two levels

A JSON file is read at runtime, but mp-units checks dimensions at compile time. GFC therefore uses two
levels that are tied together:

```mermaid
flowchart LR
    subgraph compile["Compile time (C++)"]
        kindDef["KindDefinition<br/>voltage = checkedDimension&lt;isq::voltage, 2,1,-3,-1&gt;"]
        unitDef["UnitDefinition<br/>kV = checkedFactor&lt;isq::voltage, kilo&lt;volt&gt;, volt&gt;"]
        mp[("mp-units")]
        mp -- "static_assert: exponents match" --> kindDef
        mp -- "factor computed, unit must fit" --> unitDef
    end
    subgraph run["Runtime (definition files, formulas)"]
        registry["units::Registry<br/>kinds · units (value type)"]
        libs["kinds / units of libraries"]
        quantity["units::Quantity<br/>SI value · Dimension · optional KindId"]
        type["expr::Type<br/>category · Dimension · kind · index set"]
    end
    kindDef -- "Registry::builtin()" --> registry
    unitDef -- "Registry::builtin()" --> registry
    libs -- "addKind / addUnit" --> registry
    registry -- "parseQuantity" --> quantity
    registry -- "check" --> type
```

- **The catalogue is the compile-time type system.** It lists every base dimension, quantity kind and
  unit once. Every dimension is checked with a `static_assert` against mp-units. Every conversion
  factor is computed by mp-units. A unit that does not fit its quantity specification does not
  compile. The runtime registry is generated from this catalogue, so it cannot disagree with mp-units
  (UNT-001, UNT-002, UNT-004).
- **Runtime values are safe because they carry their type.** A `Quantity` stores its value in coherent
  SI units together with its dimension and kind. Every operation checks them: `2 kW + 3 kVA` and
  `P + U` are rejected. The checker does this **once, when a library is loaded**: it infers the type of
  every sub-expression, so a node type with a wrong formula never becomes usable. The evaluator then
  only computes numbers.
- **Why not one mp-units type per value?** A variant of all mp-units quantity types fails. Every
  operator would need N × N cases, and results such as `P / U` or `I² · R` are types outside the
  variant. Units added by a library could never be alternatives at all.

### 5.2 Kind rules

| Expression | Result |
|------------|--------|
| `a + b`, `a - b`, comparisons, `if` branches | same dimension required; named kinds must be equal (power ≠ apparent power). Comparisons treat values within 1e-9 of each other (relative) as equal |
| `a * b`, `a / b`, `a ^ n`, `sqrt(a)` | new dimension, **unnamed** kind; scaling by a plain number keeps the kind (`2 * P` is still power) |
| assigning to a field, parameter or declared value | same dimension; the source kind must be unnamed or equal |

A single unit symbol gives a literal its kind (`2 kVA` is apparent power). Compound units give an
unnamed quantity (`3 m/s`).

### 5.3 Shapes

A value is a scalar or a vector over an **index set** declared in a library, e.g.
`phases = [L1, L2, L3]`. Operations work element by element and broadcast scalars. `P[L2]` selects an
element, `sum(P)` reduces a vector, and `positions(phases)` is `[1, 2, 3]`. This is how three phases
work without any electrical code in GFC.

## 6. Data flow through the system

```mermaid
flowchart TB
    files[/"files and directories"/] --> load["app::load"]
    load --> parse["Format::parse"] --> value["data::Value"]
    value -- "format: gfc.library/1" --> addLibrary["model::addLibrary(Catalog, doc) → Catalog<br/>schema · units · kinds · index sets · pin types<br/>every formula parsed and checked"]
    value -- "format: gfc.flow/1" --> decodeFlow["model::decodeFlow(Catalog, doc) → Flow<br/>FlowBuilder: same rules as edits"]
    addLibrary --> decodeFlow
    decodeFlow --> edits["edits: addNode · connect · setParameter · removeNodes<br/>setLinkType · setLinkParameter<br/>(Flow → Flow)"]
    edits --> evaluateFlow["engine::evaluate(Catalog, Flow) → Evaluation<br/>topological order · per node: values → outputs → checks<br/>then per typed link: values → caption → checks<br/>then the checks of the flow"]
    evaluateFlow --> show["front-end: print (CLI) · colour nodes (GUI)"]
    edits --> save["app::saveFlow"]
```

The model is made of plain value types:

```mermaid
classDiagram
    class Catalog {
        Registry registry
        map index_sets
        vector~Library~ libraries
        findNodeType(id) OptionalRef~NodeType~
        findPinType(id) OptionalRef~PinType~
        findLinkType(id) OptionalRef~LinkType~
    }
    class Library {
        string id
        string version
        vector~PinType~ pin_types
        vector~NodeType~ node_types
        vector~LinkType~ link_types
    }
    class NodeType {
        string id
        vector~Parameter~ parameters
        vector~PinDeclaration~ pins
        vector~Definition~ values
        vector~Definition~ outputs
        vector~Check~ checks
    }
    class PinType {
        string id
        vector~Field~ fields
    }
    class LinkType {
        string id
        string carries
        optional~LinkConnectors~ connectors
        vector~Parameter~ parameters
        vector~Definition~ values
        vector~Check~ checks
        caption
    }
    class Flow {
        vector~string~ libraries
        vector~Node~ nodes
        vector~Link~ links
        vector~FlowCheck~ checks
        data::Value layout
        findNode(id) OptionalRef~Node~
    }
    class Node {
        string id
        string type
        map parameters
    }
    class Link {
        PinRef from
        PinRef to
        string type
        string label
        map parameters
    }
    Catalog *-- Library
    Library *-- PinType
    Library *-- NodeType
    Library *-- LinkType
    Flow *-- Node
    Flow *-- Link
    Node ..> NodeType : type id
    Link ..> Node : pin references
    Link ..> LinkType : type id (optional)
```

`Catalog`, `Flow` and `Evaluation` are plain values. A front-end can keep old versions (undo), compare
them, or evaluate in the background on a copy.

## 7. Checks at four moments

| Moment | What is checked | Result |
|--------|-----------------|--------|
| **Loading a library** | schema, required libraries and their versions, unknown units/kinds, every formula's dimensions and kinds, every output field defined | library rejected with located errors (`file:/json/pointer:column`) |
| **Loading a flow** | libraries loaded and their versions, node and link types, parameters, links | flow rejected with located errors; another version of a library is only a warning (GEN-007) |
| **Connecting two pins** | output → input, equal pin types, matching connector tags (or the connectors of the link's type), a link type that carries the pins' type and accepts the link's parameters, each pin linked at most once, no cycle | link refused with the reason |
| **Evaluating** | the `checks` of every node (overload, imbalance, …) and of every typed link (cable ampacity, voltage drop, …), the `checks` of the flow itself (total ≤ grid connection), division by zero, unconnected inputs | node or link marked with failed checks or errors; the rest of the flow is still evaluated |

A 32 A plug cannot be connected to a 16 A outlet: that is a type error. Five food stands on L1 is a
rule violation that the user must be able to build and then see.

## 8. File formats

All documents carry a `format` tag. The decoder is the reference, and it rejects unknown members. Names,
values and layout follow the [JSON rulebook](json_rules.md) (DOC-009).

Both formats have a JSON schema (DOC-005), with which an editor completes members, explains them and marks
mistakes while typing:

| Format | Schema |
|--------|--------|
| `gfc.library/1` | <https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.library-1.schema.json> |
| `gfc.flow/1` | <https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.flow-1.schema.json> |

A schema checks the structure only. Units, formulas, references and duplicate keys need `gfc-cli validate`. A
system test compares the schemas with the decoder, so that they cannot drift apart (D-26).

`gfc-cli --format json` writes a third format, the report `gfc.report/1` with its own
[schema](https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.report-1.schema.json) (CLI-004, D-28). It
holds all diagnostics and results, with exact values in SI units; `src/cli/README.md` has an example.

### 8.1 Library (`gfc.library/1`)

```json
{
  "format": "gfc.library/1",
  "library": { "id": "power.events", "version": "0.2.0", "description": "Power distribution for events" },
  "index_sets": { "phases": ["L1", "L2", "L3"] },
  "kinds": [ { "name": "resistance_per_length", "unit": "ohm/m" } ],
  "units": [ { "symbol": "ohm_per_km", "equals": "0.001 ohm/m", "kind": "resistance_per_length" } ],
  "pin_types": [
    { "id": "ac3", "fields": [ { "name": "P", "kind": "power", "over": "phases" },
                               { "name": "S", "kind": "apparent_power", "over": "phases" } ] }
  ],
  "node_types": [
    {
      "id": "distributor.sub_32a",
      "parameters": [ { "name": "I_rated", "kind": "current", "default": "32 A" },
                      { "name": "U_phase", "kind": "voltage", "default": "230 V" } ],
      "pins": [ { "name": "supply", "direction": "output", "type": "ac3", "connector": "cee32" },
                { "name": "outlets", "direction": "input", "type": "ac3", "connector": "cee16", "count": 6 } ],
      "values": [ { "name": "S", "formula": "sum(outlets[*].S)" },
                  { "name": "I", "kind": "current", "formula": "S / U_phase" } ],
      "outputs": { "supply.P": "sum(outlets[*].P)", "supply.S": "S" },
      "checks": [ { "condition": "max(I) <= I_rated", "severity": "error",
                    "message": "phase current {max(I)} exceeds the rating of {I_rated}" } ]
    }
  ],
  "link_types": [
    {
      "id": "cable.h07rn_f", "title": "H07RN-F", "carries": "ac3",
      "parameters": [ { "name": "length", "kind": "length", "default": "25 m" },
                      { "name": "R_20", "kind": "resistance_per_length", "default": "4.95 ohm/km" },
                      { "name": "I_z", "kind": "current", "default": "34 A" },
                      { "name": "U_phase", "kind": "voltage", "default": "230 V" } ],
      "values": [ { "name": "R", "kind": "resistance", "formula": "R_20 * length" },
                  { "name": "I", "kind": "current", "formula": "S / U_phase" } ],
      "checks": [ { "condition": "max(I) <= I_z", "severity": "error",
                    "message": "phase current {max(I)} exceeds the current-carrying capacity of {I_z}" } ],
      "caption": "{length}",
      "variants": [ { "id": "cable.h07rn_f.5g4", "title": "H07RN-F 5G4", "connectors": { "from": "cee32", "to": "cee32" },
                      "defaults": { "R_20": "4.95 ohm/km", "I_z": "34 A" } } ]
    }
  ]
}
```

- `requires` lists other libraries whose index sets, kinds, units or pin types the library uses (GEN-007), e.g.
  `"requires": [{ "id": "power.events", "version": "0.2.0" }]`. GFC loads them first, whatever their files are called,
  and looks for them like for the libraries of a flow. A missing library, a version that does not fit and libraries that
  require each other are errors.
- Pin `direction` is the direction of the **data**. Each library chooses its convention; for power
  plans the demand flows from consumers to the supply.
- `values` are evaluated in order and may use parameters, input pin fields and earlier values.
  `outputs` must define every field of every output pin. `checks` may also use output fields.
- Input pin groups (`count`) are read with `pin[*].field`, which must be reduced with `sum`, `min`,
  `max` or `avg`, or with `pin[i].field`. Unconnected pins are skipped (`sum` of nothing is 0).
- `link_types` give links properties and rules of their own, e.g. a cable with its length and cross
  section. A link type `carries` one pin type; its formulas read its parameters, its earlier values and
  the fields that travel over the link by their bare names (`S`, `P`). It only checks: nothing that
  flows is changed. The optional `caption` is a message shown on the link (`"{length}"` → `50 m`).
  Optional `connectors` (`from`, `to`) replace the connector check of the two pins, e.g. a cable with a
  CEE 32 plug and coupler. `variants` define one type per standard size. The `id` of a
  variant is its full id, used as written (`cable.h07rn_f.5g4`); each variant inherits everything and
  overrides title, description, connectors and parameter `defaults`.

### 8.2 Flow (`gfc.flow/1`)

```json
{
  "format": "gfc.flow/1",
  "libraries": [{ "id": "power.events", "version": "0.2.0" }],
  "nodes": [ { "id": "coffee", "type": "consumer.single_phase", "label": "Coffee bar",
               "parameters": { "P": "2.5 kW", "phase": "1" } } ],
  "links": [ { "from": "coffee.supply", "to": "food.outlets[2]" },
             { "from": "food.supply", "to": "main.outlets[1]", "type": "cable.h07rn_f.5g4",
               "label": "Food court feed", "parameters": { "length": "75 m" } } ],
  "checks": [ { "condition": "sum(main.P) <= 40 kW", "severity": "error",
                "message": "the plan needs {sum(main.P)}, but the grid connection allows only 40 kW" } ],
  "layout": { }
}
```

A link without `type` is a plain connection. A typed link MAY have a `label` and `parameters` of its
type. Only parameters that differ from the defaults are stored, in the text the user typed. `layout` belongs
to the front-end and is kept unchanged. Results are never stored.

`libraries` names each library with the version the flow was made with (GEN-007). A saved flow has the version that was
loaded, because that one gave the results. The id alone is allowed, too: then there is nothing to compare.

`checks` are rules for the whole flow (GEN-006). Their formulas name a node by its id, then

- a parameter or a value of the node: `main.I_rated`, `main.P`, `main.P[L1]`,
- or a field of an output pin: `sound.supply.P`.

Several nodes are added with `+`: `sum(food.P) + sum(stage.P)`. An id is usable if it is a name in formulas:
letters, digits and `_`, no digit first. The flow stores the text of its checks and compiles it for the nodes it has
at each evaluation. A check that does not fit, e.g. because its node was deleted, is reported and kept; it does not
keep the flow from being opened (D-34).

### 8.3 Formula language

Literals with units (`2 kW`, `230 V`, `0.95`, `50 %`); names (`P_phase`, `supply.P`, `outlets[*].P`,
`outlets[2].P`; in the checks of a flow `main.P`, `sound.supply.P`); element access `P[L1]`; `+ - * /`, integer powers `^`; comparisons; `and or not`;
functions `sum min max avg abs sqrt if positions`. Limits: 4096 characters, nesting depth 64.

`min` and `max` have two forms. With one argument they reduce a vector or a pin group like `sum`. With two they give
the smaller or larger one, element by element; if one is a pin group, all its connected pins take part.

## 9. Robustness limits

| Input | Limit | Where |
|-------|-------|-------|
| File size | 16 MiB | `app::MAX_FILE_SIZE` |
| JSON nesting | 128 levels | `io::json::MAX_DEPTH` |
| Formula length / nesting | 4096 characters / 64 levels | `expr::MAX_FORMULA_LENGTH`, `expr::MAX_NESTING` |
| Dimension exponents | ±32 | `units::MAX_EXPONENT` |
| Pins per group | 1024 | library decoder |
| Numbers | finite only; overflow, division by zero and `sqrt` of negatives are evaluation errors | `gfc.units`, `gfc.expr` |
| GUI settings file | 1 MiB; ids ≤ 64 bytes, paths ≤ 4096 bytes, ≤ 256 panels or shortcuts, 10 recent files; invalid entries are skipped with a warning | `gui::detail::MAX_*`, `Settings::MAX_RECENT` |
| GUI recovery files | 16 MiB, 16 instances; one that cannot be read is set aside, never deleted | `app::MAX_FILE_SIZE`, `gui::RecoveryFile::MAX_INSTANCES` |
| GUI undo history | 200 steps per flow | `editor::History::DEFAULT_LIMIT` |

Files are written completely or not at all (`core::replaceFile`): flows and settings go into a temporary
file in the same folder, which then replaces the old file. A failed save keeps the old content.

Syntax trees are stored as flat arrays with children before parents. Checker and evaluator walk them
in a loop, so even `1+1+…+1` with thousands of terms needs no recursion.

Loading, evaluating, editing and drawing take a time that grows with the size of the flow, not with its square,
so a file within the size limit cannot keep the program busy for minutes. Code that looks something up for every
node or link therefore uses an index (`core::PositionIndex`, `model::IndexedNodes`) instead of searching the
whole list each time, and cycles are found with one search over all links (`model::cycleClosingLinks`).
`tests/benchmark` measures this (PRF-001 to PRF-004).

## 10. Testing

| Level | Where | What |
|-------|-------|------|
| Unit | `tests/unit/<module>` | every module, including all error messages of the decoders and the checker |
| Integration | `tests/unit/engine`, `tests/unit/app` | the festival example end to end, file handling |
| System | `tests/system` | the real `gfc-cli` on the examples and on invalid files |
| System | `tests/vulkan_layer` | the real node editor on a virtual display, with a graphics device that fails (GUI-013; Linux) |
| GUI | `tests/unit/ui`, `tests/unit/editor`, `tests/unit/gui` | the ImGui-free GUI logic directly; panels, menus, dialogs and docking headless: real ImGui frames without a renderer, driven by mouse and keyboard events |
| Performance | `tests/benchmark` | how the times grow with the size of a flow; run by hand in a release build |
| Fuzz | `tests/fuzz` | command line, JSON, quantity strings, formulas, GUI settings and recovery files (AFL++, corpus replayed in every build) |
| Sanitizers | preset `gcc-asan-ubsan`, `gcc-tsan` | all tests under AddressSanitizer + UndefinedBehaviorSanitizer (abort on the first finding) and ThreadSanitizer |

## 11. Roadmap

1. GUI node editor on top of `gfc.app`/`gfc.model`/`gfc.engine` (§7 of the requirements): editing,
   docking panels, commands and settings are in place; open are the file dialogs of Linux and macOS (Windows has its
   own already, D-35).
2. Library features: energy per day.

## 12. Open points

| # | Topic |
|---|-------|
| A-1 | Offset units (°C): affine quantities or out of scope? |
| A-2 | Output pins that feed several inputs (fan-out) for domains like signals; today every pin has at most one link. |
| A-4 | Cyclic flows (feedback): iterative solver or forbidden (today: forbidden). |
