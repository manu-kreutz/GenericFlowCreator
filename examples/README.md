# Examples

Libraries and flows that show what GFC does and that the system tests run. `power/` contains the first
use case: the library `power.events.json` (three-phase pin type, consumers, distributors, generator,
with rules for phase current and imbalance, and H07RN-F cables in the standard sizes 5G1.5 to 5G35
with checks for current-carrying capacity, voltage drop and loop impedance) and the flow
`festival.json`, whose links are cables except the one to the fridge. The 75 m cable to the food court
drops more than 3 % of the voltage, so the evaluation warns about it.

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
