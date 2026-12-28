# Diagnostics and their fixes

`gfc-cli validate` prints `<file>:<JSON pointer>[:<column>]: error: <message>`. The pointer names the
member (`/node_types/2/values/1/formula`); the column counts from 1 inside the formula or quantity
string. One mistake can cause follow-up errors (an unknown index set drops the field, so outputs that
use it fail too), and a library with an error is not loaded at all, so every flow that needs it reports
`library 'x' is not loaded`, `unknown node type …`: fix the library first. Fix the first error of each object first and validate again.

## Document and members

| Message | Fix |
|---------|-----|
| `expected format 'gfc.library/1', got '…'` | first member `"format": "gfc.library/1"` (or `gfc.flow/1`) |
| `missing member 'x'` | add the required member |
| `unknown member 'x'` | remove it or fix the spelling; only a flow's `layout` takes free content |
| `expected a string, got number` (also array/object) | quote the value: `"2 kW"`, `"0.95"`; only `count` is a number |
| `expected an object` / `expected an array` | check the member's shape in library.md / flow.md |

## Quantities and units

| Message | Fix |
|---------|-----|
| `unknown unit 'KW'` | exact registered symbol (`gfc_catalog.py units`), case sensitive |
| `unknown unit ',5'` | decimal point is `.` |
| `number expected` / `value out of range` | write `<finite number> <unit>` |
| `default needs power, got apparent_power` | unit of the right kind (`kW`, not `kVA`) or change the parameter's `kind` |
| `parameter 'P' needs power, got …` (flow) | same, in the flow's `parameters` |
| `unknown kind 'x'` | a kind from `gfc_catalog.py units` or one defined in `kinds` |
| `kind 'x' already exists with dimension …` | choose another name, or the same unit dimension |
| `unit 'x' needs a 'kind' that matches the dimension …` | add `kind` to the unit, with a kind of that dimension |
| `unit 'x' already exists with a different definition` | choose another symbol |
| `'x' is not a valid unit symbol` | ASCII identifier: letter or `_` first |

## Definitions

| Message | Fix |
|---------|-----|
| `expected a version MAJOR.MINOR.PATCH such as 1.2.0, got '1'` | write all three numbers, without `v` and leading zeros |
| `library 'x' is required but not loaded` | put it next to the library or into a folder `libraries` next to that folder, or pass it; if it is there, fix its own errors first |
| `library 'x' 0.2.0 is required, but 0.3.0 is loaded` | adapt the library to the loaded version and raise the number in `requires`, or load a version that fits (JSN-092) |
| `libraries require each other: a -> b -> a` | move what both need into a third library |
| `library 'x' is already loaded` | another file has this id: rename, or load only one |
| `pin type 'x' is already defined` / `node type …` / `link type …` | ids are global across all loaded libraries: rename, or reuse the existing one |
| `index set 'x' is already defined with other labels` | use identical labels or another name |
| `an index set needs a non-empty array of labels` | `"phases": ["L1", "L2", "L3"]` |
| `'x' is not a valid, unique label` / `… field name` | identifier, unique in its list |
| `unknown index set 'x'` | define it in `index_sets` of this library, or list the library that has it in `requires` |
| `'x' is not a valid name` | binding: `[A-Za-z_][A-Za-z0-9_]*` |
| `name 'x' is used twice` | parameters, pins and values share one namespace per node type; in a link type parameters, values and the fields of the carried pin type do |
| `direction must be 'input' or 'output'` | lowercase `input` / `output` |
| `count must be an integer between 1 and 1024` | JSON integer, within the limit |
| `output pins cannot be groups` | remove `count` from the output pin, or make it an input |
| `unknown pin type 'x'` | define it in `pin_types` of this library, or list the library that has it in `requires` |
| `missing member 'carries'` | every link type names the pin type it carries |
| `unknown member 'outputs'` / `'pins'` (link type) | a link type only checks: remove it |
| `unknown member 'checks'` (variant; also `values`, `parameters`) | variants only have `id`, `title`, `description`, `connectors`, `defaults` |
| `link type 'x' has no parameter 'y'` (in `defaults`) | the base link type must declare the parameter |
| `'x.y' is not a field of an output pin` | `outputs` keys are `<output pin>.<field>` of this node type |
| `'x.y' is defined twice` | one entry per output field |
| `output 'x.y' has no formula` | add an `outputs` entry for every field of every output pin |
| `formula gives …, but the value is declared as …` | fix the formula or the value's `kind` |
| `'supply.S' needs apparent_power[phases], the formula gives power` | kinds differ: make the result unnamed (`P / cos_phi`, `P * 1 VA / 1 W`) or use the right quantity |
| `severity must be 'error', 'warning' or 'info'` | lowercase severity |
| `a condition must be a scalar boolean, got boolean[phases]` | reduce: `max(I) <= I_rated` |
| `unmatched '{'` / `unmatched '}'` | in `message`, close the brace or write `{{` / `}}` |

## Formulas

| Message | Fix |
|---------|-----|
| `unknown name 'supply.S'` (link type) | carried fields have bare names: `S` |
| `unknown name 'x'` | not in scope: check spelling, value order (only earlier values), pin direction (output fields only in checks). `unknown name 'm'` after a literal: a literal takes one unit symbol — define a unit |
| `'x' is a pin group: select pins with x[*].f or x[0].f` | add a selector |
| `a pin group selection ('[*]') must be reduced with sum, min, max or avg` | wrap in a reduction |
| `pin index n is out of range` | index `< count`, zero-based |
| `cannot add/subtract/compare A and B` | same dimension and, if both named, same kind; give literals a unit (`0 W`) |
| `cannot compare power and unnamed 1` | the literal needs a unit: `P > 0 W` |
| `cannot combine [a] with [b]` | vectors over different index sets |
| `[L1] needs a vector` / `'L1' is not a label of index set …` | element access only on a vector, with one of its labels |
| `'and'/'or' need booleans` / `'not' cannot be applied …` | compare first |
| `if() needs a boolean condition` | first argument must be a comparison |
| `x() takes n argument(s)` / `unknown function 'x'` | see the function table in formulas.md |
| `positions() needs the name of an index set` | `positions(phases)` |
| `sqrt() of … has no valid dimension` | every exponent must be even |
| `dimension exponent out of range` | exponents are limited to ±32 |
| `formula longer than 4096 characters` / `nests deeper than 64 levels` | split into `values` |
| `unexpected character` / `unexpected 'x'` / `invalid number` | syntax error at the column |

## Flows

| Message | Fix |
|---------|-----|
| `library 'x' is not loaded` / `library 'x' 0.2.0 is not loaded` | pass the library on the command line or put it next to the flow or into a folder `libraries` next to the flow's folder |
| `expected a string or an object, got …` | an entry of `libraries` is `"<id>"` or `{ "id": …, "version": … }` |
| `the flow was made with library 'x' 0.2.0, but 0.3.0 is loaded: check the results` (warning) | compare the results, then write the loaded version into the flow's `libraries`, or load the library it was made with |
| `unknown node type 'x'` | full id from `gfc_catalog.py libraries` |
| `'x' is not a valid node id` / `node 'x' already exists` | unique id without `.`, `[`, `]` |
| `node type 'x' has no parameter 'y'` | only declared parameter names |
| `unknown node 'x'` / `node 'x' (type) has no pin 'y'` | check ids and pin names |
| `pins are written as 'node.pin' or 'node.pin[index]'` | fix the reference syntax |
| `'x' is not an output pin` / `… not an input pin` | `from` is the output, `to` the input; mind the library's data direction |
| `unknown link type 'x'` | full id from `gfc_catalog.py libraries`; a variant's `id` counts exactly as written in the library |
| `link type 'x' has no parameter 'y'` | only parameters the link type declares |
| `a link without a type has no parameters` | add `type`, or remove `parameters` |
| `link type 'x' carries a, the pins carry b` | choose a link type for the pins' pin type |
| `pin types differ` | connect pins of the same pin type |
| `connectors do not fit: cee32 into cee125` | choose a node type or outlet with the same connector; for a typed link, a link type or variant whose `connectors` fit both pins |
| `'x' is already connected` | one link per pin: use another group member or another distributor |
| `pin index n is out of range, 'x.y' has n pin(s)` | zero-based index `< count` |
| `linking 'a' to 'b' would create a cycle` | flows are acyclic |
| `node 'x' does not exist` (`/checks/…`) | the node was renamed or removed: use its id, or remove the check if the user agrees |
| `node 'x' (type) has no parameter, value or output field 'y'` | see `gfc_catalog.py libraries`; consumers often only have output fields: `x.supply.P` |
| `unknown name 'P': a check of a flow names a node first` | `main.P` |
| `'x' is a node, not a pin group` | write `x.P` without `[…]` |
| `formulas cannot name the node 'food court'` | give the node an id such as `food_court`, also in its links |
| `index label expected` (`main.outlets[0].P`) | input pins cannot be read: name the node that feeds the pin |
