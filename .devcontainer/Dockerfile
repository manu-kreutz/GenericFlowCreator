# GenericFlowCreator dev container (requirements DEV-001, DEV-002)
#
# The complete toolchain lives in this image; nothing is installed on the host.
# The same image is used by the CI (PLT-006). Build context: repository root (see devcontainer.json).
# Base: official GCC image (Debian trixie) -> latest GCC release (PLT-004).
ARG GCC_VERSION=16.2.0
FROM gcc:${GCC_VERSION}

ARG LLVM_VERSION=23
ARG CMAKE_VERSION=4.5.1
ARG DOXYGEN_VERSION=1.18.0
ARG AFLPLUSPLUS_VERSION=v5.03c
ARG ACTIONLINT_VERSION=1.7.12
ARG NODE_MAJOR=22
ARG USER_NAME=flow
ARG USER_UID=1000
ARG USER_GID=1000

ENV DEBIAN_FRONTEND=noninteractive
SHELL ["/bin/bash", "-o", "pipefail", "-c"]

# --- Base tools, debugger, Python tooling, GLFW/Vulkan development packages (GUI-007) ---
# Vulkan: loader, headers, validation layers, shader compiler (Mesa drivers: next step, from backports).
# GLFW:   X11 + Wayland development headers.
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        sudo git curl wget gnupg ca-certificates lsb-release xz-utils unzip \
        ninja-build gdb ccache graphviz flex bison \
        python3 python3-pip python3-venv pipx \
        libvulkan-dev vulkan-tools vulkan-validationlayers glslang-tools spirv-tools \
        libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxkbcommon-dev \
        libwayland-dev wayland-protocols extra-cmake-modules pkg-config \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# --- Current Mesa Vulkan drivers from Debian backports ---
# The Mesa of the Debian release is older than many current GPUs: it does not drive them (e.g. Intel
# Panther Lake: "requires INTEL_FORCE_PROBE") and Vulkan falls back to llvmpipe on the CPU. Backports
# carry the current Mesa release with the open drivers of every vendor that has one: Intel (anv),
# AMD (radv), NVIDIA with the open kernel driver (nvk), virtual machines (venus) and lavapipe.
RUN BACKPORTS="$(. /etc/os-release && echo "${VERSION_CODENAME}")-backports" \
    && echo "deb http://deb.debian.org/debian ${BACKPORTS} main" > /etc/apt/sources.list.d/backports.list \
    && apt-get update \
    && apt-get install -y --no-install-recommends -t "${BACKPORTS}" mesa-vulkan-drivers \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# --- LLVM tooling only (clangd, clang-tidy, clang-format); GCC is the build compiler (D-1) ---
RUN wget -qO /tmp/llvm.sh https://apt.llvm.org/llvm.sh \
    && bash /tmp/llvm.sh ${LLVM_VERSION} \
    && apt-get install -y --no-install-recommends \
        clangd-${LLVM_VERSION} clang-tidy-${LLVM_VERSION} clang-format-${LLVM_VERSION} \
    && ln -sf /usr/bin/clangd-${LLVM_VERSION} /usr/local/bin/clangd \
    && ln -sf /usr/bin/clang-tidy-${LLVM_VERSION} /usr/local/bin/clang-tidy \
    && ln -sf /usr/bin/clang-format-${LLVM_VERSION} /usr/local/bin/clang-format \
    && ln -sf /usr/bin/run-clang-tidy-${LLVM_VERSION} /usr/local/bin/run-clang-tidy \
    && rm /tmp/llvm.sh \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# --- CMake 4.x (PLT-003) ---
RUN ARCH="$(uname -m)" \
    && curl -fsSL --retry 5 --retry-all-errors --retry-delay 3 -o /tmp/download.tar.gz "https://github.com/Kitware/CMake/releases/download/v${CMAKE_VERSION}/cmake-${CMAKE_VERSION}-linux-${ARCH}.tar.gz" \
    && tar -xzf /tmp/download.tar.gz --strip-components=1 -C /usr/local \
    && rm /tmp/download.tar.gz

# --- Doxygen (DOC-001); prebuilt binary for x86_64, built from source on other architectures ---
RUN if [ "$(uname -m)" = "x86_64" ]; then \
        curl -fsSL --retry 5 --retry-all-errors --retry-delay 3 -o /tmp/download.tar.gz "https://github.com/doxygen/doxygen/releases/download/Release_${DOXYGEN_VERSION//./_}/doxygen-${DOXYGEN_VERSION}.linux.bin.tar.gz" \
        && tar -xzf /tmp/download.tar.gz -C /tmp \
        && install -m 0755 /tmp/doxygen-${DOXYGEN_VERSION}/bin/doxygen /usr/local/bin/doxygen; \
    else \
        git clone --depth 1 --branch "Release_${DOXYGEN_VERSION//./_}" https://github.com/doxygen/doxygen.git /tmp/doxygen-src \
        && cmake -S /tmp/doxygen-src -B /tmp/doxygen-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
        && cmake --build /tmp/doxygen-build \
        && install -m 0755 /tmp/doxygen-build/bin/doxygen /usr/local/bin/doxygen; \
    fi \
    && rm -rf /tmp/doxygen* /tmp/download.tar.gz

# --- AFL++ fuzzing engine in GCC plugin mode (TST-004, D-10) ---
RUN git clone --depth 1 --branch "${AFLPLUSPLUS_VERSION}" https://github.com/AFLplusplus/AFLplusplus.git /tmp/aflplusplus \
    && make -C /tmp/aflplusplus -j"$(nproc)" NO_PYTHON=1 NO_NYX=1 NO_UTF=1 all \
    && make -C /tmp/aflplusplus -f GNUmakefile.gcc_plugin \
    && make -C /tmp/aflplusplus install NO_PYTHON=1 NO_NYX=1 \
    && rm -rf /tmp/aflplusplus \
    && test -x /usr/local/bin/afl-g++-fast

# --- actionlint for GitHub Actions workflows (DEV-011) ---
RUN ARCH="$(uname -m | sed -e 's/x86_64/amd64/' -e 's/aarch64/arm64/')" \
    && curl -fsSL --retry 5 --retry-all-errors --retry-delay 3 -o /tmp/download.tar.gz "https://github.com/rhysd/actionlint/releases/download/v${ACTIONLINT_VERSION}/actionlint_${ACTIONLINT_VERSION}_linux_${ARCH}.tar.gz" \
    && tar -xzf /tmp/download.tar.gz -C /usr/local/bin actionlint \
    && rm /tmp/download.tar.gz

# --- Sphinx documentation toolchain (DOC-001), pinned in docs/requirements.txt (shared with the CI) ---
COPY docs/requirements.txt /tmp/docs-requirements.txt
RUN python3 -m venv /opt/docs-venv \
    && /opt/docs-venv/bin/pip install --no-cache-dir -r /tmp/docs-requirements.txt \
    && ln -sf /opt/docs-venv/bin/sphinx-build /usr/local/bin/sphinx-build \
    && rm /tmp/docs-requirements.txt

# --- Python based tools: pre-commit (DEV-004), gcovr (TST-002), cmake-format ---
ENV PIPX_HOME=/opt/pipx PIPX_BIN_DIR=/usr/local/bin
RUN pipx install pre-commit \
    && pipx install gcovr \
    && pipx install cmakelang \
    && pipx inject cmakelang pyyaml

# --- jsonschema: compares the JSON schemas with the decoder (tests/system/compare_schemas.py, DOC-005) ---
RUN apt-get update \
    && apt-get install -y --no-install-recommends python3-jsonschema \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# --- Virtual display for the smoke test of the packaged node editor (tools/smoke_test_gui.sh, DEV-010) ---
RUN apt-get update \
    && apt-get install -y --no-install-recommends xvfb \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# --- Node.js (runtime for the Claude Code CLI used by the VS Code extension, DEV-003) ---
RUN curl -fsSL --retry 5 --retry-all-errors --retry-delay 3 "https://deb.nodesource.com/setup_${NODE_MAJOR}.x" | bash - \
    && apt-get install -y --no-install-recommends nodejs \
    && npm install -g @anthropic-ai/claude-code \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# The GCC image installs its toolchain to /usr/local; make it the system default for tools that look at /usr/bin.
RUN ln -sf /usr/local/bin/gcc /usr/bin/gcc \
    && ln -sf /usr/local/bin/g++ /usr/bin/g++ \
    && ln -sf /usr/local/bin/gcov /usr/bin/gcov \
    && echo "/usr/local/lib64" > /etc/ld.so.conf.d/gcc.conf \
    && ldconfig

# --- Non-root user with the host's UID/GID so files in the bind-mounted workspace keep the right owner ---
RUN groupadd --gid ${USER_GID} ${USER_NAME} 2>/dev/null || true \
    && useradd --uid ${USER_UID} --gid ${USER_GID} -m -s /bin/bash ${USER_NAME} \
    && echo "${USER_NAME} ALL=(ALL) NOPASSWD:ALL" > /etc/sudoers.d/${USER_NAME} \
    && chmod 0440 /etc/sudoers.d/${USER_NAME}

ENV CC=gcc CXX=g++ CPM_SOURCE_CACHE=/home/${USER_NAME}/.cache/cpm
ENV DEBIAN_FRONTEND=dialog

USER ${USER_NAME}
WORKDIR /home/${USER_NAME}

# Create the cache folders as the user. Otherwise Docker creates ~/.cache as root when it mounts
# the CPM cache volume at ~/.cache/cpm, and tools such as pre-commit cannot write to ~/.cache.
# A new, empty volume also takes over the owner of the folder it is mounted on.
RUN mkdir -p /home/${USER_NAME}/.cache/cpm
