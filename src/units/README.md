# gfc.units

The type system of physical quantities (§5 of the requirements). At compile time a catalogue lists
every base dimension, quantity kind and unit; each entry is verified against **mp-units**
(`static_assert` on the dimension, conversion factors computed by mp-units). At runtime the
`Registry`, generated from the catalogue and extended by libraries, parses and formats quantities
such as `2.5 kW` or `ohm/m` (UNT-001 … UNT-005). mp-units is used only inside this module.

| Partition | Purpose |
|-----------|---------|
| `:dimension` | `Dimension`: exponents of the 7 SI base dimensions, checked arithmetic |
| `:catalogue` | built-in kinds and units, verified by mp-units at compile time |
| `:registry` | `Registry`, `Kind`, `Unit`, `KindId`: the runtime bridge, extensible by libraries |
| `:quantity` | `Quantity`, `parseUnit`, `parseQuantity`, `formatValue` |

## Component diagram

```mermaid
flowchart TB
    subgraph units["gfc.units (gfc_units)"]
        catalogue[":catalogue"]
        dimension[":dimension"]
        registry[":registry"]
        quantity[":quantity"]
        catalogue --> dimension
        registry --> catalogue & dimension
        quantity --> registry
    end
    catalogue -. "compile time" .-> mp[("mp-units")]
    units --> core["gfc.core"]
    expr["gfc.expr · gfc.model"] --> units
```

## Flow diagram

```mermaid
flowchart LR
    mp[("mp-units")] -- "static_assert, factors" --> catalogue["catalogue::KINDS / UNITS"]
    catalogue -- "Registry::builtin()" --> registry["Registry"]
    library[/"library: kinds, units"/] -- "addKind / addUnit" --> registry
    text[/"'2.5 kW'"/] -- "parseQuantity" --> quantity["Quantity<br/>2500 · m²·kg·s⁻³ · power"]
    registry --> quantity
    quantity -- "formatValue" --> shown[/"'2.5 kW'"/]
```
