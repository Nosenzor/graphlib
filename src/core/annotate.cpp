// Annotation artist + the FancyArrowPatch geometry pipeline it draws with.
// Port of matplotlib.text.Annotation.update_positions and
// patches.ArrowStyle._Curve.transmute, specialized to the default straight
// "arc3,rad=0" connector (docs/PARITY.md).
#include "core/annotate.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include "core/color_mapping.hpp"
#include "graphlib/axes.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/path.hpp"
#include "graphlib/rc.hpp"
#include "graphlib/text.hpp"
#include "text/text_layout.hpp"

namespace graphlib {

namespace detail {

ArrowStyleSpec parse_arrowstyle(std::string_view style) {
    if (style == "-") {
        return {false, false};
    }
    if (style == "->") {
        return {true, false};
    }
    if (style == "-|>") {
        return {true, true};
    }
    throw ValueError("annotate: unsupported arrowstyle '" + std::string(style) +
                     "' (graphlib supports '-', '->', '-|>')");
}

ArrowGeometry build_arrow(Point posA, Point posB, const std::optional<Bbox>& patchA,
                          double shrinkA_px, double shrinkB_px, const ArrowStyleSpec& style,
                          double mutation_px, double linewidth_px) {
    Point a = posA;
    Point b = posB;

    // Clip the tail out of patchA — only when the path actually starts inside
    // and leaves it, like mpl's split_path_inout (ValueError -> clip skipped).
    if (patchA) {
        const auto inside = [&](const Point& p) {
            return p.x >= patchA->x0() && p.x <= patchA->x1() && p.y >= patchA->y0() &&
                   p.y <= patchA->y1();
        };
        if (inside(a) && !inside(b)) {
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            double t = std::numeric_limits<double>::infinity();
            if (dx > 0.0) {
                t = std::min(t, (patchA->x1() - a.x) / dx);
            } else if (dx < 0.0) {
                t = std::min(t, (patchA->x0() - a.x) / dx);
            }
            if (dy > 0.0) {
                t = std::min(t, (patchA->y1() - a.y) / dy);
            } else if (dy < 0.0) {
                t = std::min(t, (patchA->y0() - a.y) / dy);
            }
            if (std::isfinite(t) && t > 0.0 && t < 1.0) {
                a = {a.x + t * dx, a.y + t * dy};
            }
        }
    }

    // Shrink circles centered on the (clipped) endpoints; skipped when the
    // whole remaining path lies inside the circle (mpl behavior).
    const auto pull = [](Point& p, const Point& toward, double r) {
        const double d =
            std::sqrt((toward.x - p.x) * (toward.x - p.x) + (toward.y - p.y) * (toward.y - p.y));
        if (r > 0.0 && d > r) {
            p = {p.x + (toward.x - p.x) * r / d, p.y + (toward.y - p.y) * r / d};
        }
    };
    pull(a, b, shrinkA_px);
    pull(b, a, shrinkB_px);

    ArrowGeometry out;
    out.tail_begin = a;
    out.tail_end = b;
    if (!style.head || (a.x == b.x && a.y == b.y)) {
        return out;
    }

    // ArrowStyle._Curve.transmute / _get_arrow_wedge: an open (or filled)
    // wedge at the tip, plus a pad that pulls the tail back so its projected
    // cap does not overshoot the tip.
    const double head_length = 0.4 * mutation_px; // _Curve defaults
    const double head_width = 0.2 * mutation_px;
    const double head_dist = std::sqrt(head_length * head_length + head_width * head_width);
    const double cos_t = head_length / head_dist;
    const double sin_t = head_width / head_dist;

    double dx = a.x - b.x; // from the tip back along the tail
    double dy = a.y - b.y;
    double cp = std::sqrt(dx * dx + dy * dy);
    if (cp == 0.0) {
        cp = 1.0;
    }
    const double pad = 0.5 * linewidth_px / sin_t;
    const double ddx = pad * dx / cp;
    const double ddy = pad * dy / cp;
    dx = dx / cp * head_dist;
    dy = dy / cp * head_dist;
    const Point barb1{cos_t * dx + sin_t * dy, -sin_t * dx + cos_t * dy};
    const Point barb2{cos_t * dx - sin_t * dy, sin_t * dx + cos_t * dy};

    const Point tip{b.x + ddx, b.y + ddy};
    out.head = {{tip.x + barb1.x, tip.y + barb1.y}, tip, {tip.x + barb2.x, tip.y + barb2.y}};
    out.head_filled = style.filled;
    out.tail_end = tip;
    return out;
}

namespace {

// Everything Annotation::draw and annotation_window_extent agree on.
struct AnnotationLayout {
    bool shown = false; // mpl _check_xy: data-anchored points must be inside the axes
    Point text_px;
    Bbox text_box = Bbox::null();
    std::optional<Bbox> patch; // the drawn bbox_props rect
    std::optional<ArrowGeometry> arrow;
};

AnnotationLayout layout_annotation(const Annotation& ann, Size canvas, double ppt) {
    AnnotationLayout out;
    const Axes& axes = *ann.axes;
    const Bbox axes_box = axes.bbox_pixels(canvas);
    const auto to_display = [&](Point p, CoordSys cs, Point ref) -> Point {
        switch (cs) {
        case CoordSys::data:
            return axes.trans_data(canvas).apply(axes.scale_point(p));
        case CoordSys::axes_fraction:
            return {axes_box.x0() + p.x * axes_box.width(),
                    axes_box.y0() + p.y * axes_box.height()};
        case CoordSys::pixels:
            return p;
        case CoordSys::offset_points:
            break;
        }
        return {ref.x + p.x * ppt, ref.y + p.y * ppt};
    };
    const Point xy_px = to_display(ann.xy, ann.xycoords, {});
    out.shown = ann.visible && std::isfinite(xy_px.x) && std::isfinite(xy_px.y) &&
                (ann.xycoords != CoordSys::data || axes_box.contains(xy_px));
    if (!out.shown) {
        return out;
    }
    out.text_px = to_display(ann.xytext, ann.textcoords, xy_px);

    const Text& text = ann.text;
    const double em = text.fontsize * ppt;
    if (text.text.empty()) {
        out.text_box =
            Bbox::from_extents(out.text_px.x, out.text_px.y, out.text_px.x, out.text_px.y);
    } else {
        out.text_box = layout_text(text.text, em, text.bold, text.ha, text.va, text.rotation,
                                   text.rotation_mode)
                           .bbox_at(out.text_px);
    }
    const auto padded = [&](double pad) {
        return Bbox::from_extents(out.text_box.x0() - pad, out.text_box.y0() - pad,
                                  out.text_box.x1() + pad, out.text_box.y1() + pad);
    };
    if (ann.bbox_props && !text.text.empty()) {
        out.patch = padded(em * ann.bbox_props->pad);
    }
    if (ann.arrowprops) {
        const ArrowProps& props = *ann.arrowprops;
        // Tail anchor on the text box (arrowprops relpos, default center),
        // clipped out of the drawn box, or the 4pt-padded extent when there is
        // none (update_positions).
        const Point begin{out.text_box.x0() + out.text_box.width() * props.relpos.first,
                          out.text_box.y0() + out.text_box.height() * props.relpos.second};
        std::optional<Bbox> patchA = out.patch;
        if (!patchA && !text.text.empty()) {
            patchA = padded(4.0 * ppt / 2.0);
        }
        out.arrow = build_arrow(begin, xy_px, patchA, props.shrinkA * ppt, props.shrinkB * ppt,
                                parse_arrowstyle(props.arrowstyle),
                                props.mutation_scale.value_or(text.fontsize) * ppt,
                                props.linewidth.value_or(ann.patch_defaults.linewidth) * ppt);
    }
    return out;
}

void check_boxstyle(const std::string& boxstyle) {
    if (boxstyle != "round" && boxstyle != "square") {
        throw ValueError("annotate: unsupported boxstyle '" + boxstyle +
                         "' (graphlib supports 'round', 'square')");
    }
}

// BoxStyle.Round/.Square outline of the padded text rect.
Path box_outline(const TextBboxProps& props, const Bbox& rect, double em) {
    check_boxstyle(props.boxstyle);
    const bool round = props.boxstyle == "round";
    return round_box_path(rect, round ? em * props.rounding_size.value_or(props.pad) : 0.0);
}

// Colors are validated and resolved when the artist is created: a cycle
// reference ("C0") must not follow a later change of the style.
void pin_color(std::string& color) {
    if (color.empty()) {
        return; // the rc default
    }
    const Color rgba = to_color(color);
    if (color.front() == 'C') {
        color = "#";
        for (const double channel : {rgba.r, rgba.g, rgba.b, rgba.a}) {
            constexpr std::string_view digits = "0123456789abcdef";
            const auto byte = static_cast<size_t>(std::lround(channel * 255.0));
            color += digits[byte / 16];
            color += digits[byte % 16];
        }
    }
}

} // namespace

Path round_box_path(const Bbox& rect, double radius) {
    const double x0 = rect.x0();
    const double y0 = rect.y0();
    const double x1 = rect.x1();
    const double y1 = rect.y1();
    const double r = radius;
    Path box;
    if (r == 0.0) {
        box.move_to(x0, y0);
        box.line_to(x1, y0);
        box.line_to(x1, y1);
        box.line_to(x0, y1);
        box.close_subpath();
        return box;
    }
    // Quadratic-Bezier corners, exactly BoxStyle.Round's vertex list.
    box.move_to(x0 + r, y0);
    box.line_to(x1 - r, y0);
    box.curve3_to({x1, y0}, {x1, y0 + r});
    box.line_to(x1, y1 - r);
    box.curve3_to({x1, y1}, {x1 - r, y1});
    box.line_to(x0 + r, y1);
    box.curve3_to({x0, y1}, {x0, y1 - r});
    box.line_to(x0, y0 + r);
    box.curve3_to({x0, y0}, {x0 + r, y0});
    box.close_subpath();
    return box;
}

Bbox annotation_window_extent(const Annotation& ann, Size canvas, double ppt) {
    const AnnotationLayout layout = layout_annotation(ann, canvas, ppt);
    if (!layout.shown) {
        return Bbox::null();
    }
    Bbox out = layout.text_box;
    if (layout.arrow) {
        out.update(layout.arrow->tail_begin);
        out.update(layout.arrow->tail_end);
        for (const Point& p : layout.arrow->head) {
            out.update(p);
        }
    }
    return out;
}

} // namespace detail

Annotation::Annotation()
    : patch_defaults{.facecolor = rc().color("patch.facecolor"),
                     .edgecolor = rc().color("patch.edgecolor"),
                     .linewidth = rc().number("patch.linewidth")} {
    zorder = 3.0;
}

void Annotation::draw(Renderer& renderer) {
    const double ppt = renderer.points_to_pixels(1.0);
    const detail::AnnotationLayout layout =
        detail::layout_annotation(*this, renderer.canvas_size(), ppt);
    if (!layout.shown) {
        return;
    }

    // Arrow first, then the text box, then the text (mpl draw order).
    if (layout.arrow) {
        const ArrowProps& props = *arrowprops;
        const detail::ArrowGeometry& geom = *layout.arrow;
        GraphicsContext gc;
        // `alpha` is the text's: the arrow and the box have their own colors.
        gc.color = props.color.empty() ? patch_defaults.edgecolor : to_color(props.color);
        gc.linewidth = props.linewidth.value_or(patch_defaults.linewidth);
        gc.capstyle = CapStyle::round; // FancyArrowPatch defaults
        gc.joinstyle = JoinStyle::round;

        renderer.open_group("annotation-arrow");
        Path tail;
        tail.move_to(geom.tail_begin.x, geom.tail_begin.y);
        tail.line_to(geom.tail_end.x, geom.tail_end.y);
        renderer.draw_path(gc, tail, Affine2D{}, std::nullopt);
        if (!geom.head.empty()) {
            Path head;
            head.move_to(geom.head[0].x, geom.head[0].y);
            head.line_to(geom.head[1].x, geom.head[1].y);
            head.line_to(geom.head[2].x, geom.head[2].y);
            std::optional<Color> face;
            if (geom.head_filled) {
                head.close_subpath();
                face = props.color.empty() ? patch_defaults.facecolor : to_color(props.color);
            }
            renderer.draw_path(gc, head, Affine2D{}, face);
        }
        renderer.close_group();
    }

    if (layout.patch) {
        const TextBboxProps& bp = *bbox_props;
        GraphicsContext box_gc;
        box_gc.color = bp.edgecolor.empty() ? patch_defaults.edgecolor : to_color(bp.edgecolor);
        box_gc.joinstyle = JoinStyle::miter; // Patch default
        box_gc.linewidth = bp.linewidth.value_or(patch_defaults.linewidth);
        Color face = bp.facecolor.empty() ? patch_defaults.facecolor : to_color(bp.facecolor);
        if (bp.alpha != 1.0) { // Patch.set_alpha replaces the alpha of both colors
            box_gc.color = detail::with_alpha(box_gc.color, bp.alpha);
            face = detail::with_alpha(face, bp.alpha);
        }
        renderer.open_group("annotation-bbox");
        renderer.draw_path(box_gc, detail::box_outline(bp, *layout.patch, text.fontsize * ppt),
                           Affine2D{}, face);
        renderer.close_group();
    }

    text.axes = axes;
    text.coords = CoordSys::pixels;
    text.position = layout.text_px;
    text.zorder = zorder;
    text.alpha = alpha;
    text.draw(renderer);
}

Annotation& Axes::annotate(std::string s, Point xy, const AnnotateOpts& opts) {
    const auto parse_coords = [](std::string_view token, bool for_text) {
        if (token == "data") {
            return CoordSys::data;
        }
        if (token == "axes fraction") {
            return CoordSys::axes_fraction;
        }
        if (for_text && token == "offset points") {
            return CoordSys::offset_points;
        }
        throw ValueError("annotate: unsupported coordinate system '" + std::string(token) +
                         "' (graphlib supports 'data', 'axes fraction'" +
                         (for_text ? ", 'offset points'" : "") + ")");
    };

    auto ann = std::make_unique<Annotation>();
    ann->axes = this;
    ann->xy = xy;
    ann->xycoords = parse_coords(opts.xycoords, false);
    const std::string_view tc = opts.textcoords.empty() ? opts.xycoords : opts.textcoords;
    ann->textcoords = parse_coords(tc, true);
    ann->xytext = opts.xytext.value_or(xy);
    ann->arrowprops = opts.arrowprops;
    ann->bbox_props = opts.bbox;
    if (ann->arrowprops) {
        detail::parse_arrowstyle(ann->arrowprops->arrowstyle); // validate at call site
        detail::pin_color(ann->arrowprops->color);
    }
    if (ann->bbox_props) {
        detail::check_boxstyle(ann->bbox_props->boxstyle);
        detail::checked_alpha(ann->bbox_props->alpha);
        detail::pin_color(ann->bbox_props->facecolor);
        detail::pin_color(ann->bbox_props->edgecolor);
    }

    ann->text.text = std::move(s);
    ann->text.fontsize = opts.fontsize.value_or(rc().number("font.size"));
    ann->text.color = opts.color.empty() ? rc().color("text.color") : to_color(opts.color);
    ann->text.ha = opts.ha;
    ann->text.va = opts.va;
    ann->text.axes = this;

    Annotation& ref = *ann;
    children_.push_back(std::move(ann));
    return ref;
}

} // namespace graphlib
