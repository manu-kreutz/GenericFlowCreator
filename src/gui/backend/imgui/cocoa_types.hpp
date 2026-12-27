#pragma once

/// @file
/// The two types of macOS that GLFW's glfw3native.h needs. Only for Dear ImGui's GLFW backend on macOS
/// (cmake/Dependencies.cmake): the headers of macOS that declare them use blocks, an extension of Apple's compiler
/// that GCC cannot read.

#include <cstdint>

using CGDirectDisplayID = std::uint32_t; ///< Number of a display.
using id = void *;                       ///< Pointer to an object of Objective-C, here a window or a view.
