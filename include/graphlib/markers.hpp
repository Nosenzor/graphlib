#pragma once
// Marker geometry (mirrors matplotlib.markers) — paths are in "marker units":
// 1 unit == markersize in points; scale by points_to_pixels(markersize) at draw.
// Tables are generated from matplotlib by tools/gen_tables.py.
#include <optional>
#include <string_view>

#include "graphlib/graphics_context.hpp"
#include "graphlib/path.hpp"

namespace graphlib {

struct Marker {
    std::string_view name;
    Path path;                              // marker units, centered on (0,0)
    bool filled;                            // unfilled markers (+, x, ...) are stroke-only
    JoinStyle joinstyle = JoinStyle::round; // mpl MarkerStyle.get_joinstyle()
    /// Marker size in px from which every vertex is snapped to the pixel grid
    /// (infinity: never); unset leaves the choice to the backend. Mirrors
    /// MarkerStyle.get_snap_threshold().
    std::optional<double> snap_threshold{};

    /// Set the marker-specific stroke state (join, cap, snapping) on `gc` and
    /// return the marker units -> px transform for a marker of `size_px`, as
    /// Line2D.draw does. The pixel marker ',' ignores the size and has no edge.
    [[nodiscard]] Affine2D prepare(GraphicsContext& gc, double size_px) const;
};

/// Look up a marker token ('o', 's', '^', …). Throws graphlib::ValueError for
/// unknown tokens.
const Marker& get_marker(std::string_view token);

/// True if `c` is any matplotlib marker character (".,ov^<>12348spP*hH+xXDd|_") —
/// used by the plot() format-string parser.
bool is_marker_char(char c);

} // namespace graphlib
