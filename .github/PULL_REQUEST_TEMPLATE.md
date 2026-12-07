<!--
The PR title becomes the squash commit message and must follow Conventional Commits with a scope
(DEV-005, DEV-009), e.g. `feat(cli): add --validate`. A `!` after the scope marks a breaking change.
-->

## Summary

<!-- What changed and why? -->

## Related issue

Closes #

## Requirements

<!-- Requirement IDs from requirements.md that this PR implements, changes or verifies, e.g. ARC-008, TST-004. -->

## Type of change

- [ ] Bug fix
- [ ] New feature
- [ ] Breaking change
- [ ] Refactoring / build / CI
- [ ] Documentation only

## Testing

<!-- How was this tested? Which tests were added or changed? -->

## Checklist

- [ ] Tests added or updated; branch coverage stays at or above the 94 % gate (goal: 95 %)
- [ ] Contracts (`GFC_PRE` / `GFC_POST` / `GFC_ASSERT`) specified for new functions
- [ ] Public API documented (Doxygen), docs updated if behaviour changed
- [ ] `requirements.md` updated if requirements changed
- [ ] Fuzz target added or extended if new user input is processed
- [ ] Breaking changes marked with `!` in the title and described above, with upgrade notes
