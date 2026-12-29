# Platforms

GFC is meant to run on Windows, Linux and macOS, each on x86_64 and ARM64 (PLT-001). A platform is supported when every
pull request builds and tests it (PLT-006) and every release has archives for it:

| | x86_64 | ARM64 |
|---|--------|-------|
| **Linux** | supported: glibc 2.38 or newer | supported: glibc 2.38 or newer |
| **Windows** | supported: Windows 10 version 1903 or newer, Windows 11 | supported: Windows 11 |
| **macOS** | blocked: no GCC 16 package | supported: macOS 15 or newer |

## Skipped tests

All tests run on every platform (TST-006), except those that need something a platform does not have. They are skipped
with a reason, which `ctest` shows in its log.

**Windows**, on both processors

| Test | Why it is skipped |
|------|-------------------|
| `ReplaceFile.KeepsTheFileWhenWritingFails`, `AppTest.KeepsTheFlowFileWhenSavingFails` | make writing fail with a limit on the file size (`setrlimit`), which Windows does not have |
| `AppTest.ReportsAFolderItCannotRead`, `FileBrowser.ReportsAFolderItCannotRead` | make reading fail with a limit on open files (`setrlimit`) |
| `ReplaceFile.KeepsLinksAndPermissions`, `AppTest.LoadsTheReadableFoldersNextToAnUnreadableOne` | need the file permissions of POSIX |
| `AppTest.DoesNotFollowLinksToFolders`, `FileBrowser.LeavesOutSupportedNamesThatAreNoFiles` | the standard library of GCC cannot create links on Windows |
| `AutosaveTest.SurvivesAFolderThatDisappears` | Windows does not remove a folder while a file in it is open |
| `AutosaveTest.FindsTheChangesOfAKilledInstance` | ends a process with a POSIX signal |

The code these tests check is the same on every platform and is tested on Linux, except for how `gfc.core` creates,
replaces and locks files; `tests/unit/core/files_test.cpp` tests that on Windows, too.

**macOS ARM64:** none.

**Linux in CI:** `ReplaceFile.DoesNotReplaceAReadOnlyFile` and `AppTest.LoadsTheReadableFoldersNextToAnUnreadableOne`,
because the container runs as root, who may read and write everything. They run in the dev container.

## The trial

A trial in December 2026 (issue #28) tried the five targets other than Linux x86_64, first with a small program that uses
contracts, modules and `import std;`, then with GFC itself. The rest of this page has its results; the decision is D-30
in the [requirements](requirements.md).

### Results

| Target | Result | `gfc-cli` and tests | Node editor | Run |
|--------|--------|---------------------|-------------|-----|
| Linux ARM64 | **works** without changes, now supported | all tests pass, 2 are skipped | draws the example on Mesa's software driver | [1](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51651674863) |
| macOS ARM64 | **works with changes**, now supported | all tests pass, 8 are skipped | draws the example through MoltenVK | [2](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51656641048) |
| Windows x86_64 | **works with changes**, now supported | 409 of 420 tests pass, 9 are skipped, 2 fail | draws the example on Mesa's software driver | [3](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51659619785) |
| Windows ARM64 | **works with changes**, only with a cross compiler, now supported | 409 of 420 tests pass, 9 are skipped, 2 fail | not tried | [4](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51662300483) |
| macOS x86_64 | **blocked**: no GCC 16 package | – | – | [5](https://github.com/manu-kreutz/GenericFlowCreator/actions/runs/51640658092) |

"Works" means the state of the trial: built once and started on GitHub's computers.

### Tools

| Target | Computer | Compiler | From |
|--------|----------|----------|------|
| Linux ARM64 | `ubuntu-24.04-arm` | GCC 16.2.0 | container image `gcc:16.2` |
| macOS ARM64 | `macos-15` | GCC 16.2.0, MoltenVK 1.4.2 | Homebrew |
| Windows x86_64 | `windows-2025` | GCC 16.2.0 (UCRT64) | MSYS2 |
| Windows ARM64 | `windows-11-arm` | GCC 16.2.0, `mingw-w64-cross-mingwarm64-gcc` | MSYS2 |
| macOS x86_64 | `macos-15-intel` | none | – |

CMake was version 4.5.1, on Windows x86_64 version 4.5.2.

### What each target needs

The changes were tried on the branch `trial/platforms`, which is not merged. Each target gets an issue of its own that
brings them to `main` with tests, a CI job and a release archive.

**Linux ARM64:** nothing in the code.

**macOS ARM64** (done in issue #40, decisions in D-32)

- The Vulkan renderer has to accept MoltenVK, which does not offer all of Vulkan (`VK_KHR_portability_enumeration` and
  `VK_KHR_portability_subset`).
- GCC cannot read Apple's Objective-C headers, so Dear ImGui's GLFW backend is built without them.
- The error dialog reads the environment with a function of macOS, and X11 is not searched.
- The benchmark measures memory only on Linux.
- The error dialog existed only for Linux desktops; macOS shows it with its program `osascript`.
- The display scale was applied twice on displays with a high resolution, where macOS enlarges the window itself. The same
  happened on Wayland.

**Windows x86_64** (done in issue #39, decisions in D-31)

- Saving: the standard library of GCC 16.2 cannot create a file "only if it is new" when the name is a Windows path, so
  `gfc.core` creates the temporary file for saving with a function of Windows.
- Names in `windows.h` clash with names in spdlog and in `gfc.core`, so it is included through `gfc/windows.hpp`.
- GCC 16.2 defines some variables of the standard library in every object file ([bug 125301](https://gcc.gnu.org/PR125301)),
  so the linker has to accept duplicates (`--allow-multiple-definition`). The Linux builds link the same code without it.
- File names with characters such as `ü` need UTF-8 as the code page of the programs, which a manifest sets.
- An editor started with a double click shows an error in a dialog of Windows.

**Windows ARM64** (done in issue #41, decisions in D-38)

- Everything Windows x86_64 needs.
- MSYS2 has no GCC that runs on ARM64, only one that runs on x86_64 and builds for ARM64. Windows runs it through emulation.
- The linker does not find the default handler for contract violations, so `gfc.core` has one that calls it.
- `-fstack-clash-protection` would switch off GCC's own check of the stack for this system, so it is left out.

**macOS x86_64:** blocked. Homebrew [builds no new packages for Intel Macs](https://docs.brew.sh/Support-Tiers), and
building GCC from source did not finish within the 90 minutes of the trial. Homebrew ends its support in or after
September 2027, and GitHub [ends its Intel Macs](https://github.blog/changelog/2025-09-19-github-actions-macos-13-runner-image-is-closing-down/)
in autumn 2027. The target is checked again when GCC 17 is released; if there is still no package, it should be removed from
PLT-001.
