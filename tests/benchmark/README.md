# Benchmark

Shows how loading, saving, evaluating, editing and drawing scale with the size of a flow. `gfc_benchmark`
generates power plans from the example library (distribution boxes, sub-distributors, consumers and typed
cables), measures each step and prints a table. No window is opened, and the time of the GPU is not included.

```bash
cmake --workflow --preset gcc-release
build/gcc-release/tests/benchmark/gfc_benchmark              # the default sizes
build/gcc-release/tests/benchmark/gfc_benchmark 1000 5000    # these numbers of nodes
```

The requirements PRF-001 to PRF-004 say how fast GFC has to be: with 1,000 nodes, load in under 100 ms, show an edit
in under 33 ms and draw a frame in under 2 ms.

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

## Measurements

Measured on 2026-12-23 with the `gcc-release` preset, both times on the same computer (Linux, 16 CPU threads).
Add a new table here when a change affects the times noticeably.

After the lookups got an index and an undo step stores only what changed (branch `perf/large-flows`):

| Nodes | Load | Save | Evaluate | Edit + frame | Draw all | Draw detail | Unsaved? | Undo step |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 116 | 2.8 ms | 0.9 ms | 1.9 ms | 2.2 ms | 0.06 ms | 0.04 ms | 0.003 ms | 1.0 KiB |
| 1160 | 6.7 ms | 3.0 ms | 11.5 ms | 16.7 ms | 0.25 ms | 0.24 ms | 0.023 ms | 1.1 KiB |
| 2320 | 12.9 ms | 6.1 ms | 23.2 ms | 34.4 ms | 0.51 ms | 0.54 ms | 0.049 ms | 1.8 KiB |
| 9280 | 53.1 ms | 27.4 ms | 98.9 ms | 161.8 ms | 2.59 ms | 2.79 ms | 0.329 ms | 0.9 KiB |

Before, on commit `39768b0`; the largest plan was not measured:

| Nodes | Load | Save | Evaluate | Edit + frame | Draw all | Draw detail | Unsaved? | Undo step |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 116 | 5.2 ms | 0.7 ms | 1.7 ms | 2.8 ms | 0.22 ms | 0.35 ms | 0.002 ms | 104.2 KiB |
| 1160 | 221.5 ms | 6.2 ms | 14.1 ms | 31.4 ms | 5.55 ms | 12.70 ms | 0.015 ms | 1107.3 KiB |
| 2320 | 922.1 ms | 19.4 ms | 36.0 ms | 96.0 ms | 22.26 ms | 52.60 ms | 0.035 ms | 2238.1 KiB |

## Flow diagram

```mermaid
flowchart LR
    plan["powerPlan(boxes)"] --> files[/"temporary folder<br/>library + plan.json"/]
    files --> load["app::load"] --> evaluate["engine::evaluate"]
    files --> session["editor::Session<br/>edit · update · paint"]
    load & evaluate & session --> table(["table"])
```
