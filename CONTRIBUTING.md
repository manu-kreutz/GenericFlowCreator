# Contributing

Thanks for contributing to GenericFlowCreator! The binding rules are in [requirements.md](requirements.md);
this page summarises the workflow.

## Workflow

1. **Open an issue** with one of the issue forms (bug report / feature request).
2. **Create a branch** from `main`.
3. **Develop inside the dev container** (VS Code → *Reopen in Container*). Nothing needs to be installed on your machine.
4. **Open a pull request** using the template. The PR title must follow
   [Conventional Commits](https://www.conventionalcommits.org) **with a scope**, e.g. `feat(cli): add --validate`.
   It becomes the commit message, because PRs are squash-merged. CI checks the title and labels the PR.
5. CI must be green: build + tests (all presets), coverage ≥ 95 % (Codecov), clang-tidy, fuzzing, docs.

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

## Local checks

```bash
cmake --workflow --preset gcc-debug      # build + tests
cmake --workflow --preset gcc-coverage   # coverage gate
cmake --build build/gcc-debug --target tidy
cmake --build --preset docs
pre-commit run --all-files               # also runs automatically on commit / push
```

## Releases

Maintainers bump `VERSION` in `CMakeLists.txt` and push a tag `vX.Y.Z`. The release workflow creates
the GitHub release with notes generated from the merged PRs, crediting every author.
