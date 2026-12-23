# Benchmark

Shows how loading, saving, evaluating, editing and drawing scale with the size of a flow. `gfc_benchmark`
generates power plans from the example library (distribution boxes, sub-distributors, consumers and typed
cables), measures each step and prints a table. No window is opened, and the time of the GPU is not included.

```bash
cmake --workflow --preset gcc-release
build/gcc-release/tests/benchmark/gfc_benchmark              # the default sizes
build/gcc-release/tests/benchmark/gfc_benchmark 1000 5000    # these numbers of nodes
```

Compare only numbers from the same computer and a release build. When a flow is twice as large, every time
should about double; if it grows fourfold, something searches a whole list for every element. The usual fix
is an index (`core::PositionIndex`, `model::IndexedNodes`).

CTest runs the smallest plan as `benchmark.runs`, so the benchmark keeps working. Times are not checked there,
because they depend on the computer.

| Column | What |
|--------|------|
| Load, Save | reading, parsing and checking the files; writing the flow |
| Evaluate | all formulas and checks of the flow |
| Edit + frame | one parameter change until its frame is ready: check, undo step, evaluation, node views, hit testing |
| Draw all, Draw detail | one frame without an edit, with the whole plan in view and at 100 % zoom |
| Unsaved? | the test for unsaved changes, which the title bar does every frame |
| Undo step | memory that one parameter change adds to the undo history |

```mermaid
flowchart LR
    plan["powerPlan(boxes)"] --> files[/"temporary folder<br/>library + plan.json"/]
    files --> load["app::load"] --> evaluate["engine::evaluate"]
    files --> session["editor::Session<br/>edit · update · paint"]
    load & evaluate & session --> table(["table"])
```
