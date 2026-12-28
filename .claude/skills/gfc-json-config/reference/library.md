# `gfc.library/1` reference

Source: `src/model/library_io.cppm`. "req" = required, "opt" = optional. Every object rejects members
not listed here (`unknown member 'x'`).

## Top level

| Member | | Type | Rules |
|--------|---|------|-------|
| `$schema` | opt | string | address of the JSON schema, for editors; before `format`; `https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.library-1.schema.json` or a relative path to `schemas/` |
| `format` | req | string | exactly `"gfc.library/1"`, first member after `$schema` |
| `library` | req | object | header, see below |
| `requires` | opt | array | libraries this one builds on, see below |
| `index_sets` | opt | object | `{ "<name>": ["<label>", …] }` |
| `kinds` | opt | array | extra quantity kinds |
| `units` | opt | array | extra units |
| `pin_types` | opt | array | what pins carry |
| `node_types` | opt | array | the building blocks of flows |
| `link_types` | opt | array | what a link can be, e.g. a cable: parameters, values and checks of a connection |

Members are decoded in this order, so later sections may use what earlier sections define (and what
the required libraries define).

## Load order between libraries

A library may use index sets, kinds, units and pin types of another library if it lists that one:
`"requires": [{ "id": "power.events", "version": "0.2.0" }]`. Take the `version` from the library's file; the loaded
one must have the same major number (while it is 0, also the same second number) and must not be older (JSN-092).
Required libraries are loaded first, whatever the files are called, and are found in the library's own folder or in a
folder `libraries` next to it. Two libraries never require each other. Prefer self-contained libraries:

- Repeat an index set you need: the same name with identical labels is allowed in several libraries.
- Kinds may be repeated with the identical dimension, units with the identical definition.
- Pin types, node types and link types can **not** be repeated (`… is already defined`). A library that uses another's
  pin type must require it.

## `library`

| Member | | Rules |
|--------|---|-------|
| `id` | req | lowercase, dot-separated domain first: `power.events`; file name `<id>.json`; unique among loaded libraries |
| `version` | req | SemVer `MAJOR.MINOR.PATCH` (JSN-091) |
| `description` | opt | free text |

## `index_sets`

`"phases": ["L1", "L2", "L3"]`. Non-empty array of unique identifiers (labels keep domain case).
The name is global: a second library may repeat it only with identical labels. Labels are used as
`P[L1]` in formulas; `positions(phases)` gives `[1, 2, 3]`.

## `kinds` — new quantity kinds

`{ "name": "resistance_per_length", "unit": "ohm/m" }`

- `name` (req): identifier, not an existing kind unless the dimension is identical.
- `unit` (req): a unit *expression* of registered symbols that fixes the dimension: symbols joined by
  `*`, `/` and integer powers `^n` (`m/s^2`, `ohm/m`, `kg*m2`).

## `units` — new unit symbols

`{ "symbol": "ohm_per_km", "equals": "0.001 ohm/m", "kind": "resistance_per_length" }`

- `symbol` (req): ASCII identifier (letter or `_` first) so formulas can use it; must not redefine an
  existing symbol differently.
- `equals` (req): a quantity `<number> <unit expression>`, finite and positive.
- `kind` (opt): needed when `equals` is a compound expression (it then has no kind) — must name a
  kind whose dimension matches.

## `pin_types`

`{ "id": "ac3", "description": "…", "fields": [ { "name": "P", "kind": "power", "over": "phases" } ] }`

- `id` (req): lowercase, no `.`; unique across **all** loaded libraries.
- `description` (opt).
- `fields` (req): array of `{ name (req, identifier, unique in the pin type), kind (req, a known kind),
  over (opt, an index set → the field is a vector) }`.

A pin type is a contract between node types: a link only joins pins of the same pin type. Put every
quantity that must travel along a link into its fields. Document the data direction in `description`.

## `node_types`

| Member | | Rules |
|--------|---|-------|
| `id` | req | `category.type`, lowercase: `consumer.three_phase`; unique across all loaded libraries |
| `title` | opt | display name (defaults to `id`) |
| `description` | opt | free text |
| `parameters` | opt | inputs the user sets per node |
| `pins` | opt | connection points |
| `values` | opt | intermediate results, evaluated in order |
| `outputs` | opt* | object `"<pin>.<field>": "<formula>"`; *required for every output pin field |
| `checks` | opt | rules that produce errors/warnings/infos |

Parameters, pins and values share **one namespace** per node type (`name 'x' is used twice`).

### `parameters[]`

`{ "name": "I_rated", "kind": "current", "default": "32 A", "description": "Rated current per phase" }`

- `name` (req): binding (identifier, `_` between words, starts with the quantity symbol: `I_rated`).
- `kind` (req): a known kind.
- `default` (req): quantity string whose kind fits `kind` (`"32 A"`; dimensionless: `"0.95"`, `"1"`).
- `description` (opt): shown in the GUI; state the meaning and, if it is a code, the encoding
  (`"1 = L1, 2 = L2, 3 = L3"`).

There are no enum/string/boolean parameters: encode choices as dimensionless numbers and guard them
with a check (`phase == 1 or phase == 2 or phase == 3`).

### `pins[]`

`{ "name": "outlets", "direction": "input", "type": "ac3", "connector": "cee16", "count": 6 }`

- `name` (req): lowercase identifier; plural for groups.
- `direction` (req): `"input"` or `"output"` — the direction of the **data**, chosen per library
  (power plans: demand flows from consumer to supply, so a consumer's `supply` is an output).
- `type` (req): a known pin type.
- `connector` (opt): free identifier (`cee32`); links between two pins that both name one need equal
  connectors. Use it to forbid physically impossible connections.
- `count` (opt, JSON number): integer 1 … 1024; > 1 makes a pin group. Output pins cannot be groups.

Formulas see input pin fields as `supply.P` (single) or `outlets[*].P` / `outlets[i].P` (group).

### `values[]`

`{ "name": "I", "kind": "current", "formula": "S / U_phase" }`

- `name` (req), `formula` (req), `kind` (opt).
- Without `kind`, the value has the formula's type. With `kind`, the formula must be assignable to it
  (same dimension, and same kind if the formula has one) — use it to name an unnamed result.
- Evaluated in order; a value may use parameters, input pin fields and **earlier** values.

### `outputs`

`"supply.P": "P"` — one entry per field of every output pin, each key once. The formula must be
assignable to the field: same dimension, matching kind if the formula has one, and either the same
index set or a scalar (a scalar is broadcast to every element).

### `checks[]`

`{ "condition": "max(I) <= I_rated", "severity": "warning", "message": "phase current {max(I)} exceeds the rating of {I_rated}" }`

- `condition` (req): formula giving a **scalar boolean**; the check fails when it is false.
- `severity` (opt): `"error"` (default), `"warning"` or `"info"`.
- `message` (req): text with formulas in `{}`; `{{` / `}}` are literal braces. State the limit and the
  actual value.
- May read parameters, input pin fields, values and output pin fields.

## `link_types`

A link type describes the connection itself, e.g. a cable with a length and a cross-section. It is
optional for every link and **only checks**: nothing that flows is changed. Do not model losses with it.
Prefer it over a node type for things that are a connection (cable, pipe, conveyor section).

| Member | | Rules |
|--------|---|-------|
| `id` | req | `category.type`, lowercase: `cable.h07rn_f`; unique among the link types of all loaded libraries, variants included |
| `title` | opt | display name (defaults to `id`) |
| `description` | opt | free text |
| `carries` | req | a known pin type; the link type fits only links between pins of that type |
| `connectors` | opt | `{ "from": "cee32", "to": "cee32" }`, both required: `from` is the end at the output pin, `to` the end at the input pin |
| `parameters` | opt | as for node types; set per link |
| `values` | opt | as for node types |
| `checks` | opt | as for node types |
| `caption` | opt | short text shown on the link, formulas in `{}` as in a check message: `"{length}"` |
| `variants` | opt | further link types that share the formulas, see below |

There are no `pins` and no `outputs`. Formulas read the parameters, **earlier** values and the fields
of the carried pin type by their **bare** names: `S / U_phase`, not `supply.S`. Fields with `over` are
vectors here too, so reduce them in conditions (`max(I) <= I_z`). Parameters, values and the carried
fields share **one namespace**: with a carried field `P`, no parameter can be called `P`.

With `connectors`, each end is compared with the pin it is plugged into, and the pins are no longer
compared with each other: an adapter cable from `cee16` to `cee32` is possible. Without them the
pins' own connectors must match, as for a plain link.

### `variants[]`

One entry per standard size, so the formulas are written once:

`{ "id": "cable.h07rn_f.5g4", "title": "H07RN-F 5G4", "connectors": { "from": "cee32", "to": "cee32" }, "defaults": { "R_20": "4.95 ohm/km", "I_z": "34 A" } }`

- `id` (req): the **full** id, used exactly as written. Start it with the base id (JSN-021); a short
  `"5g4"` would define a link type called `5g4`.
- `title` (opt, defaults to the variant's `id`), `description` and `connectors` (opt, inherited).
- `defaults` (opt): object `name → string`, only parameters the base declares, same kind.
- Nothing else: parameters, values, checks and caption are inherited and can not be overridden.

The base is a link type of its own and can be used in flows.

### Skeleton

```json
"link_types": [
  {
    "id": "<category.type>", "title": "<text>", "carries": "<pin type>",
    "parameters": [
      { "name": "length", "kind": "length", "default": "25 m", "description": "Cable length" },
      { "name": "I_z", "kind": "current", "default": "26 A", "description": "Current-carrying capacity" },
      { "name": "U_phase", "kind": "voltage", "default": "230 V", "description": "Phase voltage" }
    ],
    "values": [
      { "name": "I", "kind": "current", "formula": "S / U_phase" }
    ],
    "checks": [
      { "condition": "max(I) <= I_z", "message": "phase current {max(I)} exceeds the capacity of {I_z}" }
    ],
    "caption": "{length}",
    "variants": [
      { "id": "<category.type>.<size>", "title": "<text>", "defaults": { "I_z": "34 A" } }
    ]
  }
]
```

It carries a pin type with an `apparent_power` field `S` over an index set. For a complete cable with
voltage drop and fault loop checks see `examples/libraries/power.events.json`.

## Design checklist

- Every quantity a downstream node needs is a field of the pin type.
- Every parameter has a realistic default, so a freshly placed node evaluates without errors.
- Each physical limit (rating, range, ratio) is a check with the right severity: hard limits `error`,
  advisories `warning`.
- Parameter ranges that the formulas assume (`cos_phi` in (0, 1], a code in {1, 2, 3}) are checks.
- A link type's checks use only what travels over the link and its own parameters: data of the nodes at its
  ends (e.g. the rated current of the feeding breaker) must be a parameter or a field of the pin type.
- Node types of the same category share parameter names (`I_rated`, `U_phase`) so users recognise them.
