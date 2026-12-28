# Changing an existing document

A change has two risks: it breaks the file itself, or it breaks (or silently changes the results of)
**other** files that depend on it. Check both.

## Before the change

1. Read the whole file. Note its formatting (one-line items, member order) and keep it.
2. Find what depends on it:
   - A library: `gfc_catalog.py flows` lists every flow, its libraries and its nodes and links by type; also
     look for libraries loaded after it that use its pin types or index sets
     (`gfc_catalog.py libraries`). Remember the flows under `tests/` and `examples/`.
   - A flow: nothing depends on it; only the libraries it names matter.
3. Validate the current state once (`gfc-cli validate <library> <dependents>`), so errors that were
   already there are not blamed on the change.

## While changing

- Change only what was asked; keep ids, order and formatting of everything else (JSN-083: GFC never
  sorts arrays, and the order of `values` and `nodes` carries meaning).
- Keep a flow's `layout` exactly as it is; the GUI owns it. A node you add simply has no position yet.
- Removing a flow node: remove its links too, and ask what to do with `checks` that name it. Renaming a node id:
  rename it in every link and in the `checks`.
- Changing a link's `type`: remove the `parameters` the new type does not declare. Removing the `type`:
  remove all its `parameters`.
- Setting a flow parameter back to its default: remove the entry (JSN-064).
- Adding a field to a pin type: every node type with an **output** pin of that type needs a new
  `outputs` entry, in this library and in libraries loaded after it.
- Renaming a value or parameter inside a node type or link type: update every formula and `{…}` in its
  messages that reads it, and the `checks` of flows that name it; for a link type also the `caption` and the `defaults` of every variant.
- Renaming a pin type or one of its fields: update the `carries` and the formulas of link types too. A new
  field must not have the name of a parameter or value of a link type that carries the pin type.
- Changing a link type changes all its variants, except defaults and connectors they override.

## Impact on dependents

| Library change | Effect on flows | SemVer (JSN-091) |
|----------------|-----------------|------------------|
| add a node type, link type, variant, pin type, index set, kind, unit | none | minor |
| add an optional thing to a node type or link type: a value, a check, an input pin, a caption | new results / warnings only | minor |
| add a parameter (with default) | none; nodes and links use the default | minor |
| change a **default** | results of every node or link that does not override it change silently | minor, but tell the user which flows are affected |
| change a formula, check limit or severity | results / diagnostics change | minor or patch; tell the user |
| fix a description or title | none | patch |
| remove or rename a node type, link type, variant, pin, parameter or pin type field | flows using it stop loading (`unknown node type`, `unknown link type`, `has no parameter`, `has no pin`) | **major** |
| change a parameter's kind | overrides in another kind stop loading | **major** |
| reduce a pin group's `count` | links to removed members stop loading | **major** |
| change a pin's type, direction or connector | links to it may stop loading | **major** |
| change a link type's `carries` or `connectors` | links of that type may stop loading | **major** |
| change an index set's labels | `P[L1]`-style formulas and other libraries repeating the set may fail | **major** |

Raise `library.version` accordingly. For a major change, ask the user before going ahead, and offer to
update the dependent flows in the same change (rename types, parameters and pins there).

A flow names the version it was made with. A new major version (while it is 0: a new second number) gives a warning in
every flow that names an older one. Compare the results of the flows in the repository, then write the new version into
them.

## After the change

Validate the changed file **together with all dependents** and evaluate the affected flows. Compare
with the results before the change and report differences (new failed checks, changed values) to the
user. If dependents live in `tests/`, the expected outputs of those tests may need updating too.
