#include "graphlib/legend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "core/annotate.hpp"
#include "core/color_mapping.hpp"
#include "graphlib/axes.hpp"
#include "graphlib/backend/renderer.hpp"
#include "graphlib/errors.hpp"
#include "text/text_layout.hpp"

namespace graphlib {

namespace {

// Default rc legend.* spacings, in font-size units (multiply by fontsize px).
constexpr double kLabelSpacing = 0.5;
constexpr double kHandleLength = 2.0;
constexpr double kHandleHeight = 0.7;
constexpr double kHandleTextPad = 0.8;
constexpr double kRoundingSize = 0.2; // legend.fancybox: "round,rounding_size=0.2"

// Anchor letters per loc code (offsetbox._get_anchored_bbox):
// [_, NE, NW, SW, SE, E, W, E, S, N, C] — 'right'(5) and 'center right'(7)
// both anchor East, an mpl quirk kept as-is.
enum class Anchor { NE, NW, SW, SE, E, W, S, N, C };
constexpr std::array<Anchor, 11> kAnchors = {Anchor::C /*unused slot 0*/,
                                             Anchor::NE,
                                             Anchor::NW,
                                             Anchor::SW,
                                             Anchor::SE,
                                             Anchor::E,
                                             Anchor::W,
                                             Anchor::E,
                                             Anchor::S,
                                             Anchor::N,
                                             Anchor::C};

Point anchored_origin(Anchor a, double w, double h, const Bbox& container) {
    double x = 0;
    double y = 0;
    switch (a) { // x
    case Anchor::NE:
    case Anchor::SE:
    case Anchor::E:
        x = container.x1() - w;
        break;
    case Anchor::NW:
    case Anchor::SW:
    case Anchor::W:
        x = container.x0();
        break;
    case Anchor::N:
    case Anchor::S:
    case Anchor::C:
        x = (container.x0() + container.x1()) / 2.0 - w / 2.0;
        break;
    }
    switch (a) { // y (display coords, y-up)
    case Anchor::NE:
    case Anchor::NW:
    case Anchor::N:
        y = container.y1() - h;
        break;
    case Anchor::SE:
    case Anchor::SW:
    case Anchor::S:
        y = container.y0();
        break;
    case Anchor::E:
    case Anchor::W:
    case Anchor::C:
        y = (container.y0() + container.y1()) / 2.0 - h / 2.0;
        break;
    }
    return {x, y};
}

// Port of _path.h segment_intersects_rectangle (strict: touching is no hit).
bool segment_intersects_rectangle(Point p, Point q, const Bbox& box) {
    const double cx = (box.x0() + box.x1()) * 0.5;
    const double cy = (box.y0() + box.y1()) * 0.5;
    const double w = box.width();
    const double h = box.height();
    return std::abs(p.x + q.x - 2.0 * cx) < std::abs(p.x - q.x) + w &&
           std::abs(p.y + q.y - 2.0 * cy) < std::abs(p.y - q.y) + h &&
           2.0 * std::abs((p.x - cx) * (p.y - q.y) - (p.y - cy) * (p.x - q.x)) <
               w * std::abs(p.y - q.y) + h * std::abs(p.x - q.x);
}

// Path.intersects_bbox(filled=False): NaN vertices are dropped, so the segment
// bridging a gap counts (mpl PathNanRemover in curve mode).
bool polyline_intersects(const std::vector<Point>& line, const Bbox& box) {
    const Point* prev = nullptr;
    for (const Point& p : line) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
            continue;
        }
        if (prev == nullptr ? box.contains(p) : segment_intersects_rectangle(*prev, p, box)) {
            return true;
        }
        prev = &p;
    }
    return false;
}

// Bbox.count_contains: strictly inside; NaN compares false.
int count_inside(const std::vector<Point>& points, const Bbox& box) {
    int n = 0;
    for (const Point& p : points) {
        n += (p.x > box.x0() && p.x < box.x1() && p.y > box.y0() && p.y < box.y1()) ? 1 : 0;
    }
    return n;
}

bool overlaps(const Bbox& a, const Bbox& b) {
    return !(b.x1() <= a.x0() || b.y1() <= a.y0() || b.x0() >= a.x1() || b.y0() >= a.y1());
}

// Port of the default Legend packing (legend.py _init_legend_box plus
// offsetbox.py TextArea/HPacker/VPacker): each row aligns the handle box
// [0, 0.7 em] and the label on a common baseline.
struct LegendRow {
    double ascent = 0.0;  // row top above the baseline
    double descent = 0.0; // row bottom below the baseline
    double text_y = 0.0;  // last text baseline relative to the row baseline
};

struct LegendPacking {
    std::vector<LegendRow> rows;
    double width = 0.0;
    double height = 0.0;
};

LegendPacking pack(const std::vector<Legend::Entry>& entries, double em, double borderpad) {
    const detail::TextLayout lp =
        detail::layout_text("lp", em, false, HAlign::left, VAlign::baseline);
    LegendPacking out;
    if (entries.empty()) { // mpl still draws the (empty) frame
        out.width = out.height = 2.0 * borderpad * em;
        return out;
    }
    double label_width = 0.0;
    out.height =
        2.0 * borderpad * em + static_cast<double>(entries.size() - 1) * kLabelSpacing * em;
    for (const Legend::Entry& e : entries) {
        const detail::TextLayout text =
            detail::layout_text(e.label, em, false, HAlign::left, VAlign::baseline);
        const double h = text.bbox.height();
        LegendRow row;
        if (text.lines.size() > 1) { // multilinebaseline: center the block
            row.descent = 0.5 * h - 0.5 * lp.bbox.y1();
            row.text_y = text.descent - row.descent;
            row.ascent = h - row.descent;
        } else {
            row.descent = text.descent;
            row.ascent = std::max(lp.bbox.y1(), h - text.descent);
        }
        row.descent = std::max(row.descent, 0.0);
        row.ascent = std::max(row.ascent, kHandleHeight * em);
        label_width = std::max(label_width, text.bbox.width());
        out.height += row.ascent + row.descent;
        out.rows.push_back(row);
    }
    out.width = (2.0 * borderpad + kHandleLength + kHandleTextPad) * em + label_width;
    return out;
}

} // namespace

LegendLoc Legend::parse_loc(std::string_view loc) {
    static constexpr std::array<std::string_view, 11> names = {
        "best",        "upper right",  "upper left",   "lower left",   "lower right", "right",
        "center left", "center right", "lower center", "upper center", "center"};
    for (size_t i = 0; i < names.size(); ++i) {
        if (loc == names[i]) {
            return static_cast<LegendLoc>(i);
        }
    }
    throw ValueError("legend: unrecognized loc '" + std::string(loc) + "'");
}

// Port of Legend._find_best_position / _get_anchored_bbox.
Bbox Legend::frame_bbox(Size canvas, double ppt) const {
    if (!visible || axes == nullptr) {
        return Bbox::null();
    }
    const double em = fontsize * ppt;
    const LegendPacking packing = pack(entries, em, borderpad_);
    const Bbox axes_box = axes->bbox_pixels(canvas);
    const double pad = borderaxespad_ * em;
    const Bbox container = Bbox::from_extents(axes_box.x0() + pad, axes_box.y0() + pad,
                                              axes_box.x1() - pad, axes_box.y1() - pad);
    const auto place = [&](int code) {
        const Point o = anchored_origin(kAnchors[static_cast<size_t>(code)], packing.width,
                                        packing.height, container);
        return Bbox::from_extents(o.x, o.y, o.x + packing.width, o.y + packing.height);
    };
    if (loc != LegendLoc::best) {
        return place(static_cast<int>(loc));
    }
    const Axes::LegendObstacles obstacles = axes->legend_obstacles(canvas, ppt);
    Bbox best = Bbox::null();
    int best_badness = std::numeric_limits<int>::max();
    for (int code = 1; code <= 10; ++code) {
        const Bbox box = place(code);
        int badness = count_inside(obstacles.offsets, box);
        for (const Bbox& other : obstacles.bboxes) {
            badness += !other.is_null() && overlaps(box, other) ? 1 : 0;
        }
        for (const auto& line : obstacles.lines) {
            badness += count_inside(line, box) + (polyline_intersects(line, box) ? 1 : 0);
        }
        if (badness < best_badness) { // strict '<' favors lower codes on ties
            best_badness = badness;
            best = box;
        }
        if (badness == 0) {
            break;
        }
    }
    return best;
}

void Legend::draw(Renderer& renderer) {
    const double ppt = renderer.points_to_pixels(1.0);
    const Bbox box = frame_bbox(renderer.canvas_size(), ppt);
    if (box.is_null()) {
        return;
    }
    const double em = fontsize * ppt;
    const LegendPacking packing = pack(entries, em, borderpad_);

    renderer.open_group("legend");
    if (frameon) { // framealpha applies to the whole patch, edge included
        GraphicsContext gc;
        gc.color = detail::with_alpha(edgecolor_, framealpha);
        gc.linewidth = frame_linewidth_;
        const Color face = detail::with_alpha(facecolor_, framealpha);
        renderer.draw_path(gc, detail::round_box_path(box, kRoundingSize * em),
                           Affine2D::identity(), face);
    }

    const double hx0 = box.x0() + borderpad_ * em;
    const double handle_len = kHandleLength * em;
    const double handle_h = kHandleHeight * em;
    double top = box.y1() - borderpad_ * em;
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry& e = entries[i];
        const LegendRow& row = packing.rows[i];
        const double base = top - row.ascent;
        if (e.patch_swatch) { // bar/hist/fill handle: filled rectangle
            GraphicsContext gc;
            gc.color = e.patch_edgecolor;
            gc.linewidth = e.patch_linewidth;
            Path swatch;
            swatch.move_to(hx0, base);
            swatch.line_to(hx0 + handle_len, base);
            swatch.line_to(hx0 + handle_len, base + handle_h);
            swatch.line_to(hx0, base + handle_h);
            swatch.close_subpath();
            renderer.draw_path(gc, swatch, Affine2D::identity(), e.patch_facecolor);
        }
        if (e.errorbars) { // HandlerErrorbar: half a font size to each side
            const Entry::ErrorBars& eb = *e.errorbars;
            const Point center{hx0 + handle_len / 2.0, base + handle_h / 2.0};
            GraphicsContext gc;
            gc.color = eb.color;
            for (const bool vertical : {false, true}) {
                if (!(vertical ? eb.y : eb.x)) {
                    continue;
                }
                const double dx = vertical ? 0.0 : 0.5 * em;
                const double dy = vertical ? 0.5 * em : 0.0;
                Path bar;
                bar.move_to(center.x - dx, center.y - dy);
                bar.line_to(center.x + dx, center.y + dy);
                gc.linewidth = eb.linewidth;
                renderer.draw_path(gc, bar, Affine2D::identity());
                if (eb.capsize > 0.0) {
                    gc.linewidth = eb.capwidth;
                    renderer.draw_markers(gc, get_marker(vertical ? "_" : "|").path,
                                          Affine2D::scaling(eb.capsize * ppt, eb.capsize * ppt),
                                          bar, Affine2D::identity(), std::nullopt);
                }
            }
        }
        if (e.linestyle.drawn()) {
            GraphicsContext gc;
            gc.color = e.color;
            if (alpha) {
                gc.color.a = *alpha;
            }
            gc.linewidth = e.linewidth;
            gc.dashes = e.linestyle.dash_pattern(e.linewidth);
            gc.capstyle = e.butt_line ? CapStyle::butt : e.linestyle.default_capstyle();
            Path sample;
            sample.move_to(hx0, base + handle_h / 2.0);
            sample.line_to(hx0 + handle_len, base + handle_h / 2.0);
            renderer.draw_path(gc, sample, Affine2D::identity());
        }
        if (e.marker != nullptr) {
            GraphicsContext mgc;
            mgc.color = e.markeredgecolor;
            mgc.linewidth = e.markeredgewidth;
            const double s = e.markersize * e.marker_scale * ppt; // rc legend.markerscale
            const bool scatter = e.marker_y != 0.5;               // drawn like PathCollection::draw
            const Affine2D marker_tf =
                scatter ? Affine2D::scaling(s, s) : e.marker->prepare(mgc, s);
            if (scatter) {
                mgc.joinstyle = JoinStyle::round;
            }
            Path pos;
            pos.move_to(hx0 + handle_len / 2.0, base + e.marker_y * handle_h);
            renderer.draw_markers(mgc, e.marker->path, marker_tf, pos, Affine2D::identity(),
                                  e.marker->filled ? std::optional(e.markerfacecolor)
                                                   : std::nullopt);
        }
        GraphicsContext text_gc;
        text_gc.color = labelcolor_;
        renderer.draw_text(text_gc, {hx0 + handle_len + kHandleTextPad * em, base + row.text_y},
                           e.label, FontProperties{fontsize, false, false}, 0.0, HAlign::left,
                           VAlign::baseline);
        top = base - row.descent - kLabelSpacing * em;
    }
    renderer.close_group();
}

} // namespace graphlib
