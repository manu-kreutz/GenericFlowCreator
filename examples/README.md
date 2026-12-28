# Examples

Libraries and flows that show what GFC does and that the system tests run:

| Folder | Content |
|--------|---------|
| [libraries](libraries) | what can be placed: node types, link types and pin types (`gfc.library/1`) |
| [flows](flows) | what was built with it: nodes and their links (`gfc.flow/1`) |

Open the whole folder `examples` or a single flow: GFC looks for its libraries in the folder of the flow and in a
folder `libraries` next to that.

The first use case is a power plan: the library `power.events.json` (three-phase pin type, consumers, distributors, generator,
with rules for phase current and imbalance, and H07RN-F cables in the standard sizes 5G1.5 to 5G35
with checks for current-carrying capacity, voltage drop and loop impedance) and the flow
`festival.json`, whose links are cables except the one to the fridge. The 75 m cable to the food court
drops more than 3 % of the voltage, so the evaluation warns about it.

Distributors and the generator have a simultaneity factor `f_simultaneity`. Set it below 1, e.g. to `0.8` or `80 %`,
if not all loads run at full power at the same time. The example keeps the default 1.

The flow has two checks of its own: the whole plan needs at most 40 kW, the limit of the grid connection, and the
generator keeps 30 % reserve. `gfc-cli evaluate` ends with their results, and the node editor lists them under
*Problems* if they fail. Change the limits in `festival.json`:

```json
{ "condition": "sum(main.P) <= 40 kW", "message": "the plan needs {sum(main.P)}, but the grid connection allows only 40 kW" }
```

`main` is the id of a node and `P` one of its values. The limit can be a sum of several nodes, too:
`sum(food.P) + sum(stage.P) <= 30 kW`.

```mermaid
flowchart RL
    consumers["consumers"] --> food["Food court 32 A"] & stage["Stage distributor 32 A"]
    food --> main["Main distributor 125 A"]
    stage --> main
    main --> gen["Generator 100 kVA"]
```

```bash
build/gcc-debug/src/cli/gfc-cli evaluate examples
```
