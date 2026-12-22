---
name: new-backend
description: Implementing a new rendering backend or extending the Renderer interface (SVG, AGG raster, PDF, GLFW window, …). Use when adding an output format, an interactive canvas, or a new Renderer primitive/fast path — covers the contract, determinism rules, conformance suite, and savefig registration.
---

# Backend implementation guide

## The contract

`Renderer` (in `include/graphlib/backend/renderer.hpp`) mirrors matplotlib's `RendererBase` —
full rationale in DESIGN.md §7.

Required: `draw_path`, `draw_image`, `canvas_size`.
Optional, with working defaults — override only for perf/fidelity: `draw_markers` (default loops
over `draw_path`), `draw_text` (default fills glyph outlines through `draw_path`, mathtext
included), `open_group`/`close_group` (default no-ops).
Fixed: `points_to_pixels` and `dpi`; pass the dpi to the `Renderer` constructor.

Semantics you must honor:

- Device space is pixels. The artist layer produces display coordinates **origin bottom-left**
  (y-up). A y-down backend (SVG, PNG buffer) converts **exactly once**, at emission — one flip
  site per backend, marked with a comment. Never double-flip text vs paths.
- `points_to_pixels(pt) = pt × dpi / 72`; the vector backends (SVG, PDF) construct with dpi 72, so
  their pixels are points.
- Apply **all** of GraphicsContext: stroke color with its alpha (the fill is the `face` argument),
  linewidth (pt→px), dashes (offset + pattern, already ×lw), capstyle
  (butt|round|projecting→square), joinstyle (miter|round|bevel), antialiased flag, clip rect.
- `draw_image`: row 0 lands at the top of `dest`; honor the clip rect, the image alpha and the
  `Interp` mode; throw `ValueError` when `transform` is set (reserved).
- Fills: nonzero winding; stroke and fill are both optional per call.
- **Never measure text yourself** — `detail::layout_text` (`src/text/text_layout.hpp`, over
  FontManager) owns placement; you only emit. Rotation is CCW degrees about the anchor point. An
  override must still handle `$...$` runs, or delegate them to `Renderer::draw_text` as PDF does.

## Determinism (vector backends — golden tests depend on this)

Floats via the shared `detail::fmt_trim` (`src/core/fmt.hpp`: `std::to_chars`, capped precision) — never printf `%f`.
Fixed attribute order. Element ids from a per-canvas counter, never pointer values. Deterministic
iteration (no unordered containers in emission order). Goal: byte-identical files on all platforms.

## Checklist

- [ ] `class XxxRenderer final : public Renderer` under `src/backends/xxx/`; backend headers never
      leak into core or artists.
- [ ] Register the file extension in the single `savefig` dispatch point (`Figure::savefig` in
      `src/core/figure.cpp`). Unknown extension ⇒ `ValueError` listing supported ones.
- [ ] **Conformance scene**: `build_conformance_scene` in `tests/image/conformance_scene.hpp` draws the canonical scene
      (dashed/capped/joined strokes, béziers, markers, rotated + aligned text, clipping, an image,
      alpha overlap). Add baselines for the new backend; eyeball once before committing.
- [ ] Backend-specific unit tests (SVG: minimal well-formedness/structure checks; PDF: xref +
      "opens in a viewer" smoke; raster: corner pixels of a known scene).
- [ ] CI: if the backend needs a system dep (GLFW → xvfb job on Linux), extend the matrix.
- [ ] PARITY.md + example + CHANGELOG fragment.

## Extending the Renderer interface itself

Adding a primitive (a quad-mesh fast path, say) ⇒ provide a default implementation in terms of existing
primitives so every backend keeps working, then override where it pays. Update DESIGN.md §7 and
the conformance scene in the same PR.

## Interactive backends additionally

Translate native events to graphlib Events with matplotlib's names (`button_press_event`,
`motion_notify_event`, `scroll_event`, `key_press_event`, `resize_event`, `draw_event`,
`close_event`). Redraw on damage only — no busy loop. Resize ⇒ new canvas size ⇒ figure re-layout
⇒ redraw (always a full redraw; there is no blitting). Implement `backend::show`/`backend::pause`
(`include/graphlib/backend/interactive.hpp`) and feed native input to `Figure::process_event`; the
event core stays testable without a window (`tests/unit/test_events_nav.cpp`).
