# Third-party licences

GenericFlowCreator is released under the [MIT License](LICENSE). It contains or uses the software below,
whose licences are all compatible with it (DEP-014).

The release archives and the container image contain this file and, in `share/doc/gfc/licenses/`, the
original licence text of everything that is compiled into the program.

## Dependencies

"Used in" says where the code ends up: in `gfc-cli` (CLI), in the node editor (GUI), only in its archive for
macOS (GUI on macOS), only in the tests (tests) or only in the build (build). `tools/check_licenses.py` compares this table with the versions the
build uses, so a new or updated dependency without its entry here fails the checks.

| Name | Version | Licence (SPDX) | Used in | Project |
|------|---------|----------------|---------|---------|
| spdlog | v1.17.0 | MIT | CLI, GUI | <https://github.com/gabime/spdlog> |
| nlohmann_json | v3.12.0 | MIT | CLI, GUI | <https://github.com/nlohmann/json> |
| mp-units | v2.5.0 | MIT | CLI, GUI | <https://github.com/mpusz/mp-units> |
| glfw | 3.5.1 | Zlib | GUI | <https://github.com/glfw/glfw> |
| imgui | v1.93.1-docking | MIT | GUI | <https://github.com/ocornut/imgui> |
| inter_font | v4.1 | OFL-1.1 | GUI | <https://github.com/rsms/inter> |
| jetbrains_mono_font | v2.304 | OFL-1.1 | GUI | <https://github.com/JetBrains/JetBrainsMono> |
| MoltenVK | v1.4.2 | Apache-2.0 | GUI on macOS | <https://github.com/KhronosGroup/MoltenVK> |
| googletest | v1.18.0 | BSD-3-Clause | tests | <https://github.com/google/googletest> |
| CPM.cmake | 0.43.2 | MIT | build | <https://github.com/cpm-cmake/CPM.cmake> |

## Code of other authors inside the dependencies

Some code of other authors is compiled in, too, without being named in the licence files above:

| Inside | Code | Copyright | Licence |
|--------|------|-----------|---------|
| nlohmann_json | Grisu2 number output | Copyright (c) 2009 Florian Loitsch | MIT |
| nlohmann_json | UTF-8 decoder | Copyright (c) 2008-2009 Bjoern Hoehrmann | MIT |
| nlohmann_json | Hedley | Evan Nemerson | CC0-1.0 |
| spdlog, mp-units | parts of {fmt} | Copyright (c) 2012 - present, Victor Zverovich and {fmt} contributors | MIT, no notice needed in compiled programs |
| imgui | stb_rect_pack, stb_textedit, stb_truetype | Copyright (c) 2017 Sean Barrett | MIT or public domain |
| imgui | font ProggyClean | Copyright (c) 2004, 2005 Tristan Grimmer | MIT |
| imgui | font ProggyForever | Copyright (c) 2026 Disco Hello, Copyright (c) 2019, 2023 Tristan Grimmer | MIT |
| glfw | gamepad mappings (SDL) | Copyright (C) 1997-2013 Sam Lantinga | Zlib |
| glfw | Wayland protocol descriptions | the authors named in `deps/wayland` of GLFW | MIT |
| MoltenVK | SPIRV-Cross, SPIRV-Tools | Copyright The Khronos Group Inc., Arm Limited, Google Inc. and others | Apache-2.0 |
| MoltenVK | cereal | Copyright (c) 2013-2022, Randolph Voorhies, Shane Grant | BSD-3-Clause, text below |
| Vulkan headers of the system or of MoltenVK | Vulkan-Hpp, the C++ interface of Vulkan (GUI) | Copyright 2015-2025 The Khronos Group Inc. | Apache-2.0 OR MIT, used under MIT |

The text of the MIT licence is the same for all of them; it is in `LICENSE`, with GFC's own copyright line. The text of
the Apache License 2.0 is in the archives for macOS as `MoltenVK.txt`. The licence of cereal:

```text
Copyright (c) 2013-2022, Randolph Voorhies, Shane Grant
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the copyright holder nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## Runtime of the compiler

The C++ runtime of GCC (`libstdc++`, `libgcc`) is under GPL-3.0-or-later with the
[GCC Runtime Library Exception 3.1](https://www.gnu.org/licenses/gcc-exception-3.1.html). The exception
allows programs compiled with GCC to contain the runtime under any licence. The released programs
therefore have the runtime compiled in; the archives ship no separate runtime library.

The programs for Windows also contain the start-up code and the thread library of
[mingw-w64](https://www.mingw-w64.org) (`crt`, `winpthreads`), under the Zope Public License 2.1, MIT, BSD and similar
licences. Their texts are in the Windows archives as `mingw-w64-crt.txt` and `mingw-w64-winpthreads.txt`.

## Not part of a release

- **Libraries of the system:** the C library, and for the GUI the Vulkan loader (not on macOS), the graphics driver and
  the X11 or Wayland libraries. GFC uses the ones installed on the computer. The container image is based
  on Debian, whose packages carry their licences in `/usr/share/doc`.
- **Tools of the dev container** (GCC, CMake, clang-tidy, Doxygen, Sphinx, AFL++, ...): they build, check
  and document GFC, but none of their code is shipped, except for the compiler's runtime above.
