#!/bin/bash

PROJECT_NAME="GenericFlowCreator"
BUILD_TYPE=${1:-Release}
COMPILER=${2:-/usr/bin/clang++-20}

echo "[${PROJECT_NAME}] -> Configuring project with build type: ${BUILD_TYPE}"
cmake -S . -B build -G Ninja \
                    -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
                    -DCMAKE_INSTALL_PREFIX=install \
                    -DCMAKE_CXX_COMPILER:FILEPATH=${COMPILER}

cmake --build build -j
cmake --install build
