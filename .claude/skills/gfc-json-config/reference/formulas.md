# Formula language

Sources: `src/expr/syntax.cppm` (parser), `src/expr/check.cppm` (types), `src/expr/types.cppm`
(assignability). Formulas are type-checked once when the library loads; every error below is a load
error, not a run-time one. Run `gfc_catalog.py limits` for the current limits (length, nesting).

## Syntax

| Element | Examples | Notes |
|---------|----------|-------|
| literal | `0.95`, `230 V`, `2 kW`, `1.5e3 W`, `50 %` | number, optionally followed by **one** registered unit symbol |
| name | `P_phase`, `supply.P`, `outlets[*].P`, `outlets[2].P` | parameter, value, `pin.field`, group member |
| element | `P[L1]`, `supply.P[L3]` | label of the vector's index set |
| arithmetic | `+ - * /`, unary `-` | |
| power | `I^2`, `U^-1` | integer exponent only |
| comparison | `< <= > >= == !=` | values within 1e-9 of each other (relative) count as equal; write `a <= b`, not `a - b <= 0` |
| logic | `and or not` | `&& \|\|` also parse; write words (JSN-071) |
| call | `sum(x)`, `if(c, a, b)` | see functions |
| grouping | `( … )` | |

Precedence, low to high: `or` < `and` < `not` < comparisons < `+ -` < `* /` < unary `-` < `^`.
So `not P > 0 W` is `not (P > 0 W)` and `-I^2` is `-(I^2)`.

## Types

Every sub-expression has a type: **boolean** or **quantity** (dimension + optional kind), and a shape:
scalar, or vector over an index set (`power[phases]`).

### Kinds

- A literal with a unit, a parameter, a field and a value declared with `kind` are *named*.
- `+ -`, comparisons and `if` branches need equal dimensions **and**, if both are named, equal kinds:
  `P + S` → `cannot add power and apparent_power`.
- `*` and `/` give an *unnamed* result — except scaling by a **plain number** (a literal without unit),
  which keeps the kind: `P / 2` is `power`, `P / cos_phi` is unnamed (cos_phi is a named
  dimensionless parameter).
- `^n` (n ≠ 1) and `sqrt` drop the kind.
- An unnamed quantity is assignable to any kind of its dimension. To turn `power` into
  `apparent_power`, pass it through a division by a named quantity (`P / cos_phi`) or multiply by
  `1 VA / 1 W` (`P * 1 VA / 1 W`).
- A bare number compares with a dimensionless kind: `cos_phi <= 1`. A dimensioned value needs a unit:
  `P > 0 W`, never `P > 0` (JSN-073).

### Vectors

- Fields with `over` and `positions(set)` are vectors. Operations between a vector and a scalar apply
  per element; two vectors must share the index set.
- `sum min max avg` of a vector give a scalar (`sum(S_phase)`).
- `min` and `max` with **two** arguments compare them element by element: `max(P, 1 kW)` of a vector is
  a vector. Dimension and kind must fit as for `+`.
- A comparison of vectors gives a boolean vector. A check `condition` must be a **scalar** boolean:
  reduce first (`max(I) <= I_rated`, `max(P) - min(P) <= max_imbalance`).
- `if(cond, a, b)` with a vector condition gives a vector — the standard way to put a value on one
  element: `if(positions(phases) == phase, P, 0 W)`.
- An output field that is a vector accepts a scalar (broadcast to all elements).

### Pin groups

- `outlets[*].P` selects the field of every member and **must** be the direct argument of `sum`, `min`,
  `max` or `avg` (`a pin group selection ('[*]') must be reduced …`). For a vector field the result is
  still a vector (element-wise over the members): `sum(outlets[*].P)` → `power[phases]`.
- `outlets[2].P` reads one member; the index must be `< count`.
- `outlets.P` (no selector) is an error.
- Unconnected members are skipped; `sum` over nothing is 0, `min`, `max` and `avg` over nothing are an
  evaluation error. A second argument prevents it: `max(outlets[*].P, 0 W)`.
- `min` and `max` with two arguments take a pin group as one of them; all its connected members take part.

## Functions

| Function | Arity | Argument → result |
|----------|-------|-------------------|
| `sum`, `min`, `max`, `avg` | 1 | vector → scalar; group → element-wise |
| `min`, `max` | 2 | two quantities or pin groups → the smaller or larger one, element-wise |
| `abs` | 1 | quantity → same type |
| `sqrt` | 1 | quantity → halved dimension exponents (must be even), unnamed |
| `if` | 3 | boolean, quantity, quantity → quantity |
| `positions` | 1 | index set name → `[1, 2, …, n]`, dimensionless |

## Scope: what a formula may read

| Where | Reads |
|-------|-------|
| `values[i].formula` | parameters, input pin fields, values `0 … i-1`, index sets |
| `outputs` | parameters, input pin fields, all values |
| `checks` (`condition`, `{…}` in `message`) | the above plus output pin fields |
| link type `values[i].formula` | parameters, carried fields by bare name (`S`), values `0 … i-1`, index sets |
| link type `checks`, `caption` | the same with all values |
| flow `checks` | `<node id>.<parameter or value>`, `<node id>.<output pin>.<field>`, index sets |

Output pin fields are written by `outputs`, never read by values or outputs.

## Run-time errors

Overflow, division by zero and `sqrt` of a negative number are evaluation errors of the node or link, not
load errors. Guard divisors whose parameters may be zero with a check (`U_phase > 0 V`).

## Patterns

```text
sum(outlets[*].S)                               total demand of a distributor, per phase
S / U_phase                                     current per phase (declare "kind": "current")
max(outlets[*].S, f * sum(outlets[*].S))        demand with a simultaneity factor f, at least the largest load
max(I) <= I_rated                               rating check over all phases
max(P) - min(P) <= max_imbalance                imbalance check
if(positions(phases) == phase, P, 0 W)          load on one chosen phase
S_total / S_rated                               load ratio (dimensionless, unnamed)
sqrt(P^2 + Q^2)                                 magnitude; ^2 drops the kinds, so power and reactive_power mix
```
