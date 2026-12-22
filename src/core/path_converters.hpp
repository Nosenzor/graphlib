#pragma once
// Internal: the vertex-converter chain of matplotlib's src/path_converters.h
// (3.10.8) — PathNanRemover, PathClipper, PathSnapper — as batch passes over a
// Path already in device space. Every backend's draw_path goes through
// device_path(), so what a backend emits is always finite and, for strokes,
// bounded by the canvas.
#include <optional>

#include "graphlib/path.hpp"

namespace graphlib::detail {

/// PathNanRemover: every segment touching a non-finite vertex disappears (a
/// curve goes as a whole) and the next finite vertex starts a new subpath. A
/// CLOSEPOLY after such a gap becomes a LINETO to the subpath start, if that
/// start is finite. The vertex attached to a CLOSEPOLY is never inspected.
[[nodiscard]] Path remove_nonfinite(const Path& path);

/// PathClipper: clip the line segments to the canvas grown by 1 px on each
/// side. Curves pass through unclipped. Only valid for unfilled paths.
[[nodiscard]] Path clip_to_canvas(const Path& path, double width, double height);

/// floor(v + 0.5), robust to the last-ulp differences between compilers (FMA
/// contraction) that would otherwise move a coordinate on a pixel boundary by
/// a whole pixel.
[[nodiscard]] double round_to_pixel(double v);

/// How many whole pixels an image `extent` px wide is resampled to: ceil, with the
/// same robustness (mpl _ImageBase._make_image, round_to_pixel_border).
[[nodiscard]] int image_pixels(double extent);

/// PathSnapper: snap to pixel centers (odd stroke widths) or pixel edges (even
/// widths and fills). `snap` is GraphicsContext::snap: unset snaps only paths of
/// at most 1024 vertices made of horizontal and vertical lines. Returns whether
/// the path was snapped. The path must be in the backend's y-down pixel frame:
/// halves round towards +y there.
bool snap_to_pixels(Path& path, std::optional<bool> snap, double stroke_width_px);

/// What a backend needs from the chain.
struct DevicePathSpec {
    double width = 0.0; // canvas, px
    double height = 0.0;
    /// No fill: clip to the canvas and simplify (rc path.simplify), as mpl does.
    bool stroke_only = false;
    /// Raster backends only: run the snapper, with the stroke width (0 = none).
    bool snapping = false;
    std::optional<bool> snap = std::nullopt;
    double stroke_width_px = 0.0;
};

/// `path` mapped through `transform` and the whole converter chain, in mpl's
/// order: remove non-finite -> clip -> snap -> simplify.
[[nodiscard]] Path device_path(const Path& path, const Affine2D& transform,
                               const DevicePathSpec& spec);

} // namespace graphlib::detail
