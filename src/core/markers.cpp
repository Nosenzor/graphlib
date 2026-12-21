#include "graphlib/markers.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "graphlib/errors.hpp"

namespace graphlib {

namespace {

struct MarkerDef {
    std::string_view name;
    std::vector<Point> vertices;
    std::vector<std::uint8_t> codes;
    bool filled;
    JoinStyle joinstyle;
    double snap_threshold; // < 0: automatic (mpl None)
};

#include "marker_paths.inc"

// All matplotlib string marker characters, shipped or not (fmt parser needs the full set).
constexpr std::string_view kAllMarkerChars = ".,ov^<>12348spP*hH+xXDd|_";

Marker make_marker(const MarkerDef& def) {
    std::vector<PathCode> codes;
    codes.reserve(def.codes.size());
    for (const auto c : def.codes) {
        codes.push_back(static_cast<PathCode>(c));
    }
    return Marker{def.name, Path(def.vertices, std::move(codes)), def.filled, def.joinstyle,
                  def.snap_threshold < 0.0 ? std::nullopt : std::optional(def.snap_threshold)};
}

} // namespace

Affine2D Marker::prepare(GraphicsContext& gc, double size_px) const {
    gc.joinstyle = joinstyle;
    gc.capstyle = CapStyle::butt;
    gc.snap = snap_threshold ? std::optional(size_px >= *snap_threshold) : std::nullopt;
    if (name == ",") {
        gc.linewidth = 0.0;
        return Affine2D::identity();
    }
    return Affine2D::scaling(size_px, size_px);
}

const Marker& get_marker(std::string_view token) {
    static const std::vector<Marker> markers = [] {
        std::vector<Marker> out;
        for (const auto& def : kMarkerDefs) {
            out.push_back(make_marker(def));
        }
        return out;
    }();
    for (const auto& m : markers) {
        if (m.name == token) {
            return m;
        }
    }
    throw ValueError("Unrecognized marker style '" + std::string(token) + "'");
}

bool is_marker_char(char c) {
    return kAllMarkerChars.find(c) != std::string_view::npos;
}

} // namespace graphlib
