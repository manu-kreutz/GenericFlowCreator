# JSON Rulebook

**Status:** Draft v0.1 · **Applies to:** `gfc.library/1`, `gfc.flow/1` and every future GFC document format

This rulebook defines how GFC data files are written: which names are allowed, how names are spelled,
how quantities, formulas and references look and how files are laid out. It sits between the
requirements (DOC-005) and the JSON schemas (architecture §8). The schemas check structure; this
rulebook also covers the conventions a schema cannot check, so libraries written by different people
read alike.

Each rule has an ID (`JSN-nnn`) and a status:

| Status | Meaning |
|--------|---------|
| **enforced** | The decoder rejects violations today, with a located error. |
| **planned** | The rule is binding. Enforcement in the decoder is still to be implemented (§11). |
| **style** | A recommendation that is not checked. The writer (`gfc-cli`, GUI) always follows it. |

The keywords SHALL, SHOULD and MAY are used as in RFC 2119.

## 1. Terms

```mermaid
flowchart LR
    subgraph names["Names in a GFC document"]
        direction TB
        keys["<b>Member keys</b><br/>index_sets, node_types<br/><i>fixed by the format</i>"]
        defs["<b>Definitions</b><br/>power.events, ac3,<br/>consumer.three_phase, phases<br/><i>lowercase</i>"]
        binds["<b>Bindings</b><br/>P_phase, cos_phi, I_rated<br/><i>usable in formulas, underscores</i>"]
        pins["<b>Pin names</b><br/>supply, outlets<br/><i>lowercase</i>"]
        inst["<b>Instance ids</b><br/>coffee, stand_a<br/><i>lowercase</i>"]
        labels["<b>Element labels</b><br/>L1, L2, L3<br/><i>identifiers</i>"]
        text["<b>Free text</b><br/>title, label, description, message<br/><i>anything</i>"]
    end
    defs -- "referenced by" --> inst
    binds -- "read by" --> formulas["Formulas"]
    pins -- "read by" --> formulas
    labels -- "read by" --> formulas
```

| Term | What it is | Examples |
|------|------------|----------|
| **Member key** | A key of a JSON object that the format defines. | `format`, `index_sets`, `pin_types` |
| **Definition** | The name of something a library defines and other documents refer to by name: library, node type, link type, pin type, index set, kind, connector. | `power.events`, `consumer.three_phase`, `cable.h07rn_f.5g4`, `ac3`, `phases`, `apparent_power`, `cee32` |
| **Binding** | A name that a formula can read: a parameter, a value or a pin field. | `P`, `P_phase`, `cos_phi`, `I_rated` |
| **Pin name** | The name of a pin or pin group of a node type. Formulas use it as a prefix (`supply.P`). | `supply`, `outlets` |
| **Instance id** | The id of a node in a flow. | `gen`, `stand_a`, `coffee` |
| **Element label** | A label of an index set, used for element access `P[L1]`. | `L1`, `L2`, `L3` |
| **Unit symbol** | A unit in a quantity or formula. It follows SI spelling, not these naming rules. | `kW`, `V`, `VA`, `ohm_per_km` |
| **Free text** | Text for people. It is never parsed. | `title`, `label`, `description`, `message` |

## 2. Documents

| ID | Rule | Status |
|----|------|--------|
| JSN-001 | A document SHALL be one JSON object (RFC 8259), encoded as UTF-8 without a byte order mark. | enforced |
| JSN-002 | The first member SHALL be `format`, only preceded by `$schema` (JSN-007), with the value `gfc.<kind>/<major>`, e.g. `gfc.library/1`. | enforced (presence and value); planned (position) |
| JSN-003 | Unknown members SHALL be rejected. Extensions go into a member the format reserves for them (today only `layout` in flows). | enforced |
| JSN-004 | An object SHALL NOT contain the same key twice. | enforced |
| JSN-005 | Comments, trailing commas, `NaN` and `Infinity` SHALL NOT be used. GFC files are plain JSON, not JSON5. | enforced |
| JSN-006 | Library files SHALL be named `<library id>.json`, e.g. `power.events.json`. Flow files are named freely and end in `.json`. | planned |
| JSN-007 | A document MAY name its JSON schema as the first member: `"$schema": "<address>"`. Editors use it to help with writing the file. GFC does not use it and keeps it when it writes the file. | enforced (a string) |

## 3. Member keys

| ID | Rule | Status |
|----|------|--------|
| JSN-010 | Member keys SHALL be lowercase `snake_case`: `[a-z][a-z0-9]*(_[a-z0-9]+)*`. | enforced (by JSN-003, since all defined keys follow it) |
| JSN-011 | A key holding an array of items SHALL be plural (`nodes`, `pin_types`, `checks`). A key holding a single value or object SHALL be singular (`library`, `layout`, `format`). | style (format design rule) |
| JSN-012 | Abbreviations SHALL NOT be used in keys, except well-known ones (`id`). | style (format design rule) |

## 4. Names

### 4.1 Definitions: lowercase only

| ID | Rule | Status |
|----|------|--------|
| JSN-020 | Definitions SHALL use lowercase only: one or more segments `[a-z][a-z0-9]*(_[a-z0-9]+)*`, words separated by `_`. | planned |
| JSN-021 | Library ids, node type ids and link type ids MAY be split into namespaces with `.`. The first segment of a node or link type id names its category, the last one the concrete type: `consumer.three_phase`, `distributor.sub_32a`, `cable.h07rn_f`. A variant of a link type appends its id: `cable.h07rn_f.5g4`. Library ids name the domain first: `power.events`. | planned |
| JSN-022 | Pin type, index set, kind and connector names SHALL NOT contain `.`, because formulas and references use `.` as a separator. | planned |
| JSN-023 | Definitions SHALL be unique within their category in a library: no two node types, link types (variants included), pin types or index sets with the same name. | enforced |
| JSN-024 | Definitions SHOULD describe what something *is*, not where it is used: `consumer.single_phase`, not `coffee_machine`. | style |

### 4.2 Bindings: underscores separate words

| ID | Rule | Status |
|----|------|--------|
| JSN-030 | Bindings SHALL be identifiers: `[A-Za-z_][A-Za-z0-9_]*`. | enforced |
| JSN-031 | Words in a binding SHALL be separated by `_`. camelCase and PascalCase SHALL NOT be used: `cos_phi`, `P_phase`, not `cosPhi`, `PPhase`. | planned |
| JSN-032 | A binding SHOULD start with the symbol of its quantity in the usual case: `P` for active power, `S` for apparent power, `I` for current, `U` for voltage. Qualifiers follow in lowercase after `_`: `I_rated`, `U_phase`, `P_max`. Apart from that first symbol, bindings are lowercase. | style |
| JSN-033 | Names without a physical symbol SHALL be lowercase: `phase`, `cos_phi`, `length`. | planned |
| JSN-034 | Parameters, values and pins of one node type share one namespace and SHALL be unique in it. Parameters, values and the fields of the carried pin type share one namespace in a link type. Field names SHALL be unique within their pin type. | enforced |
| JSN-035 | Names starting with `_` are reserved for GFC and SHALL NOT be used in libraries. | planned |
| JSN-036 | The formula keywords `and`, `or`, `not` and the function names `sum`, `min`, `max`, `avg`, `abs`, `sqrt`, `if`, `positions` SHALL NOT be used as bindings, pin names or element labels. | planned |
| JSN-037 | A binding SHOULD NOT equal a unit symbol (`m`, `s`, `A`, `V`, …) where a reader could take one for the other. Write `length` or `l_cable`, not `m`. | style |

### 4.3 Pins, instances and labels

| ID | Rule | Status |
|----|------|--------|
| JSN-040 | Pin names SHALL be lowercase identifiers with `_` between words. A pin group (`count` > 1) SHOULD have a plural name: `outlets`, `inputs`. | enforced (identifier); planned (lowercase) |
| JSN-041 | Instance ids SHALL be lowercase identifiers with `_` between words, unique within the flow: `stand_a`, `main`. The text shown to users goes into `label`. | enforced (unique, non-empty, no `.`, `[`, `]`); planned (identifier, lowercase) |
| JSN-042 | Element labels SHALL be identifiers, unique within their index set. They keep the case of the domain notation: `L1`, `L2`, `L3`. | enforced |

## 5. References

| ID | Rule | Status |
|----|------|--------|
| JSN-050 | A library is referenced by its id and version: `"libraries": [{ "id": "power.events", "version": "0.2.0" }]`, or by its id alone: `"power.events"`. A flow SHALL list every library whose node or link types it uses. | enforced (loaded); warning (complete, version, see JSN-092) |
| JSN-051 | A node type is referenced by its full id: `"type": "consumer.three_phase"`. | enforced |
| JSN-052 | A pin of a flow node is referenced as `<instance id>.<pin>`, a member of a pin group as `<instance id>.<pin>[<position>]` with a zero-based position: `food.outlets[2]`. | enforced |
| JSN-053 | A link SHALL go from an output pin to an input pin (`"from"`, `"to"`) of the same pin type. Connectors SHALL match where both pins name one; a link whose type names `connectors` SHALL fit them at both ends instead. Every pin takes at most one link, and links SHALL NOT form a cycle. | enforced |
| JSN-054 | In `outputs` the key is the target field as `<pin>.<field>`: `"supply.P"`. | enforced |
| JSN-055 | A link MAY name a link type by its full id: `"type": "cable.h07rn_f.5g4"`. The type SHALL carry the pin type of the linked pins. Only a typed link MAY have `parameters`, and only those its type declares. | enforced |
| JSN-056 | A variant of a link type SHALL have an `id`; it inherits the base type and MAY override `title`, `description`, `connectors` and the `defaults` of declared parameters. | enforced |
| JSN-057 | A check of a flow names what it reads as `<instance id>.<name>`, where the name is a parameter, a value or an output field `<pin>.<field>` of the node: `main.P`, `sound.supply.P`. The instance id SHALL be an identifier (JSN-041) to be named there. | enforced (reported; the flow still opens) |

## 6. Values

| ID | Rule | Status |
|----|------|--------|
| JSN-060 | Quantities SHALL be strings of the form `<number> <unit>` with a single space: `"2.5 kW"`, `"230 V"`. Dimensionless values are a bare number string: `"0.95"`. A string keeps the text the user typed and its unit. | enforced (format); style (single space) |
| JSN-061 | Numbers in quantities SHALL use `.` as the decimal separator and no thousands separator. Exponents are allowed: `"1.5e3 W"`. | enforced |
| JSN-062 | Units SHALL be written with their registered symbols in their exact case: `kW`, not `KW` or `kw`. | enforced |
| JSN-063 | The writer SHOULD keep the unit the user chose. GFC does not normalise `"2500 W"` to `"2.5 kW"`. | enforced (writer) |
| JSN-064 | Flows SHALL store only parameters that differ from their defaults, and SHALL NOT store results. | enforced (writer) |
| JSN-065 | Enumerated values SHALL be lowercase: `"direction": "output"`, `"severity": "error"`. | enforced |
| JSN-066 | Counts and other integers that are not quantities are JSON numbers: `"count": 6`. | enforced |

## 7. Formulas and messages

| ID | Rule | Status |
|----|------|--------|
| JSN-070 | Formulas are JSON strings in the formula language (architecture §8.3). They SHALL only read bindings, pin fields and element labels visible to the node type; in the checks of a flow, those of its nodes (JSN-057). | enforced |
| JSN-071 | Logical operators SHOULD be written as words (`and`, `or`, `not`), not as `&&`, `\|\|`, `!`. | style |
| JSN-072 | A space SHOULD surround binary operators and follow commas: `P_phase / cos_phi`, `if(a, b, c)`. | style |
| JSN-073 | A literal in a formula SHALL carry its unit unless it is dimensionless: `0 W`, not `0` where a power is expected. | enforced (dimension check) |
| JSN-074 | `message` texts MAY contain formulas in braces, e.g. `{max(I)}`. They are evaluated when the check fails. Messages SHOULD state the limit and the actual value: `"phase current {max(I)} exceeds the rating of {I_rated}"`. | enforced (placeholders); style (wording) |

## 8. Layout

These rules keep files stable in version control. Every file GFC writes follows them.

| ID | Rule | Status |
|----|------|--------|
| JSN-080 | Indentation is 2 spaces. Line endings are LF. The file ends with a newline. | style |
| JSN-081 | Members appear in the order of the format definition (architecture §8): `$schema` and `format` first, then identification (`library`, `libraries`, `requires`), then definitions, then content. Within an item: `id`/`name` first, then `type`/`kind`, then the remaining members. | style |
| JSN-082 | Short items (one node, one link, one field) MAY stay on one line. | style |
| JSN-083 | Arrays keep the order the author gave. GFC never sorts them, because the order of `values` and of nodes carries meaning. | enforced |

## 9. Versioning

| ID | Rule | Status |
|----|------|--------|
| JSN-090 | A change that existing readers cannot read (removed or renamed member, changed meaning) SHALL increase the major version in `format`: `gfc.library/2`. New optional members do not. | style (format design rule) |
| JSN-091 | Library `version` SHALL follow Semantic Versioning 2.0. Removing or renaming a node type, pin, parameter or field is a major change. | enforced (format); style (which number is raised) |
| JSN-092 | A loaded library fits the version named in a reference if both have the same major number and the loaded one is not older. While the major number is 0, the second number SHALL be the same, too: `0.2.5` fits `0.2.0`, `0.3.0` does not. GFC writes the version it used into every flow it saves. | warning (flows); error (`requires`) |
| JSN-093 | A library that uses index sets, kinds, units or pin types of another library SHALL list it: `"requires": [{ "id": "power.events", "version": "0.2.0" }]`, written like the references of a flow (JSN-050). Required libraries are loaded first. Libraries SHALL NOT require each other in a circle. | enforced (loaded, version, circle); style (complete) |

## 10. Limits

The robustness limits of the architecture (§9) also apply to documents: 16 MiB per file, 128 nesting
levels, 4096 characters and 64 nesting levels per formula, 1024 pins per group.

## 11. Open points

1. Make the decoder enforce the **planned** rules. Lowercase definitions and naming rules for bindings
   become warnings first and errors in the next major version of the formats, so existing files keep
   loading.
2. Add `gfc-cli lint` to check the **style** rules, and a formatter that rewrites a file according to §8.
3. Add the **planned** rules to the JSON schemas as `pattern` constraints once the decoder enforces them. A
   schema never refuses a document that GFC loads.
4. Decide whether element labels should also be lowercase (`l1`). Today they follow the domain
   notation (`L1`).
