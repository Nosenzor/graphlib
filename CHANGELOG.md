# Changelog

All notable changes to graphlib. Format: [Keep a Changelog](https://keepachangelog.com/),
[semantic versioning](https://semver.org/) since 1.0.0. The 0.x releases could break the API; those
changes are noted here.

## [Unreleased]

### Changed
- The bundled stb is updated: stb_truetype 1.28 and stb_image_write 1.19, which includes its own fix for
  CVE-2026-102805. Figures do not change.

## [1.1.1] — 2026-12-22

A small fix for date axes: `xaxis_date()` gives matplotlib's limits wherever it stands among the other
calls. Only figures that use it can change, mostly those that plotted a single date first: their
range becomes narrower. It also closes a memory-safety bug when saving extremely large images. The API
is the same as in 1.1.0.

### Fixed
- `xaxis_date()` gives matplotlib's limits whether it is called before or after the data is plotted. A
  single date plotted first kept limits made for plain numbers.
- `xaxis_date()` keeps a locator, ticks or labels that were set before it, instead of replacing them.
- `set_xscale` after `xaxis_date()` computes the limits again, even when the scale stays the same.

### Security
- Saving a PNG of more than about 357 million pixels raises `ValueError`; images inside SVG and PDF
  files have a similar limit. Above about 1 billion pixels (a 10 x 10 inch figure at 3300 dpi),
  `savefig` wrote out of bounds in stb_image_write (CVE-2026-102805).

## [1.1.0] — 2026-12-22

Figures now look like matplotlib's in the details: an audit against matplotlib 3.10.8 fixed where
titles, labels, ticks and legends sit, what the axis limits are, and how lines meet the pixels.
pyplot covers more of matplotlib's functions, and interactive windows close and pause reliably.
**Most figures change slightly**: if you compare images, expect to regenerate your references. No
API was removed.

### Changed
Calls that do something else than in 1.0.1, now what matplotlib does unless noted:
- `set_xticks`/`set_yticks` widen the axis limits to show every tick; call `set_xlim`/`set_ylim`
  afterwards to keep a narrower view.
- `alpha` replaces the alpha of a color such as `"#ff000080"` for bars, histograms, fills and spans,
  as it already did for lines; it used to multiply it.
- Adding a colorbar no longer changes the current axes: `gca()` and the `plt::` functions keep acting
  on the plot. The returned `Colorbar` gives access to its axes (`cb.ax()`).
- PNG width and height are truncated to whole pixels, not rounded: a figure whose size times dpi is
  not a whole number can be one pixel smaller.
- These raise `ValueError` instead of drawing something: `vmin` > `vmax` (it used to reverse the
  colormap; use `"viridis_r"`), contour levels that do not increase, `contourf` with fewer than 2
  levels, non-finite `pcolormesh` edges or `contour` coordinates, `hist` data with infinities or only
  NaN, `hist` edges that do not increase, NaN or infinite axis limits, and `Figure::colorbar` for an
  image of another figure (PARITY D29).
- A non-positive limit on a log axis is ignored with a warning.
- Ticker classes used directly: `AutoMinorLocator::tick_values` includes the major positions, and
  `LogFormatter` returns mathtext instead of Unicode superscripts.
- A custom `Renderer` that overrides `draw_text` must handle `VAlign::center_baseline`, which y tick
  labels now use.
- Key events: Shift+a is `A`, the space bar is a space, and Shift, Control and Alt alone are `shift`,
  `control` and `alt`.

### Fixed
- **Titles, labels and ticks** sit where matplotlib puts them. Titles were too far from the axes, and
  tick and axis labels ignored the real extent of the text. The layout code is now a port of
  matplotlib's (`Text._get_layout`, title and label placement, `rotation_mode='default'`).
- `tight_layout` is a port of matplotlib's algorithm (margins and gaps from the whole grid); it
  accounts for twins, colorbars, suptitle and shared axes.
- Legend: rounded frame, spacing, handle shapes and the 'best' location match; artists come first,
  then bar/errorbar containers; labels starting with `_` are skipped. A legend without entries warns
  and draws an empty frame.
- Error bars, `hlines` and `vlines` end at their value (butt caps). `pie` hides the frame and the
  ticks, but keeps the axis labels. A colorbar has the alpha of its image and never a grid.
- `tick_right` and `tick_top` no longer move the axis label; `Axis::set_label_position` does.
- Autoscaling: margins and extreme ranges on log axes, sticky edges, shared and twin
  axes, empty, NaN and infinite data.
- Shared axes also share their locators, formatters and `bar` categories; tick labels stay with their
  location when the ticks change; the aspect of twinned axes changes the limits, not the box.
- `contour`/`contourf` trace the same lines and bands as contourpy, including saddles; semi-transparent
  bands no longer stack; negative levels are dashed when one color is used.
- Colors: `CN` follows rc `axes.prop_cycle`; bars, fills and `scatter` have their own cycle;
  `is_color_like` rejects grays outside 0..1; `alpha` on `"none"` stays invisible.
- `log` axes: tick label selection and mathtext labels, bars and fills down to the axis edge.
- Dates: sub-day rounding, limits of a single date (when `xaxis_date` comes before the plot),
  rejection of years outside 1..9999.
- Mathtext: roots scale instead of stretching, large operators and limits have matplotlib's size,
  `\mathrm`, `\mathbf` and `\mathit` parse their argument as math, a lone `$` is plain text, a script
  needs no nucleus (`m$^2$`), and a missing argument raises `ValueError`.
- `imshow` with `bilinear` interpolates the data, not the colors, when enlarged; image pixels line up
  and follow log axes.
- PNG: lines, markers and spines snap to the pixel grid like matplotlib's; translucent edges on a
  transparent canvas keep their color; `pcolormesh` shows no seams.
- NaN and infinite coordinates no longer reach SVG/PDF output; huge ones are clipped for lines and
  markers, and no longer hang the PNG backend.
- PNG files state their resolution (`pHYs`).
- Styles: `style::use` overlays the current settings and only `"default"` resets them; an axes keeps
  the style it was created under; the `ggplot` sheet matches. Bad rc values raise `ValueError` instead
  of crashing later.
- `savefig` reports write errors, appends `.png` when there is no extension, and restores the figure
  after a failed transparent save. Invalid figure sizes, grids and dpi raise `ValueError`.
- `annotate` checks its options at the call, and every plotting call refuses an `alpha` outside 0..1;
  the `alpha` of its box replaces that of the colors.
- `errorbar` with `.fmt = "none"` draws the bars without the data line (it drew nothing);
  `ErrorbarResult::line` is then null.
- `hist` ignores NaN; negative error bars, bad pie sizes and similar input raise `ValueError`.
- A `Figure` can be moved. Closing one closes its window first (use after free), also from an event
  handler; exceptions from handlers no longer unwind through GLFW.
- Windows: `plt::pause` lasts the time asked for even when events arrive; a window the user closed
  stays closed; resizing updates `figsize`; twinned axes pan and zoom together; `q` emits
  `close_event`.
- SVG and PDF bytes no longer depend on fused multiply-add (`-ffp-contract=off`).
- CMake: the `docs` target exists only when graphlib is the top-level project, so it no longer clashes
  with a parent project's.

### Added
- pyplot: `subplots`, `subplot`, `sca`, `clf`, `cla`, `twinx`, `twiny`, `colorbar`, `suptitle`,
  `xscale`, `yscale`, `xticks`, `yticks`, `minorticks_on`, `tight_layout`, `close()`.
- `Figure::sca`, `Figure::clear`, `Axes::clear`; `gca()` returns the axes activated last.
- `TextOpts::rotation_mode`, `VAlign::center_baseline`, `GraphicsContext::snap`,
  `AggRenderer::set_canvas_size`, `Annotation::patch_defaults`,
  `Axis::set_label_position`, `Axis::tick_left`, `Axis::tick_bottom`, `plt::style`.
- Reversed colormaps: every map also exists as `"<name>_r"`.
- rcParams keys `axes.axisbelow`, `figure.titlesize`, `image.cmap`, `lines.color`, `xtick.minor.pad`
  and `ytick.minor.pad`.
- Tests: 222 cases (was 103), among them whole figures compared with matplotlib: limits, the
  position of every text, contour segments, every rc key under every style, mathtext boxes.
- `tools/requirements-oracle.txt` pins the versions the fixtures come from.

## [1.0.1] — 2026-07-29 — packaging

Packaging only: no API change, no rendering change (the golden baselines are untouched).

### Added
- `GRAPHLIB_USE_SYSTEM_STB` (OFF by default): resolves the stb headers externally instead
  of from `third_party/stb`, so package managers can devendor them as the vcpkg maintainer
  guide requires. The default keeps the pinned copy that the golden baselines are generated
  against; a CI job builds with the option ON against vcpkg's stb and runs the image tests,
  so any future rasterization drift fails loudly (today both are stb_truetype v1.26 and the
  goldens are byte-identical either way).
- vcpkg port is now registry-grade: static-only linkage declared, stb devendored, `usage`
  file installed, copyright bundling AGG 2.4 and the DejaVu fonts, license expression
  covering the installed artifact, and a 3-OS CI job that builds the recipe against the
  checkout under test.
- Plan and gating analysis for the curated-registry submission:
  docs/decisions/VCPKG-SUBMISSION-PLAN.md.

Added on `main` right after the tag, so not in the 1.0.1 tarball: the repository is itself a
consumable vcpkg **git registry** (`ports/` + `versions/`, usable from commit `9e83fd2` on), which
serves this version — see README.

## [1.0.0] — 2026-07-18 — "Parity Core"

CI-verified on all tier-1 targets (macOS arm64, Linux x64/arm64, Windows x64/arm64) +
sanitizers + benchmark gate + packaging + docs jobs (103 tests).

The API is frozen: **semantic versioning starts here.** An external user can
FetchContent, `find_package`, or vcpkg-install graphlib and reproduce the whole gallery
from the README alone — and see every figure next to matplotlib's own rendering in the
conformance report.

### Added
- **Packaging**: CMake install/export (`find_package(graphlib 1.0)` ->
  `graphlib::graphlib`, SameMajorVersion config), CPack TGZ/ZIP + source tarball,
  in-repo vcpkg overlay port (`ports/graphlib`, install-tested), and a committed
  find_package consumer smoke (tests/package) verified by a 3-OS CI job.
- **Conformance report**: `tools/mpl_twins.py` renders the matplotlib twin of all 20
  gallery figures; the docs site pairs them side by side (conformance.html).
- Windows arm64 and Linux arm64 formally tier-1 (full test suites in CI).
- Doxygen on every public symbol; `[[nodiscard]]` on pure factories; const locator
  accessors.

### Changed (breaking — the 1.0 freeze, see docs/decisions/API-REVIEW-1.0.md)
- `hist` returns `HistResult{counts, edges, patches}` (mpl `(n, bins, patches)`);
  `pie` returns `PieResult{wedges, texts}`; `errorbar` returns
  `ErrorbarResult{line, caplines, barlines}`; `colorbar` returns a `Colorbar&` handle.
- `savefig` takes `std::filesystem::path`; `annotate` takes `Point`;
  `GridSpec(int, int, GridSpecOpts)` replaces the positional constructor.
- One `CoordSys` enum for Text/Annotation; `LegendLoc` enum replaces the int loc code.
- Renames: `Text::rotation_deg` -> `rotation`, `Figure::axes_list()` -> `axes()`,
  `Axes::yaxis_tick_right()` -> `Axis::tick_right()`; `set_aspect_equal()` removed
  (use `set_aspect("equal")`); `PieOpts`/`ColorbarOpts` string types unified.
- Renderer contract: non-copyable base; `open_group(tag, gid)`; `draw_image` gains
  matplotlib's reserved affine `transform` parameter (backends throw until
  implemented); layout/share plumbing and blended-transform flags are now private.

## [0.7.0] — 2026-07-17 — "Fast Path"

CI-verified on all tier-1 targets + ASan (macOS) + ASan/LSan (Linux) + benchmark gate +
docs job (103 tests).

Plots that used to take seconds now take milliseconds — a 10M-point line saves in
270 ms and a million-point scatter draws 30x faster — with a benchmark suite in CI so
it stays that way, and a docs site that builds from a clean checkout with one command.

### Added
- Benchmarks: Google Benchmark suite (`--preset bench`, `GRAPHLIB_BUILD_BENCHMARKS`)
  with committed baselines (benchmarks/BASELINES.md).
- Path simplification: byte-faithful port of matplotlib's `PathSimplifier`
  (perpendicular-distance merging with forward/backward extrema), gated by
  `Path.should_simplify` semantics and rc `path.simplify` /
  `path.simplify_threshold`, applied to unfilled stroke paths in display space
  on the AGG, SVG and PDF backends; `agg.path.chunksize` chunking (default off).
  10M-point line savefig: 1379 -> 268 ms; 100k-point SVG: 12.8 -> 1.4 ms.
- Marker stamping (AGG): `draw_markers` rasterizes the marker once and replays
  the serialized coverage spans per position, snapped to whole pixels exactly
  like matplotlib's agg backend. 1M-point scatter draw: 5648 -> 187 ms (30x).
  PNG baselines with markers regenerated (<= 1 px snap).
- annotate text boxes: `bbox = TextBboxProps{...}` draws a BoxStyle
  'round'/'square' patch behind the text (quadratic-Bezier corners, pad and
  rounding in fractions of the font size, exactly mpl's vertex list); the
  arrow clips against the drawn box.
- Docs site: `--target docs` assembles landing page + quick start + generated
  gallery + Doxygen API reference into build/<preset>/docs/site (CI-verified
  from a clean checkout).
- CI: ASan+LSan Linux job (leak gate) and a docs-site job.

## [0.6.0] — 2026-07-16 — "Publication Grade"

CI-verified on all five tier-1 targets + ASan + the xvfb interactive job (100 tests).

Camera-ready output from one C++ file: `savefig("figure.pdf")` writes a deterministic
vector PDF with selectable text, `$...$` math works in every label, and time series
format themselves with matplotlib's concise date machinery.

### Added
- Date axes (`graphlib::dates`): `date2num`/`num2date` on C++20 chrono (UTC-naive,
  1970 epoch), oracle-exact `AutoDateLocator` + `ConciseDateFormatter`, and
  `Axes::xaxis_date()` (D17).
- `annotate()` on Axes and pyplot: text placed in data / axes-fraction /
  offset-points coordinates with FancyArrowPatch-style arrows (arrowstyle
  '-', '->', '-|>'; text-bbox clipping, shrink, relpos — D18). Examples
  `17_annotations`, `18_dates`; golden SVGs `annotate_svg`, `dates_svg`.
- Mathtext: `$...$` in any text element (titles, labels, legend, annotate).
  TeX-lite engine over embedded DejaVu (now incl. Oblique): scripts + primes,
  `\frac`, `\sqrt[n]`, `\sum`-style limits, 632-symbol tex2uni table,
  `\mathrm/\mathbf/\mathit`, `\sin`-style function names, binary/relation
  spacing; unsupported commands raise `ValueError` naming the command (D19).
  Example `19_mathtext`; golden `mathtext_svg`.
- PDF backend: `savefig("*.pdf")` — vector output at 72 units/inch with
  selectable, extractable text (Type0/CIDFontType2, Identity-H, ToUnicode;
  full DejaVu embed — D20), FlateDecode content + image XObjects with SMask
  alpha, dashes/caps/joins/clip/ExtGState alpha. Byte-deterministic (no
  timestamps, no /ID): golden PDFs `conformance_pdf`, `text_dates_pdf`.

## [0.5.0] — 2026-07-15 — "It Moves"

CI-verified on all five tier-1 targets + the xvfb interactive job (82 tests incl. ASan).

### Added
- **Interactive windows** (`-DGRAPHLIB_INTERACTIVE=ON`, fetches GLFW — first tier-2
  optional dependency): one window per figure, retina-aware AGG rendering blitted via
  loader-free GL, live resize relayout; `plt::show()` / `plt::pause()`.
- **Navigation**: drag to pan, scroll to zoom at the cursor (log-correct, share-group
  aware), `h` home / `s` save PNG / `q` quit.
- **matplotlib-named events**: `fig.mpl_connect("button_press_event", ...)` with
  `xdata`/`ydata`/`inaxes` hit-testing (log axes inverse-mapped); reentrant-safe registry;
  headless-testable core (backends only translate native input).
- **`FuncAnimation`**: live frame-driven animation (~30 fps comfortably).
- CI: interactive smoke job under xvfb; window path verified on real macOS.
- Without the option, `plt::show()` throws a ValueError explaining how to enable it.

## [0.4.0] — 2026-07-14 — "Images & Fields"

CI-verified on all five tier-1 targets (76 tests incl. ASan).

### Added
- **Colormap engine**: 11 maps with oracle-exact LUTs generated from matplotlib
  (viridis family, coolwarm, RdBu, gray, jet, tab10/20), `Normalize`/`LogNorm`,
  under/over/bad semantics, `get_cmap` registry.
- **`imshow`**: origin 'upper' (inverted y) / 'lower', extents, nearest + bilinear,
  through the new `Renderer::draw_image` (AGG resampling blit; SVG embeds base64 PNG,
  like matplotlib). Full aspect control: `set_aspect('auto'|'equal'|ratio)`.
- **`pcolormesh`** (flat-shaded quads, non-uniform edges, log-axis aware, sticky edges).
- **`contour`/`contourf`** via marching squares (saddle-resolved) with MaxNLocator level
  selection; filled bands as ascending stacked fills (D13).
- **`colorbar`**: space-stealing axes with a gradient strip, right-side ticks + label.
- **scatter `c_array`**: value arrays through cmap/norm for per-point colors.
- Examples 11–14; fields golden scene; 77 oracle colormap/norm cases.

## [0.3.0] — 2026-07-14 — "Everyday Plots"

CI-verified on all five tier-1 targets (66 tests incl. ASan); ~180 oracle fixture cases.

### Added
- **The everyday plot types**: `bar`/`barh` (categorical labels, sticky-zero autoscale),
  `hist` (np.histogram-compatible), `fill_between`, `errorbar` (caps as `_`/`|` markers),
  `step` + drawstyles, `pie` (equal-aspect, frameless), `axh/axvline`, `axh/axvspan`,
  `hlines`/`vlines` — all through new Patch artists (Rectangle/Polygon/Wedge).
- **Layout**: `Figure::subplots(m, n)` + `GridSpec`, mpl-style `add_subplot(r, c, i)`,
  `sharex/sharey` (shared limits, hidden inner labels), `twinx`/`twiny` (far-side axes),
  `suptitle`, metrics-based `tight_layout` v1.
- **Log scales**: `set_x/yscale("log")` with oracle-exact `LogLocator` (including the
  `log(v)/log(b)` rounding subtlety), minor decade subs, minpos clipping, log-space margins,
  unicode-superscript decade labels (D10). Linear minor ticks via `AutoMinorLocator`.
- **rcParams + styles**: typed `rc()` store (~55 keys, KeyError on typos), `style::use`
  with `default`/`ggplot`/`dark_background`; artists capture rc at creation like mpl.
- **Full ScalarFormatter**: offset + scientific notation with the axis-end offset text
  (`1e6`, `+1e8`, `1e−9`), oracle-exact against all fixture cases.
- `set_xticks`/`set_yticks`, `minorticks_on`, `set_axis_off`, `set_aspect_equal`.
- Examples 07–10 (everyday plots, dashboard, log scales, style gallery); 88 new oracle
  fixture cases; 66 tests total.

## [0.2.0] — 2026-07-13 — "Raster & Type"

CI-verified on all five tier-1 targets; glyph-outline SVG goldens byte-identical and PNG
baselines within RMS ≤ 1.0 across macOS/Linux/Windows on x64 and arm64.

### Added
- **PNG output**: vendored AGG 2.4 (matplotlib's own rasterizer, ADR-0002) drives
  `savefig("*.png", {.dpi})` with `savefig.dpi='figure'` semantics and transparency.
- **Real typography**: stb_truetype over embedded DejaVu Sans/Bold — exact metrics,
  kerning, UTF-8, multi-line; text renders as glyph outlines on every backend
  (matplotlib's `svg.fonttype='path'` default); axis/label layout uses true extents.
- **`scatter()`** with pt² sizes (broadcast or per-point), cycle colors, `edgecolors='face'`.
- **`legend()`** with all matplotlib loc codes including a ported `'best'` placement scan,
  translucent frame, line/marker/scatter handles.
- Full matplotlib string-marker set (25 markers).
- PNG image-comparison harness (RMS ≤ 1.0, diff artifacts) + a backend conformance scene
  pinned as SVG byte-golden and AGG PNG baseline.

### Changed
- SVG no longer emits native `<text>` (matches mpl's default); goldens regenerated.

## [0.1.0] — 2026-07-13 — "First Light"

CI-verified on macOS arm64, Linux x86_64/arm64, Windows x86_64/arm64 (+ASan/UBSan);
golden SVGs byte-identical across all five targets.

### Added
- Core object model mirroring matplotlib: `Figure`, `Axes`, `Axis`, `Artist`, `Line2D`,
  `Text`, `Path` (mpl codes incl. NaN gaps), `Bbox`/`Affine2D` with the exact
  `transData = transScale + (transLimits + transAxes)` composition.
- Faithful ports, oracle-verified against matplotlib 3.10.8 fixtures: `MaxNLocator`
  (48/48 ranges), `ScalarFormatter` (incl. unicode minus), `nonsingular`, autoscale with
  5% margins, full color grammar (names/hex/gray/`C0`/`tab:`/`none`), tab10 cycle.
- `plot()` with matplotlib format strings (`"r--o"`), kwargs via designated initializers,
  11 markers with exact mpl geometry, dash patterns scaled by linewidth.
- Deterministic SVG backend (72 dpi pt canvas like mpl's): golden byte-equal tests,
  `<use>` marker defs, clipPath support, unicode-safe text with anchors.
- pyplot facade (`graphlib::pyplot`): figure registry, `gca`/`gcf`, `plot/title/xlabel/
  ylabel/xlim/ylim/grid/text/savefig/close/close_all`.
- Build: CMake presets (dev/asan/release/ci), Catch2 suite (32 tests), `update-baselines`
  target, GitHub Actions matrix (macOS arm64, Linux x64+arm64, Windows x64+arm64, ASan job,
  macOS x86_64 cross slice), 4 gallery examples.
- Project scaffolding: AGENTS.md, ROADMAP.md, docs/DESIGN.md (matplotlib 3.10.8 spec digest),
  docs/PARITY.md, ADR-0001/0002, repo skills.
