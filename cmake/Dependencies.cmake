# --- Add 3rd party libraries ---
# CPMAddPackage(
#   NAME SFML
#   GITHUB_REPOSITORY SFML/SFML
#   GIT_TAG 3.0.2
# )

# CPMAddPackage(
#   NAME imgui
#   GITHUB_REPOSITORY ocornut/imgui
#   GIT_TAG v1.91.9b
# )

# # set(IMGUI_DIR "/workspaces/GenericFlowCreator/build/cpm_packages/imgui/1741")
# # message(STATUS "IMGUI_DIR -> ${IMGUI_DIR}")
# message(STATUS "imgui_SOURCE_DIR -> ${imgui_SOURCE_DIR}")

# CPMAddPackage(
#   NAME ImGui-SFML
#   GITHUB_REPOSITORY Caerind/imgui-sfml
#   GIT_TAG master
#   OPTIONS
#     "IMGUI_DIR=${imgui_SOURCE_DIR}"
#     # "IMGUI_DIR=${IMGUI_DIR}"
# )

CPMAddPackage(
  NAME nlohmann_json
  GITHUB_REPOSITORY nlohmann/json
  GIT_TAG v3.12.0
)

CPMAddPackage(
  NAME spdlog
  GITHUB_REPOSITORY gabime/spdlog
  GIT_TAG v1.17.0
)
