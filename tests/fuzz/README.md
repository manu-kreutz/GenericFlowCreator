# Fuzz tests

One target per input path a person or external data can reach (TST-004): command-line arguments,
JSON documents, quantity strings and formulas. Targets use the libFuzzer entry point
`LLVMFuzzerTestOneInput`, so the engine can be exchanged; the engine is AFL++ (preset `gcc-fuzz`,
run with `tools/fuzz.sh build/gcc-fuzz 60`). In every other preset a replay driver
(`support/replay_main.cpp`) runs each corpus in `corpus/<target>` as an ordinary CTest test.

Invariants checked by the targets: no crash, no sanitizer finding, every error is located inside the
input, and every successful evaluation has the size of its checked type.

```mermaid
flowchart LR
    afl(["AFL++"]) -- "mutated inputs" --> target["LLVMFuzzerTestOneInput"]
    corpus[/"corpus/&lt;target&gt;"/] -- "replay driver (CTest)" --> target
    target --> api["parseArguments · Json::parse · parseQuantity · compile + evaluate"]
    api --> invariants{"invariants hold?"}
    invariants -- "no" --> crash(["abort → finding"])
```
