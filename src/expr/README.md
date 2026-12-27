# gfc.expr

The formula language of node types: `sum(outlets[*].P)`, `max(I) <= I_rated`,
`if(positions(phases) == phase, P, 0 W)`. Formulas are parsed into a flat syntax tree (children
before parents), checked once when a library is loaded (dimension, kind and shape of every
sub-expression) and evaluated many times. Only the checks of a flow are checked at every evaluation, because its nodes
may have changed. Neither checking nor evaluation recurses, so deeply nested
or very long formulas are safe.

Comparisons treat numbers that differ by at most 1e-9 of the larger one as equal
(`COMPARISON_TOLERANCE`), so a current of exactly 32 A does not exceed a rating of 32 A because of a
rounding error. The tolerance is relative: compare `a <= b`, not `a - b <= 0`, where rounding errors remain.

| Partition | Purpose |
|-----------|---------|
| `:syntax` | tokenizer, recursive-descent parser with a nesting limit, `Syntax`, `FormulaError` |
| `:types` | `Type`, `Scope`, `Value`, `isAssignable`, `describe`, `isTrue` |
| `:check` | type inference and the kind rules, `check`, `compile` |
| `:evaluate` | evaluation with per-node errors, `Environment`, `evaluate` |

## Component diagram

```mermaid
flowchart TB
    subgraph expr["gfc.expr (gfc_expr)"]
        syntax[":syntax"]
        types[":types"]
        check[":check"]
        evaluate[":evaluate"]
        check --> syntax & types
        evaluate --> check
    end
    expr --> units["gfc.units"]
    model["gfc.model"] -- "compile at load time" --> expr
    engine["gfc.engine"] -- "evaluate per node" --> expr
```

## Flow diagram

```mermaid
flowchart LR
    text[/"'max(I) <= I_rated'"/] -- "tokenize" --> tokens["tokens"]
    tokens -- "Parser" --> syntax["Syntax<br/>flat nodes"]
    scope["Scope<br/>names → types"] --> checker
    syntax -- "Checker" --> checker["CheckedExpression<br/>type per node"]
    checker -- "once, when the library loads" --> stored["NodeType"]
    env["Environment<br/>values of the node"] --> evaluator
    stored -- "Evaluator, every evaluation" --> evaluator["Value or FormulaError"]
```
