---
name: release
description: Cut a graphlib release (vX.Y.Z, semver) — from scope verification to an annotated tag with playable artifacts and release notes. Use when the unreleased changes are ready to ship, or when the user asks to release.
---

# Release checklist

## 1. Preflight

- [ ] Version number per semver: breaking API change ⇒ major (needs an ADR), new feature ⇒ minor,
      fixes only ⇒ patch.
- [ ] CI green on **all** tier-1 targets, including the sanitizer job.
- [ ] `grep -rn "TODO" src include` — empty.
- [ ] No known vulnerability in what Trivy and Dependabot do not see: stb and AGG at the commits in
      third_party/README.md, and the FetchContent pins (GLFW, Catch2, Google Benchmark).
- [ ] docs/PARITY.md statuses updated for everything shipped (planned → done).
- [ ] Examples: build and run on at least macOS + Linux; regenerate `docs/gallery/`; eyeball
      every image.
- [ ] **Fresh-consumer smoke test** (the release *is* this working): new empty dir, a 10-line
      CMakeLists with `FetchContent` pinned to the candidate SHA, plus the hello example →
      configure, build, run, open the output.

## 2. Version & notes

- [ ] Bump `project(VERSION …)` in CMakeLists.txt; confirm generated `graphlib/version.hpp`
      matches.
- [ ] The CI job "Public API vs last release (semver)" agrees with the number on the bump commit.
- [ ] CHANGELOG.md: move Unreleased → `[X.Y.Z] — YYYY-MM-DD` (the day of the tag); group feat/fix/perf; add a 3-line
      human Highlights paragraph.
- [ ] README.md §Status, AGENTS.md §Status and the pinned `GIT_TAG`s (README.md,
      docs/site/quickstart.html): the new version. ROADMAP.md: drop shipped items from the icebox.

## 3. Tag & publish

```bash
git tag -a vX.Y.Z -m "graphlib vX.Y.Z"
git push origin vX.Y.Z
```

GitHub release notes template:

- **Highlights** — 3 lines, human.
- **New in this release** — API list (from CHANGELOG).
- **Parity delta** — "now covers N pyplot functions" + link to PARITY.md.
- **Known gaps** — honest list.
- **Play with it** — exact clone → cmake → run commands, plus 2 hero images from the gallery
  embedded in the notes. Attach the zipped gallery so people see output without building.

## 4. After

- vcpkg git registry: point `ports/graphlib` at the tag (version, SHA512), commit, add the new
  git-tree to `versions/`, then set the `baseline` SHA in README.md and docs/site/quickstart.html
  to that second commit.
- Move anything deferred into the ROADMAP icebox explicitly (no silent drops).
- Empty `ACCEPTED` in `tools/check_semver.py` (not before the tag is pushed: until then CI compares
  with the previous release).
- Fresh `## [Unreleased]` section back into CHANGELOG.md.
