#include "core/path_converters.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "core/path_simplify.hpp"
#include "graphlib/rc.hpp"

namespace graphlib::detail {

namespace {

bool finite(const Point& p) {
    return std::isfinite(p.x) && std::isfinite(p.y);
}

/// Vertices consumed by one segment of the given code.
size_t segment_size(PathCode code) {
    switch (code) {
    case PathCode::curve3:
        return 2;
    case PathCode::curve4:
        return 3;
    default:
        return 1;
    }
}

/// Output of a pass: codes are always explicit.
struct PathBuilder {
    std::vector<Point> vertices;
    std::vector<PathCode> codes;

    void push(PathCode code, const Point& p) {
        vertices.push_back(p);
        codes.push_back(code);
    }
    [[nodiscard]] Path take() { return {std::move(vertices), std::move(codes)}; }
};

struct ClipRect {
    double x0, y0, x1, y1;

    [[nodiscard]] bool contains(const Point& p) const {
        return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1;
    }
};

// Liang-Barsky outcodes and helpers, as in agg_clip_liang_barsky.h.
constexpr unsigned kXClipped = 5;  // right 1, left 4
constexpr unsigned kYClipped = 10; // top 2, bottom 8

unsigned outcode(const Point& p, const ClipRect& r) {
    return (p.x > r.x1 ? 1U : 0U) | (p.y > r.y1 ? 2U : 0U) | (p.x < r.x0 ? 4U : 0U) |
           (p.y < r.y0 ? 8U : 0U);
}

/// Move `p` (an endpoint of a-b with the given outcode) onto the rectangle.
bool clip_move_point(const Point& a, const Point& b, const ClipRect& r, Point& p, unsigned flags) {
    if ((flags & kXClipped) != 0) {
        if (a.x == b.x) {
            return false;
        }
        const double bound = (flags & 4U) != 0 ? r.x0 : r.x1;
        p.y = (bound - a.x) / (b.x - a.x) * (b.y - a.y) + a.y; // ratio first: no overflow
        p.x = bound;
    }
    const unsigned yflags = (p.y > r.y1 ? 2U : 0U) | (p.y < r.y0 ? 8U : 0U);
    if (yflags != 0) {
        if (a.y == b.y) {
            return false;
        }
        const double bound = (yflags & 8U) != 0 ? r.y0 : r.y1;
        p.x = (bound - a.y) / (b.y - a.y) * (b.x - a.x) + a.x;
        p.y = bound;
    }
    return true;
}

/// >= 4: fully clipped; bit 0 / bit 1: first / second point was moved.
unsigned clip_line_segment(Point& p1, Point& p2, const ClipRect& r) {
    const unsigned f1 = outcode(p1, r);
    const unsigned f2 = outcode(p2, r);
    if ((f1 | f2) == 0) {
        return 0;
    }
    if ((f1 & kXClipped) != 0 && (f1 & kXClipped) == (f2 & kXClipped)) {
        return 4;
    }
    if ((f1 & kYClipped) != 0 && (f1 & kYClipped) == (f2 & kYClipped)) {
        return 4;
    }
    const Point a = p1;
    const Point b = p2;
    const auto collapsed = [&] { return p1.x == p2.x && p1.y == p2.y; };
    unsigned ret = 0;
    if (f1 != 0) {
        if (!clip_move_point(a, b, r, p1, f1) || collapsed()) {
            return 4;
        }
        ret |= 1;
    }
    if (f2 != 0) {
        if (!clip_move_point(a, b, r, p2, f2) || collapsed()) {
            return 4;
        }
        ret |= 2;
    }
    return ret;
}

} // namespace

Path remove_nonfinite(const Path& path) {
    const auto verts = path.vertices();
    PathBuilder out;
    out.vertices.reserve(verts.size());
    out.codes.reserve(verts.size());

    if (!path.has_codes()) { // polyline: a gap just lifts the pen
        bool pen_up = true;
        for (const Point& v : verts) {
            if (!finite(v)) {
                pen_up = true;
                continue;
            }
            out.push(pen_up ? PathCode::moveto : PathCode::lineto, v);
            pen_up = false;
        }
        return out.take();
    }

    Point init;                      // start of the current subpath
    bool was_broken = false;         // a gap was cut out of the current subpath
    bool last_segment_valid = false; // the segment before this one was finite
    bool needs_moveto = false;       // a gap is pending with no finite endpoint
    std::optional<Point> resume;     // finite endpoint of a dropped segment
    size_t i = 0;
    while (i < verts.size()) {
        const PathCode code = path.code_at(i);
        if (code == PathCode::stop) {
            break;
        }
        if (code == PathCode::closepoly) {
            if (!was_broken) {
                out.push(PathCode::closepoly, verts[i]);
            } else if (last_segment_valid && finite(init)) {
                // Closing would jump to the last gap's MOVETO, not to `init`.
                out.push(PathCode::lineto, init);
            }
            ++i;
            continue;
        }
        if (code == PathCode::moveto) {
            init = verts[i];
            was_broken = false;
        }
        const size_t n = std::min(segment_size(code), verts.size() - i);
        last_segment_valid = true;
        for (size_t k = 0; k < n; ++k) {
            last_segment_valid = last_segment_valid && finite(verts[i + k]);
        }
        const Point end = verts[i + n - 1];
        if (last_segment_valid) {
            if (code != PathCode::moveto) {
                if (resume) {
                    out.push(PathCode::moveto, *resume);
                } else if (needs_moveto) {
                    out.push(PathCode::moveto, verts[i]);
                }
            }
            for (size_t k = 0; k < n; ++k) {
                out.push(code, verts[i + k]);
            }
            resume.reset();
            needs_moveto = false;
        } else {
            was_broken = true;
            resume = finite(end) ? std::optional(end) : std::nullopt;
            needs_moveto = !resume;
        }
        i += n;
    }
    return out.take();
}

Path clip_to_canvas(const Path& path, double width, double height) {
    const ClipRect rect{-1.0, -1.0, width + 1.0, height + 1.0};
    const auto verts = path.vertices();
    PathBuilder out;
    out.vertices.reserve(verts.size());
    out.codes.reserve(verts.size());

    Point init;
    Point last;
    bool pending_moveto = true; // `last` has not been emitted as a MOVETO yet
    bool has_init = false;
    bool was_clipped = false; // something of the current subpath is gone

    const auto line_to = [&](Point p, bool closing) {
        Point a = last;
        Point b = p;
        const unsigned moved = clip_line_segment(a, b, rect);
        was_clipped = was_clipped || moved != 0;
        if (moved >= 4) {
            return;
        }
        if ((moved & 1U) != 0 || pending_moveto) {
            out.push(PathCode::moveto, a);
        }
        out.push(PathCode::lineto, b);
        if (closing && !was_clipped) {
            out.push(PathCode::closepoly, b);
        }
        pending_moveto = false;
    };
    const auto flush_moveto = [&] { // a MOVETO nothing was drawn from
        if (pending_moveto && has_init && rect.contains(last)) {
            out.push(PathCode::moveto, last);
        }
    };

    for (size_t i = 0; i < verts.size(); ++i) {
        const Point& v = verts[i];
        const PathCode code = path.code_at(i);
        if (code == PathCode::stop) {
            break;
        }
        switch (code) {
        case PathCode::moveto:
            flush_moveto();
            init = last = v;
            has_init = true;
            pending_moveto = true;
            was_clipped = false;
            break;
        case PathCode::lineto:
            line_to(v, false);
            last = v;
            break;
        case PathCode::closepoly:
            if (has_init) {
                line_to(init, true);
                last = init;
            }
            break;
        default: // Bezier vertices pass through verbatim
            if (pending_moveto) {
                out.push(PathCode::moveto, last);
                pending_moveto = false;
            }
            out.push(code, v);
            last = v;
            break;
        }
    }
    flush_moveto();
    return out.take();
}

double round_to_pixel(double v) {
    // Beyond 1e9 px the scaled value has no fraction left (and could overflow).
    return std::abs(v) < 1e9 ? std::floor(std::round(v * 1e6) / 1e6 + 0.5) : std::floor(v + 0.5);
}

int image_pixels(double extent) {
    return static_cast<int>(std::ceil(extent - 1e-6));
}

bool snap_to_pixels(Path& path, std::optional<bool> snap, double stroke_width_px) {
    const auto verts = path.vertices();
    if (!snap) { // SNAP_AUTO
        if (verts.empty() || verts.size() > 1024) {
            return false;
        }
        for (size_t i = 1; i < verts.size(); ++i) {
            const PathCode code = path.code_at(i);
            if (code == PathCode::curve3 || code == PathCode::curve4 ||
                (code == PathCode::lineto && std::abs(verts[i].x - verts[i - 1].x) >= 1e-4 &&
                 std::abs(verts[i].y - verts[i - 1].y) >= 1e-4)) {
                return false;
            }
        }
    } else if (!*snap) {
        return false;
    }
    const bool odd = std::fmod(std::floor(stroke_width_px + 0.5), 2.0) == 1.0;
    const double offset = odd ? 0.5 : 0.0;
    path.remap([offset](const Point& p) {
        return Point{round_to_pixel(p.x) + offset, round_to_pixel(p.y) + offset};
    });
    return true;
}

Path device_path(const Path& path, const Affine2D& transform, const DevicePathSpec& spec) {
    // One comparison per vertex decides whether the converters can be skipped
    // altogether (NaN fails every comparison) — the common case.
    constexpr double kMax = std::numeric_limits<double>::max();
    const ClipRect bounds = spec.stroke_only
                                ? ClipRect{-1.0, -1.0, spec.width + 1.0, spec.height + 1.0}
                                : ClipRect{-kMax, -kMax, kMax, kMax};
    bool clean = true;
    Path out = path.mapped([&](const Point& p) {
        const Point q = transform.apply(p);
        clean = clean && bounds.contains(q);
        return q;
    });
    if (!clean) {
        out = remove_nonfinite(out);
        if (spec.stroke_only) {
            out = clip_to_canvas(out, spec.width, spec.height);
        }
    }
    if (spec.snapping) {
        // mpl gates automatic snapping on the size of the original path.
        const std::optional<bool> snap =
            !spec.snap && path.size() > 1024 ? std::optional(false) : spec.snap;
        snap_to_pixels(out, snap, spec.stroke_width_px);
    }
    if (spec.stroke_only && should_simplify(path)) {
        out = simplify_path(out, rc().number("path.simplify_threshold"));
    }
    return out;
}

} // namespace graphlib::detail
