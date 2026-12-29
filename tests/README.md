# Tests

All automated tests (TST-001 … TST-006). Every directory is registered with CTest, so
`ctest --preset gcc-debug` runs everything; the `gcc-asan-ubsan` and `gcc-tsan` presets run the same
tests under the sanitizers, and `gcc-coverage` measures branch coverage (goal 95 %, gate 94 %).

| Directory | Level | What |
|-----------|-------|------|
| [unit](unit) | unit, component, integration | one test executable per module; the engine and app tests run the festival example end to end |
| [system](system) | system | the real `gfc-cli` executable on the examples and on invalid files |
| [vulkan_layer](vulkan_layer) | system | the real node editor on a virtual display, with a graphics device that fails (Linux) |
| [fuzz](fuzz) | fuzz | every input path: command line, JSON, quantity strings, formulas |
| [benchmark](benchmark) | performance | how loading, evaluating, editing and drawing scale with the size of a flow |
| [support](support) | – | shared test infrastructure (throwing contract violation handler) |

```mermaid
flowchart LR
    ctest(["ctest"]) --> unit["unit tests<br/>GoogleTest"] & system["system tests<br/>gfc-cli"] & replay["fuzz corpora<br/>replay driver"]
    unit --> modules["gfc.* modules"]
    system --> cli["gfc-cli"]
    replay --> targets["fuzz targets"]
    afl(["AFL++ (gcc-fuzz)"]) --> targets
```
