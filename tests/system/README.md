# System tests

Run the real `gfc-cli` executable as a user would (TST-003) and match its output and exit code with
CTest: version and help texts, usage errors, validating and evaluating the shipped examples, a library
with a type error in a formula (`data/invalid`) and an overloaded festival (`data/overloaded.json`).

`compare_schemas.py` keeps the JSON schemas and the decoder together (DOC-005). It changes one thing at a time in
two documents that use every member (`data/schema`) and compares what the schema and `gfc-cli validate` say. A new
member of a format therefore needs its entry in the schema and in the complete document.

That makes about 4,000 documents. `validate_documents.cpp` checks them with the code of `gfc-cli validate`, many in one
run, because starting `gfc-cli` for each takes minutes on Windows. Each document has a folder of its own: GFC looks for
missing libraries next to a document, so documents in the same folder would slow down and influence each other.

`check_report.py` runs `gfc-cli` with `--format json` and with text output on the same files (CLI-004). The report
must fit its schema and say the same as the text. `data/report` holds a library and a flow that produce every member; `data/deleted_node.json` has a check
whose node does not exist.

```mermaid
flowchart LR
    ctest(["ctest"]) --> cli["gfc-cli validate / evaluate"]
    cli --> files[/"examples/ · data/"/]
    cli --> output["stdout · stderr · exit code"]
    output -- "PASS_REGULAR_EXPRESSION / WILL_FAIL" --> verdict(["pass / fail"])
```
