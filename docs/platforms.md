# Platforms

GFC is meant to run on Windows, Linux and macOS, each on x86_64 and ARM64 (PLT-001). **Today Linux is
supported, on x86_64 and ARM64:** every pull request builds and tests both, and every release has archives for both.

A trial in December 2026 (issue #28) tried the five targets other than Linux x86_64, first with a small program that uses
contracts, modules and `import std;`, then with GFC itself. This page has its results; the decision is D-30 in the
[requirements](requirements.md).

## Results

| Target | Result | `gfc-cli` and tests | Node editor | Run |
|--------|--------|---------------------|-------------|-----|
| Linux ARM64 | **works** without changes, now supported | all tests pass, 2 are skipped | draws the example on Mesa's software driver | [1](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51651674863) |
| macOS ARM64 | **works with changes** | all tests pass, 8 are skipped | draws the example through MoltenVK | [2](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51656641048) |
| Windows x86_64 | **works with changes** | 409 of 420 tests pass, 9 are skipped, 2 fail | draws the example on Mesa's software driver | [3](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51659619785) |
| Windows ARM64 | **works with changes**, only with a cross compiler | 409 of 420 tests pass, 9 are skipped, 2 fail | not tried | [4](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51662300483) |
| macOS x86_64 | **blocked**: no GCC 16 package | – | – | [5](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51640658092) |

"Works" means the state of the trial: built once and started on GitHub's computers. A target is supported only when every
pull request builds and tests it (PLT-006).

## Tools

| Target | Computer | Compiler | From |
|--------|----------|----------|------|
| Linux ARM64 | `ubuntu-24.04-arm` | GCC 16.2.0 | container image `gcc:16.2` |
| macOS ARM64 | `macos-15` | GCC 16.2.0, MoltenVK 1.4.2 | Homebrew |
| Windows x86_64 | `windows-2025` | GCC 16.2.0 (UCRT64) | MSYS2 |
| Windows ARM64 | `windows-11-arm` | GCC 16.2.0, `mingw-w64-cross-mingwarm64-gcc` | MSYS2 |
| macOS x86_64 | `macos-15-intel` | none | – |

CMake was version 4.5.1, on Windows x86_64 version 4.5.2.

## What each target needs

The changes were tried on the branch `trial/platforms`, which is not merged. Each target gets an issue of its own that
brings them to `main` with tests, a build preset, a CI job and a release archive.

**Linux ARM64:** nothing in the code. The container image of `gfc-cli` is still built for x86_64 only.

**macOS ARM64**

- The Vulkan renderer has to accept MoltenVK, which does not offer all of Vulkan (`VK_KHR_portability_enumeration` and
  `VK_KHR_portability_subset`).
- GCC cannot read Apple's Objective-C headers, so Dear ImGui's GLFW backend is built without them.
- The error dialog reads the environment with a function of macOS, and X11 is not searched.
- The benchmark measures memory only on Linux.
- The error dialog exists only for Linux desktops.

**Windows x86_64**

- Saving: the standard library of GCC 16.2 cannot create a file "only if it is new" when the name is a Windows path, so the
  temporary file for saving has to be created with a function of Windows.
- Names in `windows.h` clash with names in spdlog and in `gfc.core`.
- GCC 16.2 defines some variables of the standard library in every object file, so the linker has to accept duplicates
  (`--allow-multiple-definition`). This can hide real mistakes; the issue has to look for something better.
- The two failing tests of the log file expect `/` in a path where Windows has `\`.
- An editor started with a double click ends without a message if it cannot start; the error dialog exists only for Linux.

**Windows ARM64**

- Everything Windows x86_64 needs.
- MSYS2 has no GCC that runs on ARM64, only one that runs on x86_64 and builds for ARM64. It brings no handler for contract
  violations, so GFC has to supply one.
- The node editor has not been built for this target yet.

**macOS x86_64:** blocked. Homebrew [builds no new packages for Intel Macs](https://docs.brew.sh/Support-Tiers), and
building GCC from source did not finish within the 90 minutes of the trial. Homebrew ends its support in or after
September 2027, and GitHub [ends its Intel Macs](https://github.blog/changelog/2025-09-19-github-actions-macos-13-runner-image-is-closing-down/)
in autumn 2027. The target is checked again when GCC 17 is released; if there is still no package, it should be removed from
PLT-001.
