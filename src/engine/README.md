# gfc.engine

Evaluates a flow: every node after the nodes linked into it. For each node the engine builds the
environment (parameters and the values arriving at its inputs), evaluates the named values, then the
output fields, then the checks. After the nodes, every typed link is evaluated with its parameters and
the fields that travel over it: its values, its caption and its checks (`LinkResult`, e.g. a cable's
current-carrying capacity and voltage drop). A link type only checks; it changes nothing that flows.
The checks of the flow itself come last (`FlowResult`). Their formulas are compiled for the nodes the flow has now and
read the results and parameters of all nodes.
Errors stay local to the node or link that caused them, so the rest of the flow is still evaluated. `formatValue` shows results in readable units, e.g. `[L1 6 kW, L2 5 kW, L3 2 kW]`.

## Component diagram

```mermaid
flowchart TB
    engine["gfc.engine (gfc_engine)<br/>evaluate · formatValue · Evaluation · NodeResult · LinkResult · FlowResult"] --> model["gfc.model"]
    model --> expr["gfc.expr"]
    front["gfc.cli · GUI"] --> engine
```

## Flow diagram

```mermaid
flowchart TB
    input["Catalog + Flow"] -- "evaluationOrder (topological)" --> order["node order"]
    order --> env["inputEnvironment<br/>parameters + linked outputs"]
    env --> values["values"] --> outputs["outputs<br/>stored for linked nodes"] --> checks["checks<br/>passed / message"]
    outputs -. "next node" .-> env
    checks --> result["Evaluation<br/>NodeResult per node<br/>LinkResult per typed link<br/>FlowResult"]
    outputs -. "fields over a typed link" .-> link["link values → caption → checks"] --> result
    result -. "values of all nodes" .-> flow_checks["checks of the flow"] --> result
```
