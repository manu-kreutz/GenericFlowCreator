# Fuzz tests

One target per input path a person or external data can reach (TST-004). Targets use the libFuzzer
entry point `LLVMFuzzerTestOneInput`, so the engine can be exchanged; the engine is AFL++ (preset
`gcc-fuzz`, run with `tools/fuzz.sh build/gcc-fuzz 60`). In every other preset a replay driver
(`support/replay_main.cpp`) runs each corpus in `corpus/<target>` as an ordinary CTest test.

| Target | Attack area | Input is read as | Invariants (besides: no crash, no sanitizer finding) |
|--------|-------------|------------------|-------------------------------------------------------|
| `cli_arguments` | user interaction | command line, one argument per line | a rejected command line has a message |
| `json_document` | user files | JSON text | write + parse gives back the same tree |
| `quantity` | user input | quantity text, e.g. `2.5 kW` | errors are located inside the input |
| `formula` | user files | formula text | every evaluation has the size of its checked type |
| `library_file` | user files | a library | a rejected library reports an error in the input; every node type of an accepted library can be placed and evaluated, so its formulas and checks run |
| `flow_file` | user files | a flow, against the power library of `examples/` | a rejected flow reports an error in the input; an accepted flow evaluates; save + load gives back the same flow |
| `edit_session` | user interaction | a script of edits on the festival flow: add/remove node, set parameter, connect, disconnect | a refused edit says why; after every accepted edit the flow evaluates and save + load gives back the same flow |
| `settings_file` | user files | the GUI settings file (JSON) | reading never fails; what was read is written and read back unchanged and without warnings |
| `recovery_file` | user files | the file with unsaved changes that a crash left behind (JSON), restored into the power example | what was read is written and read back unchanged; every restored flow evaluates, and each flow that cannot be restored is a problem |

`edit_session` reads its input with a small byte reader: one byte selects the edit, names are mostly
picked from what exists (node ids, parameter and pin names), so edits reach deep into the rules, and
about one in eight is typed freely, so invalid input is covered as well.

Every input that once found a bug stays in the corpus as `regression_*`, so it runs as a test in
every build.

```mermaid
flowchart LR
    afl(["AFL++"]) -- "mutated inputs" --> target["LLVMFuzzerTestOneInput"]
    corpus[/"corpus/&lt;target&gt;"/] -- "replay driver (CTest)" --> target
    target --> api["parseArguments · Json::parse · parseQuantity · compile + evaluate · addLibrary · decodeFlow · edit operations · decodeSettings · decodeRecovery"]
    api --> invariants{"invariants hold?"}
    invariants -- "no" --> crash(["abort → finding"])
```
