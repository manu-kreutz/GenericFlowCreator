# Contributing

Thanks for contributing to GenericFlowCreator! The binding rules are in [requirements.md](requirements.md);
this page summarises the workflow. Please follow the
[code of conduct](https://github.com/manu-kreutz/GenericFlowCreator/blob/main/CODE_OF_CONDUCT.md) and report
security problems privately as described in the
[security policy](https://github.com/manu-kreutz/GenericFlowCreator/blob/main/SECURITY.md).

## Workflow

1. **Open an issue** with one of the issue forms (bug report / documentation issue / feature request). Search existing
   issues first to avoid duplicates.
2. **Create a branch** from `main`, named after the change: `feat/<short-description>`,
   `fix/<short-description>` or `docs/<short-description>` (other Conventional Commit types work the
   same way, e.g. `ci/cache-cpm`).
3. **Develop inside the dev container** (VS Code → *Reopen in Container*). Nothing needs to be installed on your machine.
   The pre-commit hooks run on every commit.
4. **Open a pull request** against `main` using the template. The PR title must follow
   [Conventional Commits](https://www.conventionalcommits.org) **with a scope**, e.g. `feat(cli): add --validate`.
   It becomes the commit message, because PRs are squash-merged. CI checks the title and labels the PR.
5. **CI must be green.** The required checks are `ci-ok` and `quality-ok`, which collect:

   | Workflow | Jobs |
   |----------|------|
   | CI       | build + tests on Linux (`gcc-debug`, `gcc-release`, each on x86_64 and ARM64), on Windows (`gcc-release` on x86_64, `windows-arm64-release` on ARM64) and on macOS (`macos-release`, ARM64, with the archives), coverage ≥ 94 % branch coverage (goal 95 %, Codecov) |
   | Quality  | pre-commit, clang-tidy, ASan + UBSan, TSan, fuzzing |

   PRs that change only documentation (Markdown except the licence list, `docs/`, issue and PR templates) skip the build,
   sanitizer and fuzz jobs; both checks still report success. Documentation is built separately on
   every PR (warnings are errors).
6. **Review**: the maintainer reviews PRs as time permits. Please keep PRs focused and answer review
   comments with new commits instead of force-pushing, so the review history stays readable.

## Commit and PR title format

```
type(scope): description
```

| Type | Use for | Release notes section |
|------|---------|-----------------------|
| `feat` | new functionality | Features |
| `fix` | bug fixes | Bug fixes |
| `perf` | performance improvements | Performance |
| `docs` | documentation only | Documentation |
| `test` | tests only | Tests |
| `build`, `ci`, `chore`, `refactor`, `style`, `revert` | everything else | Build, CI and maintenance |

Append `!` for breaking changes: `feat(core)!: rename NodeId`.

## GitHub Actions

Actions are pinned to a commit, because a tag can be moved to other code (DEV-015):
`uses: actions/checkout@<commit> # v7.0.1`. Get the commit of a version with
`git ls-remote https://github.com/actions/checkout 'v7.0.1*'`; if there is a line ending in `^{}`, take that
one. Dependabot proposes updates once a week. Workflows have only read access; a job that publishes something
asks for more in its own `permissions`.

## Local checks

```bash
cmake --workflow --preset gcc-debug      # build + tests
cmake --workflow --preset gcc-coverage   # coverage gate
cmake --build build/gcc-debug --target tidy
cmake --build --preset docs
pre-commit run --all-files               # also runs automatically on commit / push
```

### On Windows

The dev container is the place to work, also on a Windows computer. To build a program for Windows itself, install
[MSYS2](https://www.msys2.org), open its *UCRT64* shell and install the packages listed in
`.github/workflows/windows.yml` with `pacman -S`. Then the presets work as usual:

```bash
cmake --workflow --preset gcc-release                                      # build + tests
tools/package.sh build/gcc-release gui gfc-gui-windows-x86_64              # the archive in dist/
```

On a computer with an **ARM64 processor**, use the *CLANGARM64* shell instead. No GCC runs there, so the cross compiler
of MSYS2 builds (D-38); the packages are in the same workflow. The build has a preset of its own:

```bash
cmake --workflow --preset windows-arm64-release                            # build + tests
tools/package.sh build/windows-arm64-release gui gfc-gui-windows-arm64     # the archive in dist/
```

### On macOS

The dev container works on a Mac, too. To build a program for macOS itself (Apple Silicon), install
[Homebrew](https://brew.sh) and the tools below. The build downloads MoltenVK, so no Vulkan package is needed. The presets
for macOS use the GCC of Homebrew instead of Apple's compiler, which cannot build GFC (PLT-004):

```bash
brew install gcc@16 cmake ninja
cmake --workflow --preset macos-debug                                      # build + tests; or macos-release
build/macos-debug/src/gui/app/GenericFlowCreator examples                  # the node editor
tools/package.sh build/macos-release gui gfc-gui-macos-arm64               # the archive in dist/
```

Two tests need the Python package `jsonschema` and are skipped without it.

## Dependencies

A new or updated dependency also needs its entry in `THIRD_PARTY_LICENSES.md` (DEP-014); the pre-commit hook
`licences` checks this. If its code ends up in a program, add it to that program's call of
`gfc_install_licenses` as well, and look for code of other authors inside it.

## Releases and packages

1. Bump `VERSION` in `CMakeLists.txt` in a PR (`chore(release): 0.2.0`) and merge it.
2. Tag the merge commit and push the tag:

   ```bash
   git tag -a v0.2.0 -m "GenericFlowCreator 0.2.0"
   git push origin v0.2.0
   ```

3. The **Release** workflow checks that the tag equals the CMake version, builds and tests
   the release preset on Linux (x86_64 and ARM64), Windows (x86_64 and ARM64) and macOS (ARM64), packages `gfc-cli` and the node
   editor into self-contained archives for each (`tools/package.sh`) and creates a **draft** release. The node editor is
   started from its archive, on Linux on a virtual display (`tools/smoke_test_gui.sh`, and `smoke_test_gui_windows.sh`
   and `smoke_test_gui_macos.sh` next to it). The release notes contain the install instructions and every merged PR,
   grouped by label and crediting each author and first-time contributor.
4. The **Packages** workflow publishes the image `ghcr.io/manu-kreutz/gfc:<X.Y.Z>` and `:<X.Y>` for
   x86_64 and ARM64, once both have been tested. Every push to `main` also updates `:latest`.
5. Write the **Highlights** section of the draft and publish it.
