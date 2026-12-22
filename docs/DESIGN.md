# graphlib design — the matplotlib spec digest

Source of truth: **matplotlib 3.10.8** (interrogated from the local installation — signatures,
docstrings, and source; matplotlib.org blocks robot fetchers, use the local install as the oracle).
This document fixes what graphlib replicates and how it maps to C++. Numeric values here were
extracted from the real rcParams/source, not from memory — treat them as locked.

---

## 1. The three layers

matplotlib's architecture, which we replicate 1:1:

| Layer | matplotlib | graphlib |
|-------|-----------|----------|
| Scripting | `matplotlib.pyplot` — stateful, implicit current figure/axes | `graphlib::pyplot` (`namespace plt = graphlib::pyplot;`) |
| Artist | everything drawable is an `Artist`; containers Figure/Axes/Axis | same class names, `graphlib::` |
| Backend | `FigureCanvas` (surface) + `Renderer` (draws) + `GraphicsContext` (stroke/fill state) + `Event` | same names, except that there is no `FigureCanvas` class: `Figure::savefig` picks the renderer, `backend::show` owns the window |

The scripting layer is a thin veneer: `plt::plot(...)` ≡ `gca().plot(...)`. All real logic lives in
the artist layer. The artist layer knows nothing about concrete backends.

## 2. Object model

```
Figure                          owns everything; size in inches × dpi
├── patch (Rectangle)           figure background
├── suptitle (Text)             optional
└── Axes (1..n)                 THE central object; most plotting methods live here
    ├── patch (Rectangle)       axes background
    ├── XAxis / YAxis           each: label (Text), offset text, ticks
    │   ├── major Ticks []      Tick = tick line + grid line + label (Text)
    │   └── minor Ticks []
    ├── Spines ×4               left/right/top/bottom border lines
    ├── title (Text)
    ├── children []             Line2D | Patch | Text | Collection | AxesImage | Legend …
    └── legend (Legend)         optional
```

`Artist` base: `zorder`, `visible`, `alpha`, `label`; transforms and clipping are set up by each
artist's `draw()`.

**zorder defaults** (draw order within an Axes; ties broken by insertion order, stable sort):

| Artist | zorder |
|--------|--------|
| AxesImage | 0 |
| Patch / Collections | 1 |
| Grid + axis ticks | 1.5 (rc `axes.axisbelow` = 'line') |
| Line2D / contour lines | 2 |
| Spines | 2.5 |
| Text | 3 |
| Legend | 5 |

## 3. Draw cycle

`figure.draw(renderer)`:
1. Draw figure patch.
2. For each Axes (by zorder):
   - **Ticks are computed lazily at draw time** from the current view limits
     (Locator → positions, Formatter → labels). Never cached across limit changes.
   - Draw the axes patch, then everything else interleaved by zorder: children, grid + ticks +
     labels, spines, title, legend.
3. `open_group("line2d")` / `close_group()` bracket each artist (gives SVG its `<g id=…>` structure).

## 4. Transform framework

Coordinate frames: **data** → **axes** (0–1 inside the axes box) → **figure** (0–1 in figure) →
**display** (pixels, origin **bottom-left**, y-up).

Exact composition (from `_AxesBase._set_lim_and_transforms`, verbatim semantics):

```
transAxes   = BboxTransformTo(axes.bbox_pixels)
transLimits = BboxTransformFrom(TransformedBbox(viewLim, transScale))
transData   = transScale + (transLimits + transAxes)     // parentheses matter: affine part collapses
```

- `transScale`: identity for linear axes; `log10` per-axis for log scales — the **only nonaffine**
  transform.
- Blended transforms: x from one frame, y from another (x tick lines: data-x blended with axes-y).
- `Bbox` = (x0,y0,x1,y1) with union/expanded/transformed/contains; used for data limits, view
  limits, axes position, text extents.

**C++ mapping (deliberate simplification):** matplotlib has a general lazy transform *graph*.
graphlib has `Affine2D` (6 doubles a b c d e f; `a.then(b)` is mpl's `a + b`) and applies the
per-axis scale as a separate first step: `Axes::scale_point` (nonaffine) then
`Axes::trans_data(canvas)` (the affine part). The renderer contract therefore stays affine-only.

**Units:** figure size **inches** (default 6.4 × 4.8), `dpi` = 100 ⇒ 640×480 px canvas.
Everything styled is in **points**: `px = pt × dpi / 72`. Display origin is bottom-left throughout
the artist layer; each backend converts to its native convention (SVG/PNG are y-down) **exactly
once**, at emission — the flip site carries a comment, and there is only one per backend.

## 5. Path model

The single geometry currency (mirrors `matplotlib.path.Path`):

- `vertices`: N×2 doubles. `codes`: per-vertex, or absent ⇒ implicit polyline (MOVETO then LINETOs).

| code | value | consumes |
|------|-------|----------|
| STOP | 0 | (unused in practice) |
| MOVETO | 1 | 1 pt |
| LINETO | 2 | 1 pt |
| CURVE3 | 3 | 2 pts (quadratic Bézier) |
| CURVE4 | 4 | 3 pts (cubic Bézier) |
| CLOSEPOLY | 79 | 1 (ignored pt) |

- Fill rule: nonzero winding.
- **NaN vertex ⇒ gap** (subpath break) — matplotlib's masked-data behavior for lines.
- Markers are small Paths defined in **points space** around (0,0), stamped at positions
  (`draw_markers`). Unit shapes: circle via 4 CURVE4 arcs (k = 0.5523), square, triangles, etc.
- Curves reach the backend as curves: SVG emits `Q`/`C`, PDF elevates quadratics to cubics, AGG
  flattens with its own `conv_curve`. Simplification of long unfilled strokes
  (`src/core/path_simplify.cpp`, a `PathSimplifier` port) is shared by all three.
- Before a backend emits a path it goes through `detail::device_path`
  (`src/core/path_converters.hpp`), a port of mpl's converter chain: drop non-finite segments →
  clip strokes to the canvas → snap to pixels (raster only) → simplify. NaN and
  infinities therefore never reach the output, nor do far off-canvas coordinates of unfilled
  strokes. `draw_markers` drops positions outside the canvas in PDF, like `backend_pdf`; SVG and AGG
  drop only the markers that cannot reach it. Fills are not clipped, like mpl's.

## 6. GraphicsContext — stroke/fill state handed to the renderer

Fields (`include/graphlib/graphics_context.hpp`, the subset of `GraphicsContextBase` in use):
`color` (stroke RGBA, artist alpha already applied — the fill is `draw_path`'s `face`),
`linewidth` (pt), `dashes` (offset + on/off pattern in pt), `capstyle`, `joinstyle`, `antialiased`
(off for `pcolormesh` cells and `contourf` bands), `snap` (raster pixel snapping: unset snaps
horizontal/vertical paths only), `clip_rect` (device px). There is no arbitrary clip path, hatch or
`url`.

**Dash patterns** (pt at linewidth 1.0, **scaled by linewidth**; from `lines._get_dash_pattern`):

| style | pattern |
|-------|---------|
| `'-'` | solid |
| `'--'` | (3.7, 1.6) |
| `'-.'` | (6.4, 1.6, 1.0, 1.6) |
| `':'` | (1.0, 1.65) |

Cap/join defaults: solid lines cap=`projecting`, dashed cap=`butt`; joinstyle `round` for both.

## 7. Renderer interface — the backend contract

Distilled from `RendererBase` (the actual method set of 3.10.8). The contract is
`include/graphlib/backend/renderer.hpp`; its doc comments are authoritative, this is the shape:

```cpp
struct Size { double width = 0; double height = 0; };             // device px
struct ImageBuffer { int width = 0; int height = 0;               // RGBA8, row 0 at the TOP,
                     std::vector<unsigned char> rgba; };          // straight alpha
enum class Interp { nearest, bilinear };
struct FontProperties { double size_pt = 10.0; bool bold = false; bool italic = false; };
enum class HAlign { left, center, right };
enum class VAlign { baseline, bottom, center, top, center_baseline };
enum class RotationMode { standard, anchor };                     // `standard` is mpl's 'default'

class Renderer {
public:
    explicit Renderer(double dpi) : dpi_(dpi) {}
    virtual ~Renderer() = default;                                // non-copyable

    // ---- required ----
    virtual void draw_path(const GraphicsContext& gc, const Path& path,
                           const Affine2D& transform,
                           const std::optional<Color>& face = std::nullopt) = 0;
    virtual void draw_image(const GraphicsContext& gc, const Bbox& dest, const ImageBuffer& image,
                            Interp interpolation,
                            const std::optional<Affine2D>& transform = std::nullopt) = 0;
    [[nodiscard]] virtual Size canvas_size() const = 0;

    // ---- overridable; the defaults go through draw_path ----
    virtual void draw_markers(const GraphicsContext& gc, const Path& marker,
                              const Affine2D& marker_transform, const Path& positions,
                              const Affine2D& transform,
                              const std::optional<Color>& face = std::nullopt);
    virtual void draw_text(const GraphicsContext& gc, Point pos, std::string_view text,
                           const FontProperties& font, double angle_deg, HAlign ha, VAlign va);

    // ---- structure hooks (vector formats) ----
    virtual void open_group(std::string_view /*tag*/, std::string_view /*gid*/ = {}) {}
    virtual void close_group() {}

    // ---- fixed: px = pt * dpi / 72; vector backends run at dpi 72, so px == pt ----
    [[nodiscard]] double points_to_pixels(double pt) const { return pt * dpi_ / 72.0; }
    [[nodiscard]] double dpi() const { return dpi_; }

private:
    double dpi_;
};
```

- `draw_image`'s `transform` is reserved: every backend throws `ValueError` when it is set.
- `draw_text` rotates about the anchor (`rotation_mode='anchor'`); `Text::draw` converts from
  mpl's default mode, so backends see a single convention. `VAlign::center_baseline` is what mpl
  uses for y tick labels.
- There is no collection or quad-mesh primitive: `scatter` goes through `draw_markers` when all
  points share one size and color, `pcolormesh` through `draw_path`.

Dropped from matplotlib's contract on purpose (recorded in PARITY deviations): `draw_tex` (no TeX),
`draw_gouraud_triangles`, filter/rasterizing hooks, `get_texmanager`.

**Text rule:** metrics (width/height/descent, kerning) come from the shared `FontManager`
(stb_truetype over embedded DejaVu), never from a backend. Backends only choose how to *emit* text:
the default `draw_text` fills glyph outlines through `draw_path` (SVG and AGG — matplotlib's
`svg.fonttype='path'`), PDF writes selectable text in embedded fonts and falls back to outlines for
mathtext. This is what makes layout identical across backends and platforms.

## 8. Ticking pipeline

`view limits → Locator → positions → Formatter → labels`, run lazily at draw time.

- **AutoLocator = MaxNLocator(nbins='auto', steps=[1, 2, 2.5, 5, 10])** — candidate steps are
  decade multiples of the steps list; `'auto'` derives max tick count from axis length (capped 9).
  MaxNLocator defaults: `nbins=10, steps=None, integer=False, symmetric=False, prune=None, min_n_ticks=2`.
  Port `MaxNLocator._raw_ticks` faithfully — do not invent a "nice numbers" algorithm.
- Others: FixedLocator, NullLocator, LogLocator, AutoMinorLocator (divides the major step into
  4 or 5), AutoDateLocator + ConciseDateFormatter.
- **ScalarFormatter:** fixed notation while values are "reasonable"; switches to scientific with an
  **offset/scale text at the axis end** (e.g. `1e6`, `+2.02e3`) otherwise.
- **Autoscale:** dataLim ∪ per-artist sticky edges → add margins (`axes.xmargin = ymargin = 0.05`)
  → `autolimit_mode='data'` (margins only; `'round_numbers'` also expands to locator ticks).
  Sticky edges: bar/hist bottom sticks to 0, imshow sticks to extent — no margin on that side.
- Tick geometry: major size 3.5 pt, minor 2.0 pt, width 0.8 pt, direction `out`, label pad 3.5 pt.
  Grid lines are drawn at major locator positions (minor grid: icebox): `#b0b0b0`, lw 0.8.

## 9. Color & style pipeline

**Color spec grammar** — accepted anywhere a color is (parse once, store RGBA doubles 0–1):

| form | example | notes |
|------|---------|-------|
| single letter | `"r"` | bgrcmykw (8) |
| name | `"rebeccapurple"` | CSS4, 148 names (table vendored from mpl) |
| tab palette | `"tab:blue"` | Tableau 10 |
| hex | `"#1f77b4"`, `"#1f77b480"`, `"#abc"` | 3/4/6/8 digits |
| gray string | `"0.8"` | 0=black … 1=white |
| cycle ref | `"C0"`, `"C12"`… | nth color of rc `axes.prop_cycle`, modulo its length |
| none | `"none"` | fully transparent |
| struct | `Color{r,g,b,a}` | C++ side |

**Default property cycle** (tab10): `#1f77b4 #ff7f0e #2ca02c #d62728 #9467bd #8c564b #e377c2
#7f7f7f #bcbd22 #17becf`.

**Format shorthand** (`plot` only): `fmt = [marker][line][color]` in any order, max one each.
Markers `.,ov^<>12348spP*hH+xXDd|_` · lines `- -- -. :` · colors `bgrcmykw`. E.g. `"r--o"`, `"g^"`.

**Colormaps:** 256-entry tables vendored from mpl (viridis, plasma, inferno, magma, cividis,
coolwarm, RdBu, gray, jet) plus tab10/tab20; `Normalize`
[vmin,vmax]→[0,1], `LogNorm`; under/over/bad colors. Default image cmap: `viridis`.

**rcParams:** typed key→value store, `graphlib::rc()`; style sheets are rc overlays:
`graphlib::style::use("ggplot")`. Sheets: `default`, `ggplot`, `dark_background`.

## 10. Text pipeline

- `FontProperties`: size in pt (default 10), `bold`, `italic`. The family is always the embedded
  DejaVu Sans (regular, Bold, Oblique — real faces, nothing synthesized; Oblique serves mathtext
  italics). No system font lookup.
- Named size factors for the rc `*size` keys (× `font.size`): xx-small 0.579 · x-small 0.694 · small 0.833 · medium 1.0 ·
  large 1.2 · x-large 1.44 · xx-large 1.728.
- `FontManager` (`src/text/font_manager.hpp`, internal) measures single lines and glyphs: advance
  widths + kerning from stb_truetype. `layout_text` (`src/text/text_layout.hpp`, a port of
  `Text._get_layout`) places blocks: multi-line via `\n` (line spacing 1.2×), `ha`
  left|center|right, `va` top|center|baseline|bottom|center_baseline, rotation in CCW degrees with
  `rotation_mode` 'default' or 'anchor'. Everything that needs a text extent goes through it.
- Emission: filled glyph outlines on SVG and AGG; Type0/CIDFontType2 text operators on PDF, with the
  complete DejaVu faces embedded (selectable, not subsetted — PARITY D20).
- mathtext `$...$`: recursive-descent parser for a documented subset — sub/superscripts,
  greek, `\frac`, `\sqrt`, common operators. Everything else ⇒ ValueError, never silent garbage.

## 11. The pyplot facade

Implicit state (mirrors pyplot): figure registry (int → Figure) in activation order; each figure
remembers its current axes (`Figure::sca`/`gca`).
`plt::plot(...)` → `gca().plot(...)`; `plt::figure(n)` creates/activates; `plt::savefig` → `gcf()`;
`plt::close()` / `plt::close(n)` / `plt::close_all()`; `plt::show()` blocks on the interactive event loop (it needs a
build with `GRAPHLIB_INTERACTIVE=ON` and throws `ValueError` otherwise).

```cpp
#include <cmath>
#include <numbers>

#include <graphlib/pyplot.hpp>
#include <graphlib/util.hpp> // linspace
namespace plt = graphlib::pyplot;

int main() {
    auto x = graphlib::linspace(0.0, 2 * std::numbers::pi, 200);
    auto y = x; for (auto& v : y) v = std::sin(v);
    plt::plot(x, y, "b-", {.label = "sin"});
    plt::title("Hello graphlib");
    plt::grid(true);
    plt::savefig("hello.svg");
}
```

## 12. Canonical defaults — locked from matplotlib 3.10.8 rcParams

| key | value |
|-----|-------|
| figure.figsize / dpi / facecolor | 6.4 × 4.8 in / 100 / white → 640×480 px |
| savefig.dpi | 'figure' (inherit) |
| axes box (subplot params) | left .125, right .900, bottom .110, top .880 (wspace .2, hspace .2) |
| font | DejaVu Sans, 10 pt |
| lines | lw 1.5, ls '-', no marker, markersize 6, antialiased, solid cap projecting, dash cap butt, join round |
| prop cycle | tab10 (see §9) |
| axes | edge black lw 0.8, face white, grid off, xmargin/ymargin 0.05, autolimit_mode 'data' |
| title / labels | 'large' (12 pt) pad 6 / 'medium' (10 pt) pad 4 |
| ticks | out, major 3.5 pt, minor 2.0 pt, width 0.8, pad 3.5, labels 'medium' |
| grid | #b0b0b0, lw 0.8, ls '-', alpha 1.0 |
| legend | loc 'best', frameon, framealpha 0.8, edgecolor '0.8', borderpad 0.4 |
| patch | lw 1.0, face C0, edge black |
| image | cmap viridis, origin 'upper', aspect 'equal' (⇒ imshow forces equal axes aspect) |
| hist.bins / scatter.marker / errorbar.capsize | 10 / 'o' / 0.0 |

## 13. Determinism rules (make golden tests possible)

1. Floats in vector output via `detail::fmt_trim` (`src/core/fmt.hpp`): `std::to_chars` in fixed
   notation with a capped number of decimals, trailing zeros trimmed — never `%f` or
   locale-dependent formatting.
2. Attribute order fixed; element ids from a per-canvas counter or a hash of the content
   (never pointer values).
3. All iteration over containers with deterministic order (no unordered_map in render paths — or
   sort at the boundary).
4. Fonts: embedded DejaVu only; no system font lookup.
5. PNG: fixed encoder settings; pixel content is what's compared (RMS), not bytes.
6. No clock, no randomness, no environment reads inside layout/render code paths.
7. No fused multiply-add behind our back (`-ffp-contract=off`): resampled images embed colors, where
   a last-bit difference can select the neighboring colormap entry.

## 14. Not covered

Ordered candidates are in the ROADMAP.md icebox; nothing here is implemented.

3D (mplot3d) · widgets · TeX integration (`usetex`) · HarfBuzz shaping & i18n text · a units
framework (dates are a concrete type, `graphlib::dates`, not a framework) · pandas-style data
adapters · animation export to gif/mp4 (live animation is covered) · image file loading ·
WebAgg-style browser backend · polar & map projections · pick events · path effects · hatching ·
quiver/streamplot/sankey/table · boxplot/violinplot · Gouraud shading.
