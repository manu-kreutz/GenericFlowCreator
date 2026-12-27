---
name: gfc-json-config
description: Create a new GFC JSON document, or change an existing one, (a gfc.library/1 library of node types and link types or a gfc.flow/1 flow of connected nodes) so that it and everything depending on it loads without errors. Use when the user asks to write, create, draft, scaffold, change, edit, extend, fix or rename anything in a library, node type, link type (e.g. cables, pipes), pin type, flow, config or "JSON config" for Generic Flow Creator (gfc-cli, GUI), or asks which units, kinds, node types, link types or formula functions they can use.
---

# Create or change a GFC JSON document

## First: new or existing?

Decide whether the user wants to **change an existing document** or **create a new one**. Take it from
the prompt when it says so ("add a node type to power.events.json", "make a new flow for …", a file
path or an open file that is a GFC document). Otherwise ask before doing anything else, with
AskUserQuestion: "Change an existing config or create a new one?". For "change", run
`gfc_catalog.py libraries` / `flows` and offer the documents found as options, unless the prompt
already names the file.

Then decide which format is involved. GFC reads two:

| Format | What it holds | Typical request |
|--------|---------------|-----------------|
| `gfc.library/1` | index sets, extra kinds/units, **pin types**, **node types** (parameters, pins, values, outputs, checks), **link types** (parameters, values, checks of a connection) | "a library for water pumps", "add a cable type" |
| `gfc.flow/1` | **nodes** (instances of node types, with parameter overrides) and **links** between their pins, optionally with a link type | "a plan for my event", "connect these with 50 m cables" |

A flow needs its libraries. If the node types the user needs do not exist yet, write the library first.

## Sources of truth

Never guess units, kinds, node types, link types or limits: read them live, the code can change.

```bash
S=.claude/skills/gfc-json-config/scripts/gfc_catalog.py
python3 $S units               # built-in kinds, their dimension, every unit symbol (src/units/catalogue.cppm)
python3 $S limits              # size, nesting, formula and pin-count limits; formula keywords and functions
python3 $S libraries [PATH...] # every gfc.library/1 file: index sets, kinds, units, pin, node and link types
python3 $S flows [PATH...]     # every gfc.flow/1 file: libraries, nodes and links by type, parameters
```

If the script reports that a source changed its layout, read the named source file directly.

The decoder is the final authority: `src/model/library_io.cppm` and `src/model/flow_io.cppm` (members,
required/optional, errors), `src/model/edit.cppm` (node and link rules), `src/expr/check.cppm` (formula
types). The JSON schemas in `schemas/` describe every member; they check the structure only. Naming and style follow `docs/json_rules.md` (rules `JSN-nnn`).

## Workflow

Steps 1–7 describe creating a document. To change one, follow
[Changing a document](#changing-a-document) below, which reuses these steps.

1. **Collect the catalogue.** Run `units`, `limits` and `libraries` (over the folders the user works
   in, plus `examples/`). Note which node types, link types, pin types and index sets already exist: ids of
   pin types, node types and link types are global across all libraries loaded together, so a new one must not reuse
   an existing id.
2. **Clarify only what is missing.** For a library: the domain, the things to model (become node
   types), what flows between them (becomes a pin type, with one field per quantity), their
   parameters with sensible defaults and units, and the limits to check. If the connections have
   properties that decide whether a flow is valid (cable, pipe, conveyor), they become link types, not
   nodes. For a flow: which libraries, which instances with which parameter values, how they connect,
   and with which link types. Ask at most a few questions;
   take reasonable engineering defaults otherwise and say which you took.
3. **Design before writing.** For a library, in this order (later parts refer to earlier ones):
   index sets → kinds → units → pin types → node types → link types. Per node type: parameters → pins →
   values (in dependency order) → outputs (every field of every output pin) → checks. Per link type:
   carried pin type → connectors → parameters → values → checks → caption → variants. See
   [reference/library.md](reference/library.md) and [reference/formulas.md](reference/formulas.md).
   For a flow: nodes → links → checks. See [reference/flow.md](reference/flow.md).
4. **Write the file** with 2-space indentation, LF, final newline, members in the documented order,
   short items on one line (JSN-080 … JSN-083). Name a library file `<library id>.json`.
5. **Validate with the real decoder** and fix every error until it reports `0 error(s)`:

   ```bash
   build/gcc-debug/src/cli/gfc-cli validate <library files and folders> <flow file>
   ```

   If the binary is missing: `cmake --preset gcc-debug && cmake --build --preset gcc-debug --target gfc_cli`.
   Errors carry a JSON pointer and, for formulas and quantities, a column:
   `lib.json:/node_types/0/outputs/out.P:3: error: cannot add power and voltage`.
   [reference/errors.md](reference/errors.md) maps every message to its fix.
   Pass the libraries a flow needs on the command line, or keep them in the flow's folder.
   Libraries load in command-line order (alphabetically inside a folder) and may only use pin types,
   index sets, kinds and units of libraries loaded before them — list dependencies first.
6. **For a flow, evaluate it** with `gfc-cli evaluate …` and show the user the computed values and any
   failed checks. Exit code 1 with failed error-severity checks is a valid file with a bad design:
   report it, do not "fix" it by loosening checks without asking.
7. **Report** the file path, what it contains, the defaults you chose and the validation result.

## Changing a document

Follow [reference/changes.md](reference/changes.md). In short:

1. Read the whole file, then find its dependents: for a library, every flow that names it
   (`gfc_catalog.py flows`, including `tests/` and `examples/`) and every library that uses its pin
   types or index sets.
2. Validate the file with its dependents **before** changing it, so earlier errors are known.
3. Classify the change (reference/changes.md, "Impact on dependents"). If it would break dependents
   (removing or renaming a node type, link type, pin, parameter or field, changing a kind, reducing `count`), say
   so and ask before going ahead; offer to update the dependents in the same change. Mention changed
   defaults: they silently change the results of every node or link that does not override them.
4. Make the smallest edit that does what was asked, with the Edit tool: keep ids, order, formatting
   and a flow's `layout` untouched. Raise the library `version` as the table says.
5. Validate the file **together with all dependents**, evaluate the affected flows and report what
   changed (values, failed checks) compared with before.

## Where to save

Ask where the file should go if the user did not say. Examples go to `examples/libraries` or `examples/flows`,
depending on what they are. Adding files under `examples/` changes the
counts that `tests/system/CMakeLists.txt` expects (`system.cli.validate_examples` and others match
"N library file(s), N flow file(s)"); update those tests in the same change, or save elsewhere.

## Rules that are easy to get wrong

These are verified against the decoder; the references explain each.

- Every value in a document is a **string**: quantities `"2.5 kW"`, dimensionless `"0.95"`, formulas.
  Only `count` is a JSON number. A flow parameter `2000` (number) is rejected.
- Units are case sensitive and must be registered (`kW`, not `KW`). Decimal point is `.`.
- A formula literal takes **one** unit symbol: `0 W`, `230 V`. `0.001 ohm/m` is an error
  (`unknown name 'm'`); define a unit (`ohm_per_km`) in the library and use that.
- `power`, `apparent_power` and `reactive_power` share a dimension but are different kinds: they can
  not be added, compared or assigned to each other. `P / cos_phi` (divided by a named quantity) is
  *unnamed* and fits any kind of its dimension; `P / 2` keeps the kind `power`.
- Fields with `over` are vectors over an index set. Comparisons of vectors give vectors: a `condition`
  must be a scalar boolean, so reduce first (`max(I) <= I_rated`).
- Pin groups (`count` > 1) are read as `outlets[*].P` inside `sum/min/max/avg` or as `outlets[2].P`.
  `outlets.P` is an error. Output pins cannot be groups.
- Every field of every output pin needs an entry in `outputs`.
- Links go from an **output** pin to an **input** pin of the same pin type; connectors must match
  when both pins name one; each pin takes at most one link (no fan-out); no cycles. Unconnected pins
  are fine (`sum` over nothing is 0).
- A link type only **checks**: it has no `outputs` and changes nothing that flows (no losses). Its
  formulas read the carried fields by their bare names (`P`, `S`), not `pin.P`.
- A link type variant's `id` is the **full** id (`cable.h07rn_f.5g4`), it is not appended to the base id.
- A link without `type` can not have `parameters`.
- Write `parameters` of flow nodes and links only where they differ from the default (JSN-064).
- Unknown members are errors everywhere except inside a flow's `layout`.
- Names: definitions lowercase `snake_case`, node type and link type ids `category.type`; bindings
  `[A-Za-z_][A-Za-z0-9_]*` with `_` between words (`P_phase`, `cos_phi`); never use `and or not sum
  min max avg abs sqrt if positions` or a leading `_` as a name. Some of these are not enforced yet
  (JSN status "planned"), follow them anyway.
