#include "graphlib/axis.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "graphlib/axes.hpp"
#include "graphlib/backend/renderer.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "graphlib/rc.hpp"
#include "text/text_layout.hpp"

namespace graphlib {

namespace {
// Only rc {x,y}tick.direction = 'out' (the default) is supported.
std::string rc_key(Axis::Kind kind, const char* suffix) {
    return std::string(kind == Axis::Kind::x ? "xtick." : "ytick.") + suffix;
}

double view_coord(const Axes& axes, Axis::Kind kind, double loc) {
    const Point p =
        axes.scale_point({kind == Axis::Kind::x ? loc : 1.0, kind == Axis::Kind::x ? 1.0 : loc});
    return kind == Axis::Kind::x ? p.x : p.y;
}

// Port of transforms._interval_contains_close, applied in scaled space like
// Axis._update_ticks: a relative slop on the data values would let a log axis
// draw ticks well outside its lower limit.
class ViewInterval {
public:
    ViewInterval(const Axes& axes, Axis::Kind kind) : axes_(axes), kind_(kind) {
        const auto [v0, v1] = kind == Axis::Kind::x ? axes.get_xlim() : axes.get_ylim();
        const double a = view_coord(axes, kind, v0);
        const double b = view_coord(axes, kind, v1);
        const double slop = std::abs(b - a) * 1e-10;
        lo_ = std::min(a, b) - slop;
        hi_ = std::max(a, b) + slop;
        span_ = std::abs(b - a);
    }
    [[nodiscard]] bool contains(double loc) const {
        const double t = view_coord(axes_, kind_, loc);
        return t >= lo_ && t <= hi_;
    }
    /// Axis.remove_overlapping_locs: closer than 1e-5 of the view, in scaled space.
    [[nodiscard]] bool overlaps(double loc, const std::vector<double>& majors) const {
        const double t = view_coord(axes_, kind_, loc);
        return std::any_of(majors.begin(), majors.end(), [&](double major) {
            return std::abs(t - view_coord(axes_, kind_, major)) <= span_ * 1e-5;
        });
    }

private:
    const Axes& axes_;
    Axis::Kind kind_;
    double lo_ = 0.0;
    double hi_ = 0.0;
    double span_ = 0.0;
};

struct TickLabelPlacement {
    Point pos;
    HAlign ha = HAlign::center;
    VAlign va = VAlign::top;

    // A log axis whose view reaches zero has no usable transform; NaN glyph
    // outlines would send the raster backend into unbounded curve subdivision.
    [[nodiscard]] bool drawable() const { return std::isfinite(pos.x) && std::isfinite(pos.y); }
};

// Tick labels sit one tick length plus the tick pad outside the axes box
// (XTick/YTick.get_*_transform); y labels center on their baseline block.
TickLabelPlacement place_tick_label(const Axes& axes, Axis::Kind kind, double loc, const Bbox& box,
                                    const Affine2D& trans_data, double offset, bool far_side) {
    if (kind == Axis::Kind::x) {
        const double px = trans_data.apply(axes.scale_point({loc, 1.0})).x;
        return far_side
                   ? TickLabelPlacement{{px, box.y1() + offset}, HAlign::center, VAlign::bottom}
                   : TickLabelPlacement{{px, box.y0() - offset}, HAlign::center, VAlign::top};
    }
    const double py = trans_data.apply(axes.scale_point({1.0, loc})).y;
    return far_side
               ? TickLabelPlacement{{box.x1() + offset, py}, HAlign::left, VAlign::center_baseline}
               : TickLabelPlacement{
                     {box.x0() - offset, py}, HAlign::right, VAlign::center_baseline};
}
} // namespace

Axis::Axis(Kind kind) : kind_(kind), ticker_(std::make_shared<Ticker>()) {
    ticker_->locator = std::make_unique<MaxNLocator>();
    ticker_->formatter = std::make_unique<ScalarFormatter>();
    const auto num = [&](const char* suffix) { return rc().number(rc_key(kind, suffix)); };
    style_ = {.major_size = num("major.size"),
              .major_width = num("major.width"),
              .major_pad = num("major.pad"),
              .minor_size = num("minor.size"),
              .minor_width = num("minor.width"),
              .minor_pad = num("minor.pad"),
              .labelsize = rc().fontsize(rc_key(kind, "labelsize")),
              .color = rc().color(rc_key(kind, "color"))};
}

void Axis::set_major_locator(std::unique_ptr<Locator> loc) {
    // AutoMinorLocator refers to the major locator this call destroys.
    if (auto* auto_minor = dynamic_cast<AutoMinorLocator*>(ticker_->minor_locator.get())) {
        auto_minor->set_major(loc.get());
    }
    ticker_->locator = std::move(loc);
    ticker_->owner = axes_;
    ticker_->default_locator = false;
}

std::vector<double> Axis::run_locator(Locator& locator, const Axes& axes) const {
    const auto [v0, v1] = kind_ == Kind::x ? axes.get_xlim() : axes.get_ylim();
    // Tick density depends on physical length only (points), never on dpi; an
    // aspect-constrained box counts at its shrunken size. Every axes of a share
    // group uses the owner's, so that they all show the same ticks.
    const Axes& owner = ticker_->owner != nullptr ? *ticker_->owner : axes;
    const TickStyle& style = (kind_ == Kind::x ? owner.xaxis() : owner.yaxis()).style_;
    const auto figsize = owner.figure().figsize;
    const Bbox box = owner.bbox_pixels({figsize[0] * 72.0, figsize[1] * 72.0});
    const double length_pt = kind_ == Kind::x ? box.width() : box.height();
    locator.set_tick_space(tick_space(kind_, length_pt, style.labelsize));
    if (auto* log_loc = dynamic_cast<LogLocator*>(&locator)) {
        log_loc->set_minpos(kind_ == Kind::x ? axes.minpos_x() : axes.minpos_y());
    }
    return locator.tick_values(v0, v1);
}

std::vector<double> Axis::compute_minor_ticks(const Axes& axes) const {
    if (ticker_->minor_locator == nullptr) {
        return {};
    }
    // The major locator runs first: AutoMinorLocator reads its tick space.
    const std::vector<double> majors = run_locator(*ticker_->locator, axes);
    std::vector<double> out;
    const ViewInterval view(axes, kind_);
    for (const double loc : run_locator(*ticker_->minor_locator, axes)) {
        if (view.contains(loc) && !view.overlaps(loc, majors)) {
            out.push_back(loc);
        }
    }
    return out;
}

// LogScale pairs its minor locator with a LogFormatterSciNotation; linear axes
// keep mpl's default NullFormatter.
std::vector<std::string> Axis::minor_tick_labels(const Axes& axes,
                                                 const std::vector<double>& locs) const {
    if ((kind_ == Kind::x ? axes.xscale() : axes.yscale()) != Axes::Scale::log) {
        return std::vector<std::string>(locs.size());
    }
    const auto [v0, v1] = kind_ == Kind::x ? axes.get_xlim() : axes.get_ylim();
    return LogFormatter{}.format_ticks(locs, v0, v1);
}

void Axis::draw_minor_ticks(Renderer& renderer, const Axes& axes, const std::vector<double>& locs,
                            bool far_side, bool with_labels) const {
    if (locs.empty()) {
        return;
    }
    const Size canvas = renderer.canvas_size();
    const Bbox bbox = axes.bbox_pixels(canvas);
    const Affine2D tf = axes.trans_data(canvas);
    const double size_px = renderer.points_to_pixels(style_.minor_size);
    const double offset = size_px + renderer.points_to_pixels(style_.minor_pad);
    const double sign = far_side ? 1.0 : -1.0;

    GraphicsContext gc;
    gc.color = style_.color;
    gc.linewidth = style_.minor_width;
    gc.capstyle = CapStyle::butt;

    GraphicsContext label_gc;
    label_gc.color = gc.color; // rc tick labelcolor follows tick color ('inherit')
    const FontProperties font{style_.labelsize, false, false};
    const std::vector<std::string> labels =
        with_labels ? minor_tick_labels(axes, locs) : std::vector<std::string>(locs.size());

    renderer.open_group(kind_ == Kind::x ? "xtick_minor" : "ytick_minor");
    for (size_t i = 0; i < locs.size(); ++i) {
        const TickLabelPlacement at =
            place_tick_label(axes, kind_, locs[i], bbox, tf, offset, far_side);
        if (!at.drawable()) {
            continue;
        }
        Path mark;
        if (kind_ == Kind::x) {
            const double edge = far_side ? bbox.y1() : bbox.y0();
            mark.move_to(at.pos.x, edge);
            mark.line_to(at.pos.x, edge + sign * size_px);
        } else {
            const double edge = far_side ? bbox.x1() : bbox.x0();
            mark.move_to(edge, at.pos.y);
            mark.line_to(edge + sign * size_px, at.pos.y);
        }
        renderer.draw_path(gc, mark, Affine2D::identity());
        if (!labels[i].empty()) {
            renderer.draw_text(label_gc, at.pos, labels[i], font, 0.0, at.ha, at.va);
        }
    }
    renderer.close_group();
}

int Axis::tick_space(Kind kind, double length_pt, double label_fontsize_pt) {
    const double size = kind == Kind::x ? label_fontsize_pt * 3 : label_fontsize_pt * 2;
    if (size <= 0) {
        return std::numeric_limits<int>::max();
    }
    return static_cast<int>(std::floor(length_pt / size));
}

void Axis::set_label_position(std::string_view position) {
    const bool is_x = kind_ == Kind::x;
    const std::string_view near_side = is_x ? "bottom" : "left";
    const std::string_view far_side = is_x ? "top" : "right";
    if (position != near_side && position != far_side) {
        throw ValueError("set_label_position: '" + std::string(position) + "' is not '" +
                         std::string(near_side) + "' or '" + std::string(far_side) + "'");
    }
    label_far_side_ = position == far_side;
}

Axis::TickData Axis::compute_ticks(const Axes& axes) const {
    const auto [v0, v1] = kind_ == Kind::x ? axes.get_xlim() : axes.get_ylim();
    const std::vector<double> locs = run_locator(*ticker_->locator, axes);
    const std::vector<std::string> labels = ticker_->formatter->format_ticks(locs, v0, v1);

    TickData out;
    out.offset_text = ticker_->formatter->offset_text(locs, v0, v1);
    const ViewInterval view(axes, kind_);
    for (size_t i = 0; i < locs.size(); ++i) {
        if (view.contains(locs[i])) {
            out.locs.push_back(locs[i]);
            out.labels.push_back(labels[i]);
        }
    }
    return out;
}

Bbox Axis::ticklabel_bbox(const Axes& axes, const TickData& ticks, Size canvas, double ppt,
                          bool far_side) const {
    const Bbox box = axes.bbox_pixels(canvas);
    const Affine2D tf = axes.trans_data(canvas);
    const double em = style_.labelsize * ppt;
    Bbox out = Bbox::null();
    const auto add = [&](double loc, const std::string& label, double offset) {
        if (label.empty()) {
            return;
        }
        const TickLabelPlacement at = place_tick_label(axes, kind_, loc, box, tf, offset, far_side);
        out.update(detail::layout_text(label, em, false, at.ha, at.va).bbox_at(at.pos));
    };
    for (size_t i = 0; i < ticks.locs.size(); ++i) {
        add(ticks.locs[i], ticks.labels[i], (style_.major_size + style_.major_pad) * ppt);
    }
    const std::vector<double> minor = compute_minor_ticks(axes);
    const std::vector<std::string> minor_labels = minor_tick_labels(axes, minor);
    for (size_t i = 0; i < minor.size(); ++i) {
        add(minor[i], minor_labels[i], (style_.minor_size + style_.minor_pad) * ppt);
    }
    return out;
}

void Axis::draw_ticks(Renderer& renderer, const Axes& axes, const TickData& ticks, bool far_side,
                      bool with_labels) const {
    const Size canvas = renderer.canvas_size();
    const Bbox bbox = axes.bbox_pixels(canvas);
    const Affine2D tf = axes.trans_data(canvas);
    const double ppt = renderer.points_to_pixels(1.0);
    const double size_px = style_.major_size * ppt;
    const double offset = size_px + style_.major_pad * ppt;
    const double sign = far_side ? 1.0 : -1.0;

    GraphicsContext gc;
    gc.color = style_.color;
    gc.linewidth = style_.major_width;
    gc.capstyle = CapStyle::butt;

    GraphicsContext label_gc;
    label_gc.color = gc.color; // rc tick labelcolor follows tick color ('inherit')
    const FontProperties font{style_.labelsize, false, false};

    renderer.open_group(kind_ == Kind::x ? "xtick" : "ytick");
    for (size_t i = 0; i < ticks.locs.size(); ++i) {
        const TickLabelPlacement at =
            place_tick_label(axes, kind_, ticks.locs[i], bbox, tf, offset, far_side);
        if (!at.drawable()) {
            continue;
        }
        Path mark;
        if (kind_ == Kind::x) {
            const double edge = far_side ? bbox.y1() : bbox.y0();
            mark.move_to(at.pos.x, edge);
            mark.line_to(at.pos.x, edge + sign * size_px);
        } else {
            const double edge = far_side ? bbox.x1() : bbox.x0();
            mark.move_to(edge, at.pos.y);
            mark.line_to(edge + sign * size_px, at.pos.y);
        }
        renderer.draw_path(gc, mark, Affine2D::identity());
        if (with_labels && !ticks.labels[i].empty()) {
            renderer.draw_text(label_gc, at.pos, ticks.labels[i], font, 0.0, at.ha, at.va);
        }
    }
    renderer.close_group();
}

} // namespace graphlib
