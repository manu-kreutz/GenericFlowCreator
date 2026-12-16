#!/usr/bin/env bash
# Runs in the container on every start (devcontainer.json "postStartCommand").
#
# Lets the user open the GPU render nodes that "--device=/dev/dri" passes in from the host, so Vulkan
# uses the host's GPU instead of the software renderer llvmpipe. The nodes keep the host's group id,
# which has no name in the container; changing their mode affects only the container's own copies of
# the device nodes, never the host's. Without a GPU (no /dev/dri/renderD*) nothing is changed, and
# Vulkan falls back to llvmpipe.
#
# Usage: .devcontainer/post_start.sh
set -euo pipefail

shopt -s nullglob
render_nodes=(/dev/dri/renderD*)
if ((${#render_nodes[@]} == 0)); then
    echo "post_start: no GPU render node in /dev/dri, Vulkan uses the software renderer llvmpipe"
    exit 0
fi
sudo chmod a+rw "${render_nodes[@]}"
echo "post_start: GPU render node(s) ${render_nodes[*]} usable for Vulkan"
