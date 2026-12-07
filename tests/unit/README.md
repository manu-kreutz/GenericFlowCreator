# Unit tests

GoogleTest tests per module, in a directory per module (`core`, `units`, `data`, `io`, `expr`,
`model`, `engine`, `app`, `cli`). They cover every error message of the decoders and the checker,
the kind rules, the edit rules and all corner cases needed for the branch coverage gate. Contract
violations are tested with `EXPECT_CONTRACT_VIOLATION` (TST-005). The engine and app tests load the
real files in `examples/` (integration level).

```mermaid
flowchart LR
    test["TEST(...)"] -- "import gfc.&lt;module&gt;" --> module["module under test"]
    test -- "GFC_EXAMPLES_DIR" --> examples[/"examples/"/]
    module -- "contract violated" --> handler["throwing handler<br/>(tests/support)"] --> expect["EXPECT_CONTRACT_VIOLATION"]
```
