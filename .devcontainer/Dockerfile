FROM ubuntu:24.04

# Avoid prompts from apt
ENV DEBIAN_FRONTEND=noninteractive

# Install dependencies
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        sudo \
        git \
        curl \
        gnupg \
        wget \
        lsb-release \
        ca-certificates \
        build-essential \
        gdb \
        g++-14 \
        clang-20 \
        clangd-20 \
        clang-format-20 \
        clang-tidy-20 \
        # C++ STL
        libc++-20-dev \
        libc++abi-20-dev \
        # Ninja build system for C++ modules support
        ninja-build \
        # SFML dependencies
        libxrandr-dev \
        libxcursor-dev \
        libxi-dev \
        libudev-dev \
        libfreetype-dev \
        libflac-dev \
        libvorbis-dev \
        libgl1-mesa-dev \
        libegl1-mesa-dev \
        libfreetype-dev \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# Install latest CMake version
RUN wget -O - https://apt.kitware.com/keys/kitware-archive-latest.asc | sudo gpg --dearmor -o /usr/share/keyrings/kitware-archive-keyring.gpg \
    && echo "deb [signed-by=/usr/share/keyrings/kitware-archive-keyring.gpg] https://apt.kitware.com/ubuntu/ $(lsb_release -cs) main" \
       | sudo tee /etc/apt/sources.list.d/kitware.list >/dev/null \
    && apt-get update \
    && apt-get install -y cmake \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# Install gemini-cli
RUN curl -fsSL https://deb.nodesource.com/setup_20.x | bash - \
    && apt-get update \
    && apt-get install -y --no-install-recommends nodejs \
    && npm install -g @google/gemini-cli \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# Register and set the new compilers & tools as default
RUN ln -sf /usr/bin/clang-20 /usr/bin/clang \
    && ln -sf /usr/bin/clang++-20 /usr/bin/clang++ \
    && ln -sf /usr/bin/clangd-20 /usr/bin/clangd \
    && ln -sf /usr/bin/g++-14 /usr/bin/g++ \
    && ln -sf /usr/bin/gcc-14 /usr/bin/gcc

# Set new user name
ARG USER_NAME=flow

# Create the user if it does not exist and set up sudo for the user
RUN if ! id -u ${USER_NAME} > /dev/null 2>&1; then \
        useradd -m -s /bin/bash ${USER_NAME}; \
    fi; \
    usermod -aG sudo ${USER_NAME}; \
    echo "${USER_NAME} ALL=(ALL) NOPASSWD:ALL" > /etc/sudoers.d/${USER_NAME}; \
    chmod 0440 /etc/sudoers.d/${USER_NAME}

# Switch to non-root user
USER ${USER_NAME}

# Set working directory
WORKDIR /home/${USER_NAME}

# Restore interactive prompts for apt
ENV DEBIAN_FRONTEND=dialog
