---
name: image-tests
description: Writing, running, debugging, and regenerating graphlib's image-comparison tests (golden SVG and PDF, PNG RMS). Use when adding visual coverage for a feature, when an image test fails and the diff needs triage, or after an intentional rendering change requires new baselines.
---

# Image test workflow

## Layout & harness

| File | Holds |
|------|-------|
| `tests/image/svg_golden.cpp` | `check_golden(name, fig)` — byte-compares with `baselines/svg/<name>.svg` |
| `tests/image/pdf_golden.cpp` | `check_pdf_golden(name, fig)` — byte-compares with `baselines/pdf/<name>.pdf`; PDF structure tests |
| `tests/image/png_golden.cpp` | `check_png(name, fig, tol = 1.0, dpi = 100.0)` — RMS against `baselines/png/<name>.png` |
| `tests/image/harness.hpp` | shared: `update_mode()`, baseline and failure paths, `check_bytes` |
| `tests/image/conformance_scene.hpp` | the scene every backend must draw (`new-backend` skill) |

Tests are plain Catch2 cases in the file of the format they cover:

```cpp
TEST_CASE("golden: dashed lines", "[golden]") {  // PNG: "png golden: …", "[golden][png]"
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.plot(x, y, "--");
    check_golden("lines_dashed", fig);           // name == baseline file name
}
```

- **Name and tag matter.** A test that compares with a baseline has `golden` in its name (CI runs
  `ctest -R golden` against vcpkg's stb) and carries the `[golden]` tag (`update-baselines` runs
  exactly those). Other tests in `tests/image/` carry `[png]` or `[pdf]`. Any of the three tags puts
  the test in CTest's `image:` set; everything else is in `unit:`.
- One call checks one format. Pick the format that shows the feature: SVG for geometry and text
  (exact), PNG for rasterization, blending and resampling, PDF for the PDF writer.

Environment: default rcParams, 6.4×4.8 in, embedded DejaVu only; SVG and PDF at 72 dpi. SVG/PDF test
data avoids libm (`sin`, `exp`, …), whose last digits differ between platforms. Anything
environmental leaking into output is a determinism bug (DESIGN §13).

## Tolerance policy — do not bump casually

- **SVG and PDF: raw bytes equal**, no normalization. A platform-dependent file is *always* a bug
  (float formatting, unordered iteration, pointer-derived ids — go hunting).
- **PNG: RMS over RGBA ≤ 1.0** (0–255 scale) default. Per-test override up to 3.0 **only** with a
  comment naming the cause (e.g. libm ULP differences on arm vs x86 shifting an AA edge). Never
  raise a tolerance to hide a layout shift. The RMS is over the whole canvas, so a small local change
  (a line 0.1 pt thinner) can stay below it: pin such details with an SVG golden or a unit test.

## Run & triage

```bash
ctest --preset dev -R image     # goldens + the other image tests
ctest --preset dev -R golden    # baseline comparisons only
```

Failures dump artifacts to `image_failures/<name>/` in the working directory of the test binary —
`build/<preset>/tests/image_failures/<name>/` under CTest: `got.*` and `expected.*`, plus `diff.png`
(difference ×8) for a PNG over its tolerance. **Open them and look before touching anything.**
Classify:

1. Real regression → fix the code.
2. Intentional change → regenerate baselines (below).
3. Platform-only drift → determinism hunt (fonts? float formatting? uninitialized alpha?).
   CI uploads the `image_failures-<os>` artifact, so remote diffs are inspectable locally.

## Regenerating baselines

```bash
cmake --build --preset dev --target update-baselines
git diff --stat tests/image/baselines
```

The target runs the `[golden]` tests with `GRAPHLIB_UPDATE_BASELINES=1`. Any other value compares as
usual, and the tests fail rather than write when `CI` is set.

Eyeball every changed image (expected vs new, side by side), commit baselines **together with**
the code change, and say why rendering changed in the PR description. Never hand-edit a baseline;
never regenerate to silence a failure you don't understand.

## Writing good image tests

- One concept per test; the smallest figure that shows it.
- Prefer numeric unit tests for numeric things (tick *values* belong in a ticker unit test; the
  image test covers that they're *drawn* correctly).
- Fold cheap visual edge cases into an existing figure (NaN gap, clip at edge, empty series)
  rather than one baseline each — baselines have review cost.
