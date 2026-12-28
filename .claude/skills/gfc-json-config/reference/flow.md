# `gfc.flow/1` reference

Sources: `src/model/flow_io.cppm`, `src/model/edit.cppm`. Flow files are named freely (`*.json`).

## Top level

| Member | | Type | Rules |
|--------|---|------|-------|
| `$schema` | opt | string | address of the JSON schema, for editors; before `format`; `https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.flow-1.schema.json` or a relative path to `schemas/` |
| `format` | req | string | exactly `"gfc.flow/1"`, first member after `$schema` |
| `libraries` | req | array | all libraries whose node or link types the flow uses, all loaded: `{ "id": "power.events", "version": "0.2.0" }` with the `version` of the library file the flow is written for, or only the id `"power.events"`; a loaded version that does not fit gives a warning (JSN-092); a used library that is missing here gives a warning; a library not given on the command line is looked for in the flow's own folder |
| `nodes` | req | array | instances, see below |
| `links` | opt | array | connections, see below |
| `checks` | opt | array | rules for the whole flow, see below; between `links` and `layout` |
| `layout` | opt | any | owned by the GUI, kept unchanged; write `{}` or leave it out |

## `nodes[]`

`{ "id": "coffee", "type": "consumer.single_phase", "label": "Coffee bar", "parameters": { "P": "2.5 kW", "phase": "1" } }`

| Member | | Rules |
|--------|---|-------|
| `id` | req | lowercase identifier with `_`, unique in the flow; never `.`, `[`, `]` |
| `type` | req | full node type id of a listed library |
| `label` | opt | text for people |
| `parameters` | opt | object `name → string`; only names the node type declares; value is a quantity string of the parameter's kind; store **only values that differ from the default** |

Nodes are applied in order; a link may only name nodes that are declared.

## `links[]`

`{ "from": "coffee.supply", "to": "food.outlets[2]" }`

- `from` (req): an **output** pin, `<node>.<pin>`.
- `to` (req): an **input** pin; members of a group as `<node>.<pin>[<i>]`, zero-based, `i < count`.
- `type` (opt): full link type id of a listed library, variants included (`cable.h07rn_f.5g4`). Its
  `carries` must be the pins' pin type. Without it the link is a plain connection.
- `label` (opt): text for people, shown on the link.
- `parameters` (opt, only with `type`): object `name → string`, only names the link type declares; store
  **only values that differ from the default** of that type or variant.
- Both pins have the same pin type.
- If both pins name a connector, the connectors are equal (`cee32` into `cee32`). If the link type has
  `connectors`, its `from` must fit the output pin and its `to` the input pin instead.
- Each pin takes at most one link: no fan-out from an output, no two links into one input.
- The links form no cycle.
- Unconnected pins are allowed and contribute nothing.

Remember the library's data direction: in `power.events` demand flows from consumers to the supply,
so links run `consumer.supply → distributor.outlets[i]` and `distributor.supply → generator.outlets[i]`.

A typed link: `{ "from": "food.supply", "to": "main.outlets[1]", "type": "cable.h07rn_f.5g4", "label": "Food court feed", "parameters": { "length": "75 m" } }`

## `checks[]`

`{ "condition": "sum(main.P) <= 40 kW", "severity": "error", "message": "the plan needs {sum(main.P)}, only 40 kW are available" }`

The members are those of a library's checks: `condition` (req, a scalar boolean), `severity` (opt, default
`error`), `message` (req, formulas in braces). Use them for limits that belong to this flow: a rule that holds for
every node of a type belongs to the library.

- Every name starts with a **node id**: a parameter `main.I_rated`, a value `main.P`, an output field
  `sound.supply.P` (consumers often have no values). `gfc_catalog.py libraries` lists what a node type has.
- Not readable: input pins (`main.outlets[0].P`; name the node that feeds the pin instead), links, nodes by type.
- Several nodes: `sum(food.P) + sum(stage.P)`. Do not add a distributor and what it feeds: that counts loads twice.
- The id must be a name in formulas: letters, digits, `_`, no digit first, not `and`, `or`, `not`.
- A formula that does not fit does not stop the flow from loading; `validate` reports it with `/checks/<i>/condition`.

## Planning a flow

1. List the libraries' node types with `gfc_catalog.py libraries` and pick one per real object.
2. For each node collect the parameters that differ from the defaults.
3. Assign each link to a free group member; count members per group (a 6-outlet distributor takes six
   consumers at most). Check connectors before choosing a node type: a `cee32` supply only fits a
   `cee32` outlet.
4. If the libraries have link types that carry the pin type (`gfc_catalog.py libraries`), choose one per
   real cable or pipe: connectors first, then the size. Ask for the lengths, or say which you assumed.
5. Order `nodes` from the root (supply) towards the leaves and `links` likewise; GFC keeps the order.
6. If the user names a limit for the whole plan (grid connection, reserve), write it as a check of the flow.
7. Validate, then evaluate, and show the user the warnings and errors the checks raise, on nodes, on typed links and
   on the flow.

## Skeleton

```json
{
  "format": "gfc.flow/1",
  "libraries": [{ "id": "<library id>", "version": "<its version>" }],
  "nodes": [
    { "id": "<id>", "type": "<category.type>", "label": "<text>" },
    { "id": "<id>", "type": "<category.type>", "label": "<text>", "parameters": { "<name>": "<number> <unit>" } }
  ],
  "links": [
    { "from": "<id>.<output pin>", "to": "<id>.<input pin>[0]" },
    { "from": "<id>.<output pin>", "to": "<id>.<input pin>[1]", "type": "<link type>", "parameters": { "<name>": "<number> <unit>" } }
  ],
  "layout": {}
}
```
