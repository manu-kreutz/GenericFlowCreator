# System tests

Run the real `gfc-cli` executable as a user would (TST-003) and match its output and exit code with
CTest: version and help texts, usage errors, validating and evaluating the shipped examples, a library
with a type error in a formula (`data/invalid`) and an overloaded festival (`data/overloaded.json`).

```mermaid
flowchart LR
    ctest(["ctest"]) --> cli["gfc-cli validate / evaluate"]
    cli --> files[/"examples/ · data/"/]
    cli --> output["stdout · stderr · exit code"]
    output -- "PASS_REGULAR_EXPRESSION / WILL_FAIL" --> verdict(["pass / fail"])
```
