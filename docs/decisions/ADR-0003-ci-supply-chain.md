# ADR-0003 — CI supply-chain and API checks

Date: 2026-12-22 · Status: **accepted**

## Decision

| Concern | Choice | Why |
|---------|--------|-----|
| Vulnerable packages, leaked secrets | **Trivy**, on every PR, on `main` and weekly (`.github/workflows/security.yml`) | one tool for both; fails from MEDIUM up when a fix exists |
| GitHub Actions | pinned to commits, read-only token, updated weekly by **Dependabot** after 7 days | tags can be moved: those of Trivy's own action were in March 2026 (GHSA-69fq-xp46-6x23) |
| Python pins of `tools/` | Dependabot, security fixes only (needs "Dependabot security updates" on in the repository settings) | matplotlib's version defines the oracle fixtures, libclang's follows the runner's clang |
| Semantic versioning | **`tools/check_semver.py`** with libclang | compares source API, the promise since 1.0. ABI tools (libabigail) would reject a new option-struct field, which our API design relies on |

libclang is a tool of CI, never of the build or the tests.

## What this does not cover

- **The C++ dependencies.** Neither tool reads `third_party/` or `FetchContent` pins, so nothing warns
  about a vulnerability in stb, AGG, GLFW, Catch2 or Google Benchmark. The release checklist has a
  manual step for them. OSV-Scanner can match vendored code by commit; adding it would need a new
  decision.
- Secrets that exist only in the git history: Trivy scans the checkout.
- Changes of behavior, default values or copyability, and new overloads that make a call ambiguous:
  `check_semver.py` compares declarations.
