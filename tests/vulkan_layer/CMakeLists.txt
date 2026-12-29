# ==================================================================================================
# tests/vulkan_layer - a graphics device that fails (GUI-013)
# ==================================================================================================
# Purpose  : Starts the real node editor on a virtual display with a Vulkan layer that lets its
#            graphics device fail, and with Vulkan's validation layer, which reports a wrong use of
#            Vulkan while the device is replaced.
# Inputs   : target gfc_gui; tools/smoke_test_gui.sh, which needs Xvfb and lavapipe (dev container)
#            Without Xvfb or the validation layer (an older dev container) the test is skipped; in CI
#            that is an error.
# Provides : library gfc_lost_device_layer, never installed; CTest test system.gui.lost_device
# Usage    : ctest --preset gcc-debug -R lost_device
# ==================================================================================================

# --- Layer ----------------------------------------------------------------------------------------
add_library(gfc_lost_device_layer MODULE lost_device_layer.cpp)
target_link_libraries(gfc_lost_device_layer PRIVATE Vulkan::Headers gfc::project_warnings)
# The loader closes the library with the Vulkan instance, but the layer counts across all instances of a run.
target_link_options(gfc_lost_device_layer PRIVATE LINKER:-z,nodelete)
# The Vulkan loader finds the library through the description next to it.
configure_file(lost_device_layer.json lost_device_layer.json COPYONLY)

# --- Test -----------------------------------------------------------------------------------------
add_test(
    NAME system.gui.lost_device
    COMMAND
        ${PROJECT_SOURCE_DIR}/tools/smoke_test_gui.sh --lost-device
        $<TARGET_FILE_DIR:gfc_lost_device_layer> $<TARGET_FILE:gfc_gui>
        ${PROJECT_SOURCE_DIR}/examples
)
set_tests_properties(
    system.gui.lost_device PROPERTIES FIXTURES_REQUIRED "${GFC_TEST_FIXTURES}" TIMEOUT 120
)
if (NOT DEFINED ENV{CI})
    set_tests_properties(system.gui.lost_device PROPERTIES SKIP_RETURN_CODE 77)
endif ()
