# Security policy

## Reporting a vulnerability

Please **do not open a public issue** for security problems. Report them privately through GitHub:
open the repository's **Security** tab and choose
[**Report a vulnerability**](https://github.com/manu-kreutz/GenericFlowCreator/security/advisories/new).

Please include:

- what an attacker can do, and under which conditions,
- the GFC version (`gfc-cli --version`) or commit hash,
- the input files or steps that trigger the problem.

GFC reads libraries and flows from data files, so crashes, hangs or excessive memory use caused by a
crafted input file are security issues too.

## What to expect

- An acknowledgement within **5 business days**.
- An assessment and, for confirmed issues, a fix plan. The goal is to fix critical issues within
  **90 days**.
- Credit in the release notes and the security advisory, unless you prefer not to be named.

## Supported versions

GFC is pre-1.0: only the latest release and `main` receive security fixes.
