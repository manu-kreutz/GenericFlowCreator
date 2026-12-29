# A graphics device that fails

Tests that the node editor survives the loss of its graphics device (GUI-013). `lost_device_layer.cpp` is a Vulkan
layer: a library that the Vulkan loader puts between a program and its driver. It passes everything on until a device
has shown some frames, and then answers like the driver of a lost device. So the real editor runs with a real driver
(Mesa's software driver, on a virtual display), and no code of the editor exists only for the test. The layer is never
installed or shipped.

```mermaid
flowchart LR
    ctest(["ctest"]) --> script["tools/smoke_test_gui.sh<br/>--lost-device"] --> editor["GenericFlowCreator"]
    editor --> validation["validation layer<br/>reports wrong use of Vulkan"] --> layer["lost_device_layer<br/>lets the device fail"] --> driver["lavapipe"]
```

The script starts the editor once for each case and checks its exit code, its log and that the validation layer has
nothing to say:

| Case | Expected |
|------|----------|
| the device is lost once | the editor goes on |
| the surface of the window is lost once | the editor goes on |
| the device is lost, and the next two attempts to create one fail | the editor goes on after the third |
| three devices are lost, one after the other | the editor ends with a message |

The limit of 30 s and what happens to unsaved changes are covered by the unit tests (`GraphicsRecovery`, `Application`
and `ExampleLayer`), which need no driver.

```bash
ctest --preset gcc-debug -R lost_device
```

The test runs on Linux only, and not in builds with sanitizers, because they would check the driver, too.
