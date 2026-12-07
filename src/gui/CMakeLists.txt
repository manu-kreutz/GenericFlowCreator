# ==================================================================================================
# GenericFlowCreator - graphical front-end (GUI-001)
# ==================================================================================================
# Purpose  : The node editor. Currently a placeholder that only prints its version; GLFW, Vulkan
#            and Dear ImGui are added in the GUI implementation step (GUI-001, GUI-007).
# Provides : executable gfc_gui (file name GenericFlowCreator)
# Depends  : private gfc::core
# Usage    : build/<preset>/src/gui/GenericFlowCreator
# ==================================================================================================

# --- Executable -----------------------------------------------------------------------------------
add_executable(gfc_gui main.cpp)
set_target_properties(gfc_gui PROPERTIES OUTPUT_NAME GenericFlowCreator)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(gfc_gui PRIVATE gfc::core gfc::project_warnings)

# --- Install --------------------------------------------------------------------------------------
install(TARGETS gfc_gui RUNTIME DESTINATION bin)
