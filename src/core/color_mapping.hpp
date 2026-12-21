#pragma once
// Color rules shared by the artists (ports of matplotlib.colors.to_rgba's alpha
// handling and Normalize.autoscale_None).
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <string>

#include "core/fmt.hpp"
#include "graphlib/color.hpp"
#include "graphlib/colormaps.hpp"
#include "graphlib/errors.hpp"

namespace graphlib::detail {

/// to_rgba(color, alpha): an artist alpha replaces the color's own, but 'none'
/// (and a colormap's transparent 'bad' color) stays invisible.
inline Color with_alpha(Color c, const std::optional<double>& alpha) {
    if (alpha && c.a > 0.0) {
        c.a = *alpha;
    }
    return c;
}

/// The check of Artist.set_alpha, for the alpha kwarg of the plotting methods.
inline std::optional<double> checked_alpha(const std::optional<double>& alpha) {
    if (alpha && !(*alpha >= 0.0 && *alpha <= 1.0)) {
        throw ValueError("alpha (" +
                         (std::isfinite(*alpha) ? fmt_trim(*alpha, 6) : std::string("not finite")) +
                         ") is outside 0-1 range");
    }
    return alpha;
}

/// Linear norm over the finite values, unless vmin/vmax are given.
inline Normalize autoscaled_norm(std::span<const double> values, std::optional<double> vmin,
                                 std::optional<double> vmax) {
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    for (const double v : values) {
        if (std::isfinite(v)) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    }
    const Normalize norm{vmin.value_or(lo <= hi ? lo : 0.0), vmax.value_or(lo <= hi ? hi : 1.0)};
    if (norm.vmin > norm.vmax) {
        throw ValueError("vmin must be less than or equal to vmax");
    }
    return norm;
}

/// Colormap lookup with mpl's masking: non-finite values take the 'bad' color.
inline Color map_value(const Colormap& cmap, const Normalize& norm, double v) {
    return cmap(std::isfinite(v) ? norm(v) : std::numeric_limits<double>::quiet_NaN());
}

} // namespace graphlib::detail
