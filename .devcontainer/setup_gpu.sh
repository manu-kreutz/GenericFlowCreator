#!/usr/bin/env bash
# Adds the host's GPUs to the dev container, so Vulkan renders on the GPU instead of the CPU (llvmpipe).
# Runs on every container start (devcontainer.json "postStartCommand"); does nothing without a GPU.
# The kernel lists the GPUs in /sys/class/drm; their nodes are created only in the container.
set -uo pipefail
shopt -s nullglob

for gpu in /sys/class/drm/renderD*; do
    device="/dev/dri/$(basename "${gpu}")"
    if [[ ! -e ${device} ]]; then
        IFS=: read -r major minor <"${gpu}/dev"
        sudo mkdir -p /dev/dri
        sudo mknod "${device}" c "${major}" "${minor}"
    fi
    sudo chmod a+rw "${device}"
done
exit 0
