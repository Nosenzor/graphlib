# PARITY.md — matplotlib coverage map

The shopping list and scoreboard. Every feature that exists in matplotlib gets a row **before**
implementation (see the `mpl-parity` skill). Update the Status column as work lands.

Status: `planned` → `in-progress` → `done` (or `deviates` — must link a Deviations row, or
`icebox` — not scheduled, see ROADMAP.md).

## pyplot surface

The `graphlib::pyplot` facade acts on the current figure and axes. Everything it wraps is also a
method of `Axes` or `Figure`, named as in matplotlib's object API (`plt::xscale` is
`ax.set_xscale`, `plt::xticks` is `ax.set_xticks`). What has no wrapper (`set_aspect`,
`xaxis_date`, `set_axis_off`, `Axis` methods) is reached through `plt::gca()`.

| Feature | matplotlib | graphlib target | Status |
|---------|-----------|-----------------|--------|
| line plots | `plt.plot` (+fmt strings) | `plt::plot` | done (one x/y pair per call; multi-pair args: icebox) |
| figure/axes creation | `figure`, `subplots`, `subplot`, `sca`, `clf`, `cla` | same | done |
| title / xlabel / ylabel | `title`… | same | done (placed from real text and tick-label extents) |
| limits | `xlim`/`ylim`, autoscale+margins | same | done (oracle-verified; sticky edges) |
| grid | `grid` | same | done (major ticks only; `which='minor'`: icebox) |
| markers | `marker=` + fmt chars | full string set | done (all 25 string markers) |
| save SVG | `savefig("*.svg")` | same | done (72 dpi pt canvas; text as paths = svg.fonttype 'path' default) |
| save PNG (dpi) | `savefig("*.png", dpi=)` | AGG raster, savefig.dpi='figure' semantics | done |
| text on axes | `text` | same | done (real DejaVu metrics; `rotation_mode` 'default' and 'anchor') |
| legend | `legend` (loc, 'best', frame) | ported _find_best_position | done (rounded frame; no `ncols`/`bbox_to_anchor`) |
| scatter | `scatter` (s=, colors, c=+cmap) | `c_array` field for mpl's array form | done (sizes pt², per-point cmap colors) |
| bar / barh | `bar` (+string x), `barh` | same | done (transparent edges, sticky 0; categorical labels on `bar` only, D3) |
| hist | `hist` (bins=10 default; returns n/bins/patches) | `edges` field = mpl's bins-sequence form (D24) | done (np.histogram-compatible; no 'auto' bins) |
| fill_between | `fill_between` | same | done (no `where` mask) |
| errorbar | `errorbar` | same | done (caps as `_` and vertical-bar markers) |
| step | `step` / drawstyle | same | done (pre/mid/post) |
| pie | `pie` | basic (sizes, labels, colors, startangle) | done (equal-aspect box, no frame, no ticks) |
| h/v lines & spans | `axhline`/`axvline`/`axhspan`/`axvspan`, `hlines`/`vlines` | same | done (blended fraction transforms) |
| subplots grid | `subplots(m,n)`, GridSpec, sharex/sharey | same | done (+add_subplot(r,c,i)) |
| twin axes | `twinx`/`twiny` | same | done (pan and zoom together) |
| ticks and labels on the far side | `tick_right`/`tick_top`, `set_label_position` | same | done (`tick_*` leave the axis label alone) |
| log scales | `xscale('log')`… | same (symlog: icebox) | done (oracle-exact LogLocator; mathtext decade labels) |
| manual ticks | `xticks`/`yticks` | same | done |
| minor ticks | `AutoMinorLocator` | same | done (oracle-exact) |
| tight_layout | `tight_layout` | port of mpl's global per-gap algorithm | done (`pad` only; no `h_pad`/`w_pad`/`rect`) |
| suptitle | `suptitle` | same | done |
| styles / rcParams | `rcParams`, `style.use` | `rc()`, `style::use` — default/ggplot/dark | done (typed store of the supported keys, KeyError otherwise; grows on demand) |
| ScalarFormatter offset | offset/sci text at axis end | same algorithm | done (oracle-exact) |
| colormaps + norm | `cm`, `Normalize`, `LogNorm` | 11 maps and their `_r`, oracle-exact LUTs | done (RdBu_r, gray_r, jet_r within 1/255) |
| imshow | `imshow` (origin/extent/aspect/interp) | nearest+bilinear | done (log axes included; origin 'upper' inverts y; 'auto' interp -> nearest, D12) |
| pcolormesh | `pcolormesh` | flat shading, 1D edge arrays | done (sticky edges; works on log axes) |
| contour / contourf | `contour(f)` | marching squares | done (contourpy-exact lines and bands; MaxNLocator levels) |
| colorbar | `colorbar` | space-stealing cax + gradient | done (vertical only; ticks/label right) |
| axes aspect | `set_aspect` auto/equal/num | adjustable='box'; 'datalim' for twinned axes, like mpl | done (no `adjustable` kwarg) |
| show / interactive | `show`, pan/zoom, keymap | GLFW window (GRAPHLIB_INTERACTIVE) | done (direct-manipulation nav, D14; h/s/q keys) |
| events | `mpl_connect` (button/motion/scroll/key/resize/draw/close) | same names + payload fields | done (xdata/ydata/inaxes hit-testing incl. log) |
| animation | `FuncAnimation` + blitting | live only | done (full redraw, D15; explicit run(), D16) |
| save PDF | `savefig("*.pdf")` | vector, selectable text, deterministic | done (full-font CID embed, D20) |
| mathtext | `$...$` subset | sub/sup/primes, \frac, \sqrt[n], greek + 632-symbol tex2uni, \sum limits, \mathrm/bf/it, \sin-style functions, spacing | done (TeX-lite layout, D19) |
| date axis | date2num, AutoDateLocator, ConciseDateFormatter | `std::chrono` based, `xaxis_date()` | done (UTC-naive datenums, 1970 epoch; year->second levels, D17) |
| annotate | `annotate` + arrowprops subset + bbox | arrowstyle '-', '->', '-|>'; boxstyle 'round'/'square' | done (straight arc3 connector; analytic clip, D18) |
| path simplification / chunking | `path.simplify`, `path.simplify_threshold`, `agg.path.chunksize` | PathSimplifier port, oracle-exact | done (unfilled stroke paths, display space, all backends) |
| 3D, widgets, TeX, quiver, streamplot, boxplot, violin, polar, pick, patheffects, sankey, table | — | — | icebox |

## Module map (headers mirror mpl modules)

| matplotlib module | graphlib header |
|-------------------|-----------------|
| pyplot | `<graphlib/pyplot.hpp>` |
| figure / axes / axis / spines | `<graphlib/figure.hpp>` `<graphlib/axes.hpp>` `<graphlib/axis.hpp>` |
| artist / lines / patches / text / image / collections / legend | `<graphlib/artist.hpp>` `<graphlib/lines.hpp>` … |
| path / markers / transforms | `<graphlib/path.hpp>` `<graphlib/markers.hpp>` `<graphlib/transforms.hpp>` |
| ticker | `<graphlib/ticker.hpp>` |
| scale | `<graphlib/axes.hpp>` (`Axes::Scale`, `set_xscale`) |
| colors / cm | `<graphlib/color.hpp>` `<graphlib/colormaps.hpp>` (colormaps + norms) |
| colorbar | `<graphlib/figure.hpp>` (`Figure::colorbar`, `Colorbar`) |
| contour | `<graphlib/contour.hpp>` |
| rcsetup / style | `<graphlib/rc.hpp>` `<graphlib/style.hpp>` |
| font_manager / mathtext | internal, not installed: `src/text/font_manager.hpp`, `src/text/mathtext.hpp` |
| backend_bases / backends.* | `<graphlib/backend/renderer.hpp>` `<graphlib/graphics_context.hpp>`, `<graphlib/backend/{svg,agg,pdf}.hpp>`, `<graphlib/backend/interactive.hpp>` (GLFW window) |
| backend_bases events (`mpl_connect`) | `<graphlib/events.hpp>` |
| gridspec | `<graphlib/gridspec.hpp>` |
| dates | `<graphlib/dates.hpp>` |
| animation | `<graphlib/animation.hpp>` |
| (Python exceptions) / numpy.linspace | `<graphlib/errors.hpp>` / `<graphlib/util.hpp>` |

## Deviations log (deliberate differences — keep short, keep honest)

| # | Deviation | Why |
|---|-----------|-----|
| D1 | kwargs are aggregate option structs (designated initializers), not dynamic dicts | C++; compile-time checked; field names/defaults still mirror mpl |
| D2 | Fonts: the embedded DejaVu family only, no system fonts | determinism across 5 platforms beats font choice |
| D3 | No units framework; data is `double`, dates are datenums (`dates::date2num`, `xaxis_date`), string categories work in `bar` only | mpl's units registry is Python-dynamic |
| D4 | Renderer contract drops `draw_tex`, gouraud, filter hooks | out of scope (see DESIGN §7) |
| D5 | `plt::show()` raises unless built with `GRAPHLIB_INTERACTIVE` | the core has no windowing dependency |
| D6 | NaN in data = gap (mpl behavior) but no masked-array type | NaN is the C++ idiom |
| D7 | Figure numbers are `int` only (no string labels) | keep registry simple |
| D12 | imshow interpolation 'auto' maps to 'nearest' (mpl smooths with a hanning filter when downsampling or upsampling by a small non-integer factor); 'bilinear' follows mpl's `interpolation_stage='auto'` (data at 3x and up, colors below) | no antialiased downsampling filter yet |
| D14 | Navigation is always-on direct manipulation (drag=pan, scroll=zoom), no modal p/o toolbar modes | fewer modes, same capability; toolbar UI is post-1.0 |
| D15 | Animation redraws fully each frame (no blitting) | AGG full-frame is fast enough; blitting is in the icebox |
| D16 | FuncAnimation starts via explicit run(), not implicitly on show() | no hidden timers in a C++ API |
| D17 | Date machinery is UTC-naive (no tz kwarg) and stops at the seconds level (no microsecond locator); unsupported: rrule/tz-aware locators | chrono `sys_days` datenums, mpl's default 1970 epoch; fixture ranges all covered |
| D18 | Annotation arrows clip analytically (mpl bisects Béziers to 0.01 px) and support only the straight `arc3,rad=0` connector + arrowstyles '-', '->', '-|>'; legacy width/headwidth arrowprops and text-rotation-aware bboxes unsupported; with a round text box the arrow clips to the box's rect, not the rounded path | endpoint differences < 0.01 px vs oracle; curved connectors on demand |
| D19 | Mathtext is a TeX-lite port (mpl constants: SHRINK 0.7, sup1/sub1/sub2, script_space; advance-based char packing) — near-mpl, not glyph-exact; no \left/\right auto-delimiters, \text, \operatorname, accents (\hat, \bar, ...); tall radicals have mpl's STIXSize metrics but the DejaVu shape; layout uses the vector metrics on every backend (mpl's Agg pads math images, so in its PNGs log tick labels and the label below them sit 3-6 px lower) | unsupported commands raise ValueError naming the command; visual twin at reading distance |
| D20 | PDF embeds the complete DejaVu faces (no subsetting; ~450 KB/face compressed) and omits /CreationDate + /ID so files are byte-deterministic; mathtext runs are outlines, not text operators; that includes log tick labels | subsetting is a size optimization (icebox); determinism enables golden PDFs |
| D21 | Alignment kwargs (`ha`/`va`) are strong enums (`HAlign`/`VAlign`), not strings | compile-checked; enumerator names mirror mpl's tokens exactly — frozen at 1.0 |
| D22 | Text weight is a boolean `bold` (mpl: `fontweight` scale) | DejaVu ships two weights; a full `fontweight` field can be ADDED later without breaking `bold` |
| D23 | `SubplotsOpts::sharex/sharey` are bool (mpl also accepts 'row'/'col'/'all') | row/col sharing can arrive as an additive overload |
| D24 | `HistOpts::edges` carries mpl's `bins=sequence` form (a separate field, like scatter's `c_array`, per D1) | C++ can't overload one field on int-or-array |
| D25 | The 'xkcd:' survey color names are not accepted | 949 names for one prefix; `to_color` says so in its error |
| D26 | A log locator given unusable limits returns no ticks (mpl raises) | one bad axis should not make the whole figure unsavable |
| D27 | SVG marks `pcolormesh` cells `shape-rendering="crispEdges"` (mpl's SVG shows hairline seams between cells) | same picture as the PNG |
| D28 | Error bars, `hlines` and `vlines` added to an axis that is already log autoscale to their data (mpl 3.10.8 puts the log10 of these LineCollections into `dataLim`, and the lines can end up off screen) | mpl bug; limits should not depend on the call order |
| D29 | `Figure::colorbar` raises for an image of another figure (mpl warns and draws the bar in the image's own figure) | the call names the wrong figure; call it on the image's |

Numbers are never reused. D8 (anchor-only text rotation), D9 (square legend frame), D10 (unicode
superscripts on log axes), D11 (per-cell tight_layout) and D13 (stacked contourf bands) are gone:
graphlib now does what matplotlib does.
