# Examples

Libraries and flows that show what GFC does and that the system tests run. `power/` contains the first
use case: the library `power.events.json` (three-phase pin type, consumers, distributors, generator,
with rules for phase current and imbalance) and the flow `festival.json`.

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
