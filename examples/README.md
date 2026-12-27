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
