# Test support

Infrastructure shared by all test executables. `contract_violation_handler.cpp` replaces the C++26
contract violation handler with one that throws `gfc::test::ContractViolation`, so tests can check
with `EXPECT_CONTRACT_VIOLATION(statement)` (from `contract_violation.hpp`) that invalid calls are
caught by a precondition (TST-005, D-7).

```mermaid
flowchart LR
    call["call that violates GFC_PRE"] --> handler["handle_contract_violation<br/>(test version)"]
    handler -- "throw ContractViolation" --> macro["EXPECT_CONTRACT_VIOLATION"] --> pass(["test passes"])
```
