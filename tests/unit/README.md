# Unit tests

GoogleTest tests per module, in a directory per module (`core`, `units`, `data`, `io`, `expr`,
`model`, `engine`, `app`, `cli`, and for the GUI `ui`, `editor`, `gui`). They cover every error
message of the decoders and the checker, the kind rules, the edit rules and all corner cases needed
for the branch coverage gate. Contract
violations are tested with `EXPECT_CONTRACT_VIOLATION` (TST-005). The engine and app tests load the
real files in `examples/` (integration level).

```mermaid
flowchart LR
    test["TEST(...)"] -- "import gfc.&lt;module&gt;" --> module["module under test"]
    test -- "GFC_EXAMPLES_DIR" --> examples[/"examples/"/]
    module -- "contract violated" --> handler["throwing handler<br/>(tests/support)"] --> expect["EXPECT_CONTRACT_VIOLATION"]
```

The GUI tests come in two kinds. `ui` and `editor` test the ImGui-free logic directly. `gui` tests the
workbench, settings and panels; `editor_layer_test.cpp` draws real ImGui frames without a renderer
(`HeadlessImGui`) and drives them like a user: mouse positions and buttons, key presses, keyboard
navigation through menus, dialogs and panels. Two details of ImGui matter when writing such tests: a
field focused when a dialog appears takes keys one frame later, and the keyboard cursor stays hidden
in a popup opened with the mouse until an arrow key is pressed, so Enter alone does not activate the
first item (the first arrow key shows the cursor and moves it).

Templates that contain `contract_assert` are run through non-template functions of the module that
instantiate them (e.g. `Workbench::run(command)`), not called from the test file (decision D-23).
