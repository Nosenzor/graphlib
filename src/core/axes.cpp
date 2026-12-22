#include "graphlib/axes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <string>

#include "core/annotate.hpp"
#include "core/axes_layout.hpp"
#include "core/color_mapping.hpp"
#include "core/tick_labels.hpp"
#include "core/warn.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "graphlib/rc.hpp"

namespace graphlib {

using detail::checked_alpha;
using detail::with_alpha;

Axes::Axes(Figure& figure, Bbox position_fraction) : position(position_fraction), figure_(&figure) {
    for (Axis* axis : {&xaxis_, &yaxis_}) {
        axis->axes_ = this;
        axis->ticker_->owner = this;
    }
    init_from_rc();
}

void Axes::clear() {
    children_.clear();
    legend_.reset();
    errorbars_.clear();
    data_x_ = {};
    data_y_ = {};
    sticky_x_.clear();
    sticky_y_.clear();
    cycle_index_ = 0;
    patch_cycle_index_ = 0;
    axis_off_ = false;
    title_ = Text{};
    xlabel_ = Text{};
    ylabel_ = Text{};
    init_from_rc();
    settle_view();
    if (shared_axes(Axis::Kind::x).size() == 1) {
        xaxis_.ticker_->categories = std::make_shared<std::vector<std::string>>();
        set_scale(Axis::Kind::x, Scale::linear);
        set_view(Axis::Kind::x, 0.0, 1.0);
        autoscale_x_ = true;
    }
    if (shared_axes(Axis::Kind::y).size() == 1) {
        set_scale(Axis::Kind::y, Scale::linear);
        set_view(Axis::Kind::y, 0.0, 1.0);
        autoscale_y_ = true;
    }
}

// rc is read at creation time, like matplotlib artists.
void Axes::init_from_rc() {
    title_.fontsize = rc().fontsize("axes.titlesize");
    title_.color = rc().color("text.color");
    title_.ha = HAlign::center;
    title_.va = VAlign::baseline;
    for (Text* label : {&xlabel_, &ylabel_}) {
        label->fontsize = rc().fontsize("axes.labelsize");
        label->color = rc().color("axes.labelcolor");
        label->ha = HAlign::center;
    }
    xlabel_.va = VAlign::top;
    ylabel_.va = VAlign::bottom;
    ylabel_.rotation = 90.0;
    ylabel_.rotation_mode = RotationMode::anchor; // YAxis label default
    grid_on_ = rc().flag("axes.grid");
    margin_x_ = rc().number("axes.xmargin");
    margin_y_ = rc().number("axes.ymargin");
    cycle_ = rc().color_cycle();
    style_ = {.facecolor = rc().color("axes.facecolor"),
              .edgecolor = rc().color("axes.edgecolor"),
              .linewidth = rc().number("axes.linewidth"),
              .grid_color = rc().color("grid.color"),
              .grid_linewidth = rc().number("grid.linewidth"),
              .titlepad = rc().number("axes.titlepad"),
              .labelpad = rc().number("axes.labelpad")};
    style_.grid_color.a *= rc().number("grid.alpha");
    const RcValue& below = rc().at("axes.axisbelow"); // false | true | "line"
    axisbelow_zorder_ = 1.5;                          // 'line'
    if (const bool* flag = std::get_if<bool>(&below)) {
        axisbelow_zorder_ = *flag ? 0.5 : 2.5;
    } else if (std::get<std::string>(below) != "line") {
        throw ValueError("rcParams: axes.axisbelow must be a bool or 'line'");
    }
}

void Axes::set_title(std::string t) {
    title_.text = std::move(t);
    title_.fontsize = rc().fontsize("axes.titlesize");
    style_.titlepad = rc().number("axes.titlepad");
    // The color stays the one captured at creation (rc axes.titlecolor = 'auto').
}

std::unique_ptr<Line2D> Axes::make_line(std::span<const double> x, std::span<const double> y,
                                        std::string_view fmt, const LineOpts& opts) {
    if (x.size() != y.size()) {
        throw ValueError("plot: x and y must have same first dimension, but have shapes (" +
                         std::to_string(x.size()) + ",) and (" + std::to_string(y.size()) + ",)");
    }
    const detail::ParsedFormat parsed = detail::parse_plot_format(fmt);

    // Defaulting rules from _process_plot_format: a fmt with neither linestyle
    // nor marker gets the rc linestyle; one with only a marker gets no line.
    std::string ls_token;
    if (!opts.linestyle.empty()) {
        ls_token = std::string(opts.linestyle); // explicit kwargs win over fmt (mpl)
    } else if (parsed.linestyle) {
        ls_token = *parsed.linestyle;
    } else {
        ls_token = parsed.marker ? "None" : "-"; // rc lines.linestyle
    }
    std::string marker_token;
    if (!opts.marker.empty()) {
        marker_token = std::string(opts.marker);
    } else if (parsed.marker) {
        marker_token = *parsed.marker;
    }

    std::string color_token;
    if (!opts.color.empty()) {
        color_token = std::string(opts.color);
    } else if (parsed.color) {
        color_token = *parsed.color;
    }
    const Color col = color_token.empty() ? next_cycle_color() : to_color(color_token);

    auto line = std::make_unique<Line2D>();
    line->axes = this;
    line->xdata.assign(x.begin(), x.end());
    line->ydata.assign(y.begin(), y.end());
    line->color = col;
    line->linewidth = opts.linewidth.value_or(rc().number("lines.linewidth"));
    line->linestyle = LineStyle::parse(ls_token);
    if (!marker_token.empty() && marker_token != "None" && marker_token != "none" &&
        marker_token != " ") {
        line->marker = &get_marker(marker_token);
    }
    line->markersize = opts.markersize.value_or(rc().number("lines.markersize"));
    line->markerfacecolor = opts.markerfacecolor.empty() ? col : to_color(opts.markerfacecolor);
    line->markeredgecolor = opts.markeredgecolor.empty() ? col : to_color(opts.markeredgecolor);
    line->markeredgewidth = opts.markeredgewidth.value_or(rc().number("lines.markeredgewidth"));
    line->alpha = checked_alpha(opts.alpha);
    line->zorder = opts.zorder.value_or(2.0);
    line->label = std::string(opts.label);
    return line;
}

// Updates the data limits only; the caller decides what to autoscale.
Line2D& Axes::add_line(std::unique_ptr<Line2D> line) {
    for (size_t i = 0; i < line->xdata.size(); ++i) {
        update_datalim({{Point{line->xdata[i], line->ydata[i]}}}, !line->x_axes_fraction,
                       !line->y_axes_fraction);
    }
    Line2D& ref = *line;
    children_.push_back(std::move(line));
    return ref;
}

Line2D& Axes::plot(std::span<const double> x, std::span<const double> y, std::string_view fmt,
                   const LineOpts& opts) {
    Line2D& line = add_line(make_line(x, y, fmt, opts));
    autoscale_view();
    return line;
}

Line2D& Axes::plot(std::span<const double> y, std::string_view fmt, const LineOpts& opts) {
    std::vector<double> x(y.size());
    for (size_t i = 0; i < x.size(); ++i) {
        x[i] = static_cast<double>(i);
    }
    return plot(x, y, fmt, opts);
}

Text& Axes::text(double x, double y, std::string s, const TextOpts& opts) {
    auto t = std::make_unique<Text>();
    t->axes = this;
    t->coords = CoordSys::data;
    t->position = {x, y};
    t->text = std::move(s);
    t->fontsize = opts.fontsize.value_or(rc().number("font.size"));
    t->color = opts.color.empty() ? rc().color("text.color") : to_color(opts.color);
    t->ha = opts.ha;
    t->va = opts.va;
    t->rotation = opts.rotation;
    if (opts.rotation_mode == "anchor") {
        t->rotation_mode = RotationMode::anchor;
    } else if (opts.rotation_mode != "default") {
        throw ValueError("text: rotation_mode must be 'default' or 'anchor', got '" +
                         std::string(opts.rotation_mode) + "'");
    }
    Text& ref = *t;
    children_.push_back(std::move(t));
    return ref;
}

PathCollection& Axes::scatter(std::span<const double> x, std::span<const double> y,
                              const ScatterOpts& opts) {
    if (x.size() != y.size()) {
        throw ValueError("scatter: x and y must be the same size");
    }
    if (!opts.s.empty() && opts.s.size() != 1 && opts.s.size() != x.size()) {
        throw ValueError("scatter: s must be a scalar or the same size as x");
    }
    auto pc = std::make_unique<PathCollection>();
    pc->axes = this;
    pc->xdata.assign(x.begin(), x.end());
    pc->ydata.assign(y.begin(), y.end());
    if (opts.s.empty()) {
        const double size = rc().number("lines.markersize");
        pc->sizes = {size * size};
    } else {
        pc->sizes.assign(opts.s.begin(), opts.s.end());
    }
    if (!opts.c_array.empty()) { // mpl's c= value array through cmap/norm
        if (opts.c_array.size() != x.size()) {
            throw ValueError("scatter: c must be the same size as x");
        }
        const Colormap& cmap =
            get_cmap(opts.cmap.empty() ? std::string_view(rc().str("image.cmap")) : opts.cmap);
        const Normalize norm = detail::autoscaled_norm(opts.c_array, opts.vmin, opts.vmax);
        pc->facecolors.reserve(opts.c_array.size());
        for (const double v : opts.c_array) {
            pc->facecolors.push_back(detail::map_value(cmap, norm, v));
        }
        pc->facecolor = pc->facecolors.front(); // legend swatch color
    } else {
        pc->facecolor = opts.c.empty() ? next_patch_color() : to_color(opts.c);
    }
    pc->marker = &get_marker(opts.marker.empty() ? std::string_view(rc().str("scatter.marker"))
                                                 : opts.marker);
    const std::string_view edge_spec = opts.edgecolors.empty()
                                           ? std::string_view(rc().str("scatter.edgecolors"))
                                           : opts.edgecolors;
    // Unfilled markers are all edge: they always take the face color.
    pc->edge_follows_face = edge_spec == "face" || !pc->marker->filled;
    pc->edgecolor = pc->edge_follows_face ? pc->facecolor : to_color(edge_spec);
    pc->linewidth = opts.linewidths.value_or(
        rc().number(pc->marker->filled ? "patch.linewidth" : "lines.linewidth"));
    pc->alpha = checked_alpha(opts.alpha);
    pc->zorder = opts.zorder.value_or(1.0);
    pc->label = std::string(opts.label);

    for (size_t i = 0; i < pc->xdata.size(); ++i) {
        update_datalim({{Point{pc->xdata[i], pc->ydata[i]}}});
    }
    autoscale_view();

    PathCollection& ref = *pc;
    children_.push_back(std::move(pc));
    return ref;
}

Legend& Axes::legend(const LegendOpts& opts) {
    auto lg = std::make_unique<Legend>();
    lg->axes = this;
    lg->loc =
        Legend::parse_loc(opts.loc.empty() ? std::string_view(rc().str("legend.loc")) : opts.loc);
    lg->fontsize = opts.fontsize.value_or(rc().fontsize("legend.fontsize"));
    lg->frameon = opts.frameon.value_or(rc().flag("legend.frameon"));
    lg->framealpha = checked_alpha(opts.framealpha).value_or(rc().number("legend.framealpha"));
    lg->borderpad_ = rc().number("legend.borderpad");
    lg->borderaxespad_ = rc().number("legend.borderaxespad");
    lg->frame_linewidth_ = rc().number("patch.linewidth");
    lg->facecolor_ = rc().color("axes.facecolor"); // rc legend.facecolor = 'inherit'
    lg->edgecolor_ = rc().color("legend.edgecolor");
    lg->labelcolor_ = rc().color("text.color"); // rc legend.labelcolor = 'None'

    // Artists first, then the bar and error bar containers (_get_legend_handles).
    for (const bool containers : {false, true}) {
        for (const auto& child : children_) {
            if (child->labels_container_ != containers || child->label.empty() ||
                child->label.front() == '_') { // mpl: a leading underscore hides the artist
                continue;
            }
            if (auto entry = legend_entry(*child)) {
                lg->entries.push_back(std::move(*entry));
            }
        }
    }
    if (lg->entries.empty()) {
        detail::warn(
            "No artists with labels found to put in legend.  Note that artists whose label "
            "start with an underscore are ignored when legend() is called with no "
            "argument.");
    }
    legend_ = std::move(lg);
    return *legend_;
}

// The handle standing for `artist`; none for artists legends do not list.
std::optional<Legend::Entry> Axes::legend_entry(const Artist& artist) const {
    Legend::Entry e;
    e.label = artist.label;
    e.linestyle = LineStyle{LineStyle::Kind::none};
    if (const auto* line = dynamic_cast<const Line2D*>(&artist)) {
        const auto errorbar =
            std::find_if(errorbars_.begin(), errorbars_.end(), [line](const ErrorbarContainer& c) {
                return c.line == line || c.bars == line;
            });
        if (errorbar != errorbars_.end() && errorbar->bars != nullptr) {
            const Line2D& bars = *errorbar->bars;
            Legend::Entry::ErrorBars eb{.x = errorbar->has_xerr,
                                        .y = errorbar->has_yerr,
                                        .color = with_alpha(bars.color, bars.alpha),
                                        .linewidth = bars.linewidth};
            if (errorbar->caps != nullptr) {
                eb.capsize = errorbar->caps->markersize;
                eb.capwidth = errorbar->caps->markeredgewidth;
            }
            e.errorbars = eb;
            if (errorbar->line == nullptr) {
                return e;
            }
        }
        e.color = with_alpha(line->color, line->alpha);
        e.linestyle = line->linestyle;
        e.linewidth = line->linewidth;
        e.butt_line = line->line_collection;
        e.marker = line->marker;
        e.markerfacecolor = with_alpha(line->markerfacecolor, line->alpha);
        e.markeredgecolor = with_alpha(line->markeredgecolor, line->alpha);
        e.markersize = line->markersize;
        e.markeredgewidth = line->markeredgewidth;
    } else if (const auto* pc = dynamic_cast<const PathCollection*>(&artist)) {
        e.marker = pc->marker;
        e.markerfacecolor = with_alpha(pc->facecolor, pc->alpha);
        e.markeredgecolor =
            with_alpha(pc->edge_follows_face ? pc->facecolor : pc->edgecolor, pc->alpha);
        // HandlerRegularPolyCollection.get_sizes for scatterpoints=1: the mean
        // of the extreme areas.
        const auto [smin, smax] = std::minmax_element(pc->sizes.begin(), pc->sizes.end());
        e.markersize = std::sqrt(0.5 * (*smin + *smax));
        e.marker_y = 3.0 / 8.0;
        e.markeredgewidth = pc->linewidth;
    } else if (const auto* patch = dynamic_cast<const Patch*>(&artist)) {
        e.patch_swatch = true;
        e.patch_facecolor = with_alpha(patch->facecolor, patch->alpha);
        e.patch_edgecolor = with_alpha(patch->edgecolor, patch->alpha);
        e.patch_linewidth = patch->linewidth;
    } else {
        return std::nullopt; // texts, images, contours
    }
    return e;
}

// Port of Legend._auto_legend_data.
Axes::LegendObstacles Axes::legend_obstacles(Size canvas, double ppt) const {
    LegendObstacles out;
    const auto to_px = [&](const Path& path, bool x_fraction, bool y_fraction) {
        const Affine2D tf = blended_transform(x_fraction, y_fraction, canvas);
        const Path scaled = scale_path(path, x_fraction, y_fraction);
        std::vector<Point> pts(scaled.vertices().begin(), scaled.vertices().end());
        for (Point& p : pts) {
            p = tf.apply(p);
        }
        return pts;
    };
    for (const auto& child : children_) {
        if (const auto* line = dynamic_cast<const Line2D*>(child.get())) {
            if (line->line_collection) { // mpl LineCollections are not avoided
                continue;
            }
            out.lines.push_back(to_px(Path::line(line->xdata, line->ydata), line->x_axes_fraction,
                                      line->y_axes_fraction));
        } else if (const auto* patch = dynamic_cast<const Patch*>(child.get())) {
            std::vector<Point> pts =
                to_px(patch->get_path(), patch->x_axes_fraction, patch->y_axes_fraction);
            if (dynamic_cast<const Rectangle*>(patch) != nullptr) {
                Bbox box = Bbox::null();
                for (const Point& p : pts) {
                    box.update(p);
                }
                out.bboxes.push_back(box);
            } else {
                out.lines.push_back(std::move(pts));
            }
        } else if (const auto* pc = dynamic_cast<const PathCollection*>(child.get())) {
            const std::vector<Point> pts = to_px(Path::line(pc->xdata, pc->ydata), false, false);
            out.offsets.insert(out.offsets.end(), pts.begin(), pts.end());
        } else if (const auto* text = dynamic_cast<const Text*>(child.get())) {
            out.bboxes.push_back(detail::text_window_extent(*text, canvas, ppt));
        } else if (const auto* ann = dynamic_cast<const Annotation*>(child.get())) {
            out.bboxes.push_back(detail::annotation_window_extent(*ann, canvas, ppt));
        }
    }
    return out;
}

void Axes::add_patch_artist(std::unique_ptr<Patch> patch) {
    patch->axes = this;
    const Path path = patch->get_path();
    const bool curved = std::any_of(path.codes().begin(), path.codes().end(), [](PathCode c) {
        return c == PathCode::curve3 || c == PathCode::curve4;
    });
    if (curved) { // vertices include control points, which lie off the outline
        const Bbox box = patch->data_extents();
        update_datalim({{Point{box.x0(), box.y0()}, Point{box.x1(), box.y1()}}},
                       !patch->x_axes_fraction, !patch->y_axes_fraction);
    } else {
        update_datalim(path.vertices(), !patch->x_axes_fraction, !patch->y_axes_fraction);
    }
    sticky_x_.insert(sticky_x_.end(), patch->sticky_x.begin(), patch->sticky_x.end());
    sticky_y_.insert(sticky_y_.end(), patch->sticky_y.begin(), patch->sticky_y.end());
    children_.push_back(std::move(patch));
}

Rectangle& Axes::add_patch(std::unique_ptr<Rectangle> patch) {
    Rectangle& ref = *patch;
    add_patch_artist(std::move(patch));
    autoscale_view();
    return ref;
}
Polygon& Axes::add_patch(std::unique_ptr<Polygon> patch) {
    Polygon& ref = *patch;
    add_patch_artist(std::move(patch));
    autoscale_view();
    return ref;
}
Wedge& Axes::add_patch(std::unique_ptr<Wedge> patch) {
    Wedge& ref = *patch;
    add_patch_artist(std::move(patch));
    autoscale_view();
    return ref;
}

// One bar/barh call: the first rectangle carries the container's label.
std::vector<Rectangle*> Axes::add_bars(std::vector<std::unique_ptr<Rectangle>> bars,
                                       std::string_view label) {
    std::vector<Rectangle*> out;
    out.reserve(bars.size());
    for (auto& r : bars) {
        if (out.empty()) {
            r->label = std::string(label);
            r->labels_container_ = true;
        }
        out.push_back(r.get());
        add_patch_artist(std::move(r));
    }
    autoscale_view();
    return out;
}

std::vector<Rectangle*> Axes::bar(std::span<const double> x, std::span<const double> height,
                                  const BarOpts& opts) {
    if (x.size() != height.size()) {
        throw ValueError("bar: x and height must be the same size");
    }
    const double width = opts.width.value_or(0.8); // mpl default
    const Color face = opts.color.empty() ? next_patch_color() : to_color(opts.color);
    // mpl bar edge default: fully transparent (oracle-checked)
    const Color edge = opts.edgecolor.empty() ? Color::none() : to_color(opts.edgecolor);

    std::vector<std::unique_ptr<Rectangle>> bars;
    bars.reserve(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        auto r = std::make_unique<Rectangle>(x[i] - width / 2.0, opts.bottom, width,
                                             height[i]); // align='center'
        r->facecolor = face;
        r->edgecolor = edge;
        r->linewidth = opts.linewidth.value_or(rc().number("patch.linewidth"));
        r->alpha = checked_alpha(opts.alpha);
        r->sticky_y = {opts.bottom}; // margins must not cross the baseline
        bars.push_back(std::move(r));
    }
    return add_bars(std::move(bars), opts.label);
}

std::vector<Rectangle*> Axes::bar(const std::vector<std::string>& labels,
                                  std::span<const double> height, const BarOpts& opts) {
    if (labels.size() != height.size()) {
        throw ValueError("bar: labels and height must be the same size");
    }
    // StrCategoryConverter: positions number the labels in first-seen order,
    // over all the axes that share x.
    Axis::Ticker& ticker = *xaxis_.ticker_;
    std::vector<std::string>& categories = *ticker.categories;
    const bool first_use = categories.empty();
    std::vector<double> positions;
    positions.reserve(labels.size());
    for (const std::string& label : labels) {
        auto it = std::find(categories.begin(), categories.end(), label);
        if (it == categories.end()) {
            it = categories.insert(categories.end(), label);
        }
        positions.push_back(static_cast<double>(it - categories.begin()));
    }
    // Axis._update_axisinfo: ticks chosen by the user stay.
    if (first_use && ticker.default_locator) {
        xaxis_.set_major_locator(std::make_unique<detail::CategoryLocator>(ticker.categories));
    }
    if (first_use && ticker.default_formatter) {
        xaxis_.set_major_formatter(std::make_unique<detail::CategoryFormatter>(ticker.categories));
    }
    return bar(positions, height, opts);
}

std::vector<Rectangle*> Axes::barh(std::span<const double> y, std::span<const double> width,
                                   const BarOpts& opts) {
    if (y.size() != width.size()) {
        throw ValueError("barh: y and width must be the same size");
    }
    const double bar_height = opts.width.value_or(0.8);
    const Color face = opts.color.empty() ? next_patch_color() : to_color(opts.color);
    const Color edge = opts.edgecolor.empty() ? Color::none() : to_color(opts.edgecolor);

    std::vector<std::unique_ptr<Rectangle>> bars;
    bars.reserve(y.size());
    for (size_t i = 0; i < y.size(); ++i) {
        auto r =
            std::make_unique<Rectangle>(opts.bottom, y[i] - bar_height / 2.0, width[i], bar_height);
        r->facecolor = face;
        r->edgecolor = edge;
        r->linewidth = opts.linewidth.value_or(rc().number("patch.linewidth"));
        r->alpha = checked_alpha(opts.alpha);
        r->sticky_x = {opts.bottom};
        bars.push_back(std::move(r));
    }
    return add_bars(std::move(bars), opts.label);
}

HistResult Axes::hist(std::span<const double> data, const HistOpts& opts) {
    // np.histogram semantics: `bins` equal-width bins over [min, max];
    // right-open intervals except the last, which is closed.
    std::vector<double> edges;
    if (!opts.edges.empty()) {
        edges.assign(opts.edges.begin(), opts.edges.end());
        if (edges.size() < 2) {
            throw ValueError("hist: need at least two bin edges");
        }
        if (std::adjacent_find(edges.begin(), edges.end(),
                               [](double a, double b) { return !(a <= b); }) != edges.end()) {
            throw ValueError("`bins` must increase monotonically, when an array");
        }
    } else {
        const int bins = opts.bins.value_or(static_cast<int>(rc().number("hist.bins")));
        if (bins < 1) {
            throw ValueError("hist: bins must be positive");
        }
        double lo = std::numeric_limits<double>::infinity();
        double hi = -std::numeric_limits<double>::infinity();
        for (const double v : data) { // comparisons skip NaN
            lo = v < lo ? v : lo;
            hi = v > hi ? v : hi;
        }
        if (data.empty()) {
            lo = 0.0;
            hi = 1.0;
        } else if (!std::isfinite(lo) || !std::isfinite(hi)) {
            throw ValueError("hist: supplied range of the data is not finite");
        }
        if (lo == hi) { // np.histogram expands a degenerate range by 0.5 each side
            lo -= 0.5;
            hi += 0.5;
        }
        edges.resize(static_cast<size_t>(bins) + 1);
        const double step = (hi - lo) / bins; // np.linspace, bit for bit
        for (size_t i = 0; i < edges.size(); ++i) {
            edges[i] = static_cast<double>(i) * step + lo;
        }
        edges.back() = hi; // exact, no accumulation error
    }
    std::vector<double> counts(edges.size() - 1, 0.0);
    for (const double v : data) {
        if (std::isnan(v) || v < edges.front() || v > edges.back()) {
            continue;
        }
        const auto it = std::upper_bound(edges.begin(), edges.end(), v);
        const size_t idx = std::min(
            counts.size() - 1,
            static_cast<size_t>(std::max<std::ptrdiff_t>(0, std::distance(edges.begin(), it) - 1)));
        counts[idx] += 1.0;
    }

    const Color face = opts.color.empty() ? next_cycle_color() : to_color(opts.color);
    std::vector<std::unique_ptr<Rectangle>> bars;
    bars.reserve(counts.size());
    for (size_t i = 0; i < counts.size(); ++i) {
        auto r = std::make_unique<Rectangle>(edges[i], 0.0, edges[i + 1] - edges[i], counts[i]);
        r->facecolor = face;
        r->edgecolor = Color::none();
        r->alpha = checked_alpha(opts.alpha);
        r->sticky_y = {0.0};
        bars.push_back(std::move(r));
    }
    std::vector<Rectangle*> patches = add_bars(std::move(bars), opts.label);
    patches.front()->labels_container_ = false; // mpl labels the first patch itself
    return {std::move(counts), std::move(edges), std::move(patches)};
}

Polygon& Axes::fill_between(std::span<const double> x, std::span<const double> y1,
                            std::span<const double> y2, const FillOpts& opts) {
    if (x.size() != y1.size() || (!y2.empty() && y2.size() != x.size())) {
        throw ValueError("fill_between: x, y1 and y2 must be the same size");
    }
    // One ring per run of finite samples (FillBetweenPolyCollection).
    const auto lower = [&](size_t i) { return y2.empty() ? 0.0 : y2[i]; };
    const auto valid = [&](size_t i) {
        return std::isfinite(x[i]) && std::isfinite(y1[i]) && std::isfinite(lower(i));
    };
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    std::vector<Point> pts;
    pts.reserve(2 * x.size());
    for (size_t begin = 0; begin < x.size();) {
        if (!valid(begin)) {
            ++begin;
            continue;
        }
        size_t end = begin;
        while (end < x.size() && valid(end)) {
            ++end;
        }
        if (!pts.empty()) {
            pts.push_back({nan, nan});
        }
        for (size_t i = begin; i < end; ++i) { // forward along y1
            pts.push_back({x[i], y1[i]});
        }
        for (size_t i = end; i-- > begin;) { // back along y2 (or the baseline)
            pts.push_back({x[i], lower(i)});
        }
        begin = end;
    }
    auto poly = std::make_unique<Polygon>(std::move(pts));
    // `color` sets face and edge alike; the cycle default draws no edge (mpl).
    poly->facecolor = opts.color.empty() ? next_patch_color() : to_color(opts.color);
    poly->edgecolor = opts.color.empty() ? Color::none() : poly->facecolor;
    poly->alpha = checked_alpha(opts.alpha);
    poly->label = std::string(opts.label);
    return add_patch(std::move(poly));
}

Polygon& Axes::fill_between(std::span<const double> x, std::span<const double> y1,
                            const FillOpts& opts) {
    return fill_between(x, y1, {}, opts);
}

Line2D& Axes::step(std::span<const double> x, std::span<const double> y, std::string_view fmt,
                   const LineOpts& opts) {
    Line2D& line = plot(x, y, fmt, opts);
    line.drawstyle = DrawStyle::steps_pre; // mpl step(where='pre')
    return line;
}

namespace {
// Reference lines take rc lines.color ('C0') and leave the property cycle alone.
LineOpts reference_line_opts(LineOpts opts) {
    if (opts.color.empty()) {
        opts.color = rc().str("lines.color");
    }
    return opts;
}
} // namespace

// Reference lines join the data limits of their own axis only, and rescale it
// only when they fall outside the current view.
Line2D& Axes::axhline(double y, double xmin, double xmax, const LineOpts& opts) {
    auto line = make_line(std::vector<double>{xmin, xmax}, std::vector<double>{y, y}, "",
                          reference_line_opts(opts));
    line->x_axes_fraction = true;
    Line2D& ref = add_line(std::move(line));
    settle_view();
    if (y < std::min(vy0_, vy1_) || y > std::max(vy0_, vy1_)) {
        autoscale_view(false, true);
    }
    return ref;
}

Line2D& Axes::axvline(double x, double ymin, double ymax, const LineOpts& opts) {
    auto line = make_line(std::vector<double>{x, x}, std::vector<double>{ymin, ymax}, "",
                          reference_line_opts(opts));
    line->y_axes_fraction = true;
    Line2D& ref = add_line(std::move(line));
    settle_view();
    if (x < std::min(vx0_, vx1_) || x > std::max(vx0_, vx1_)) {
        autoscale_view(true, false);
    }
    return ref;
}

namespace {
// Spans are plain patches: rc patch.facecolor, not the property cycle.
std::unique_ptr<Rectangle> make_span(double x, double y, double w, double h, const FillOpts& opts) {
    auto r = std::make_unique<Rectangle>(x, y, w, h);
    r->facecolor = opts.color.empty() ? rc().color("patch.facecolor") : to_color(opts.color);
    r->edgecolor = opts.color.empty() ? Color::none() : r->facecolor;
    r->alpha = checked_alpha(opts.alpha);
    r->label = std::string(opts.label);
    return r;
}
} // namespace

Rectangle& Axes::axhspan(double ymin, double ymax, const FillOpts& opts) {
    auto r = make_span(0.0, ymin, 1.0, ymax - ymin, opts);
    r->x_axes_fraction = true;
    Rectangle& ref = *r;
    add_patch_artist(std::move(r));
    autoscale_view(false, true);
    return ref;
}

Rectangle& Axes::axvspan(double xmin, double xmax, const FillOpts& opts) {
    auto r = make_span(xmin, 0.0, xmax - xmin, 1.0, opts);
    r->y_axes_fraction = true;
    Rectangle& ref = *r;
    add_patch_artist(std::move(r));
    autoscale_view(true, false);
    return ref;
}

Line2D& Axes::hlines(std::span<const double> y, double xmin, double xmax, const LineOpts& opts) {
    // One artist: NaN-gapped segments (mpl uses a LineCollection).
    const double nan = std::numeric_limits<double>::quiet_NaN();
    std::vector<double> xs;
    std::vector<double> ys;
    for (const double v : y) {
        xs.insert(xs.end(), {xmin, xmax, nan});
        ys.insert(ys.end(), {v, v, nan});
    }
    Line2D& line = plot(xs, ys, "", reference_line_opts(opts));
    line.line_collection = true;
    return line;
}

Line2D& Axes::vlines(std::span<const double> x, double ymin, double ymax, const LineOpts& opts) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    std::vector<double> xs;
    std::vector<double> ys;
    for (const double v : x) {
        xs.insert(xs.end(), {v, v, nan});
        ys.insert(ys.end(), {ymin, ymax, nan});
    }
    Line2D& line = plot(xs, ys, "", reference_line_opts(opts));
    line.line_collection = true;
    return line;
}

ErrorbarResult Axes::errorbar(std::span<const double> x, std::span<const double> y,
                              const ErrorbarOpts& opts) {
    if (x.size() != y.size()) {
        throw ValueError("errorbar: x and y must be the same size");
    }
    auto err_at = [](std::span<const double> err, size_t i) {
        return err.size() == 1 ? err[0] : err[i];
    };
    for (auto [err, name] : {std::pair{opts.yerr, "yerr"}, std::pair{opts.xerr, "xerr"}}) {
        if (!err.empty() && err.size() != 1 && err.size() != x.size()) {
            throw ValueError(std::string("errorbar: ") + name +
                             " must be a scalar or match the data size");
        }
        if (std::any_of(err.begin(), err.end(), [](double e) { return e < 0.0; })) {
            throw ValueError(std::string("'") + name + "' must not contain negative values");
        }
    }

    // fmt "none" (any case) keeps the bars and drops the data line.
    const bool with_line = !(opts.fmt.size() == 4 && detail::parse_plot_format(opts.fmt).color &&
                             to_color(opts.fmt) == Color::none());
    ErrorbarResult result;
    ErrorbarContainer container{.has_xerr = !opts.xerr.empty(), .has_yerr = !opts.yerr.empty()};
    Color base = opts.color.empty() ? to_color("C0") : to_color(opts.color);
    if (with_line) {
        auto line = make_line(x, y, opts.fmt,
                              LineOpts{.color = opts.color,
                                       .linewidth = opts.linewidth,
                                       .alpha = opts.alpha,
                                       .label = opts.label});
        base = line->color;
        line->zorder += 0.1; // above the bars (mpl barsabove=False)
        line->labels_container_ = true;
        result.line = &add_line(std::move(line));
        container.line = result.line;
    }
    const Color ecolor = opts.ecolor.empty() ? base : to_color(opts.ecolor);
    const double elw =
        opts.elinewidth.value_or(opts.linewidth.value_or(rc().number("lines.linewidth")));
    const double capsize = opts.capsize.value_or(rc().number("errorbar.capsize"));
    const double nan = std::numeric_limits<double>::quiet_NaN();

    auto add_bars = [&](bool vertical, std::span<const double> err) {
        if (err.empty()) {
            return;
        }
        std::vector<double> sx;
        std::vector<double> sy;
        std::vector<double> cap_x0;
        std::vector<double> cap_y0;
        std::vector<double> cap_x1;
        std::vector<double> cap_y1;
        for (size_t i = 0; i < x.size(); ++i) {
            const double e = err_at(err, i);
            const double lo = (vertical ? y[i] : x[i]) - e;
            const double hi = (vertical ? y[i] : x[i]) + e;
            if (vertical) {
                sx.insert(sx.end(), {x[i], x[i], nan});
                sy.insert(sy.end(), {lo, hi, nan});
                cap_x0.push_back(x[i]);
                cap_y0.push_back(lo);
                cap_x1.push_back(x[i]);
                cap_y1.push_back(hi);
            } else {
                sx.insert(sx.end(), {lo, hi, nan});
                sy.insert(sy.end(), {y[i], y[i], nan});
                cap_x0.push_back(lo);
                cap_y0.push_back(y[i]);
                cap_x1.push_back(hi);
                cap_y1.push_back(y[i]);
            }
        }
        // The placeholder color keeps the bars from consuming the cycle.
        auto bars =
            make_line(sx, sy, "", LineOpts{.color = "k", .linewidth = elw, .alpha = opts.alpha});
        bars->color = ecolor;
        bars->line_collection = true;
        if (!with_line && result.barlines.empty()) {
            bars->label = std::string(opts.label);
            bars->labels_container_ = true;
        }
        result.barlines.push_back(&add_line(std::move(bars)));
        if (capsize > 0) { // mpl caps are the '_' / '|' markers, 2*capsize points wide
            for (auto [cx, cy] : {std::pair{&cap_x0, &cap_y0}, std::pair{&cap_x1, &cap_y1}}) {
                auto caps = make_line(
                    *cx, *cy, vertical ? "_" : "|",
                    LineOpts{.color = "k", .markersize = 2.0 * capsize, .alpha = opts.alpha});
                caps->markeredgecolor = ecolor;
                caps->color = ecolor;
                result.caplines.push_back(&add_line(std::move(caps)));
            }
        }
    };
    add_bars(false, opts.xerr);
    add_bars(true, opts.yerr);
    if (!result.barlines.empty()) {
        container.bars = result.barlines.front();
        container.caps = result.caplines.empty() ? nullptr : result.caplines.front();
        errorbars_.push_back(container);
    }
    autoscale_view();
    return result;
}

PieResult Axes::pie(std::span<const double> sizes, const PieOpts& opts) {
    if (sizes.empty()) {
        throw ValueError("pie: sizes must be non-empty");
    }
    double total = 0.0;
    for (const double s : sizes) {
        if (!(s >= 0) || !std::isfinite(s)) {
            throw ValueError("pie: wedge sizes must be finite and non-negative");
        }
        total += s;
    }
    if (total <= 0) {
        throw ValueError("pie: sizes sum to zero");
    }
    if (!opts.labels.empty() && opts.labels.size() != sizes.size()) {
        throw ValueError("pie: labels must match sizes");
    }
    const double r = opts.radius.value_or(1.0);
    PieResult result;
    double theta = opts.startangle;
    for (size_t i = 0; i < sizes.size(); ++i) {
        const double sweep = 360.0 * sizes[i] / total;
        auto w = std::make_unique<Wedge>(Point{0.0, 0.0}, r, theta, theta + sweep);
        w->facecolor = opts.colors.empty() ? next_patch_color()
                                           : to_color(opts.colors[i % opts.colors.size()]);
        w->edgecolor = Color::none();
        w->clip_on = false;
        if (!opts.labels.empty()) {
            w->label = opts.labels[i]; // for legend()
        }
        result.wedges.push_back(w.get());
        add_patch_artist(std::move(w));
        if (!opts.labels.empty()) {
            const double mid = (theta + sweep / 2.0) * std::numbers::pi / 180.0;
            const double lx = 1.1 * r * std::cos(mid); // mpl labeldistance = 1.1
            const double ly = 1.1 * r * std::sin(mid);
            Text& t = text(lx, ly, opts.labels[i], {.fontsize = rc().fontsize("xtick.labelsize")});
            t.ha = lx > 0 ? HAlign::left : HAlign::right;
            t.va = VAlign::center;
            result.texts.push_back(&t);
        }
        theta += sweep;
    }
    // mpl pie: frameless equal-aspect axes without ticks, with fixed limits.
    frame_off_ = true;
    set_xticks({});
    set_yticks({});
    set_aspect("equal");
    set_xlim(-1.25, 1.25);
    set_ylim(-1.25, 1.25);
    return result;
}

Color Axes::next_cycle_color() {
    return cycle_[cycle_index_++ % cycle_.size()];
}

Color Axes::next_patch_color() {
    return cycle_[patch_cycle_index_++ % cycle_.size()];
}

Bbox Axes::bbox_pixels(Size canvas) const {
    Bbox box = Bbox::from_extents(position.x0() * canvas.width, position.y0() * canvas.height,
                                  position.x1() * canvas.width, position.y1() * canvas.height);
    std::optional<double> needed_hw = box_aspect_;   // required h/w in px
    if (aspect_ && !needed_hw && !adjust_datalim_) { // adjustable='box': shrink one dimension
        const Point lo = scale_point({vx0_, vy0_});
        const Point hi = scale_point({vx1_, vy1_});
        const double x_span = std::abs(hi.x - lo.x);
        const double y_span = std::abs(hi.y - lo.y);
        if (x_span > 0 && y_span > 0) {
            needed_hw = *aspect_ * y_span / x_span;
        }
    }
    if (needed_hw && box.width() > 0 && box.height() > 0) {
        double w = box.width();
        double h = box.height();
        if (h / w > *needed_hw) {
            h = w * *needed_hw;
        } else {
            w = h / *needed_hw;
        }
        const double x0 = box.x0() + anchor_x_ * (box.width() - w);
        const double y0 = box.y0() + (box.height() - h) / 2.0;
        box = Bbox::from_extents(x0, y0, x0 + w, y0 + h);
    }
    return box;
}

QuadMesh& Axes::pcolormesh(std::span<const double> x_edges, std::span<const double> y_edges,
                           std::span<const double> values, const PcolorOpts& opts) {
    if (x_edges.size() < 2 || y_edges.size() < 2 ||
        values.size() != (x_edges.size() - 1) * (y_edges.size() - 1)) {
        throw ValueError("pcolormesh: values must be (len(y)-1) x (len(x)-1)");
    }
    for (const std::span<const double> edges : {x_edges, y_edges}) {
        if (!std::all_of(edges.begin(), edges.end(), [](double v) { return std::isfinite(v); })) {
            throw ValueError("x and y arguments to pcolormesh cannot have non-finite values");
        }
    }
    auto mesh = std::make_unique<QuadMesh>();
    mesh->axes = this;
    mesh->x_edges.assign(x_edges.begin(), x_edges.end());
    mesh->y_edges.assign(y_edges.begin(), y_edges.end());
    mesh->values.assign(values.begin(), values.end());
    mesh->cmap =
        &get_cmap(opts.cmap.empty() ? std::string_view(rc().str("image.cmap")) : opts.cmap);
    const Normalize norm = detail::autoscaled_norm(values, opts.vmin, opts.vmax);
    mesh->vmin = norm.vmin;
    mesh->vmax = norm.vmax;
    mesh->alpha = checked_alpha(opts.alpha);

    // Sticky edges on all four sides: pcolormesh sits tight, like mpl.
    for (const double v : mesh->x_edges) {
        update_datalim({{Point{v, mesh->y_edges.front()}}});
    }
    for (const double v : mesh->y_edges) {
        update_datalim({{Point{mesh->x_edges.front(), v}}});
    }
    sticky_x_.insert(sticky_x_.end(), {mesh->x_edges.front(), mesh->x_edges.back()});
    sticky_y_.insert(sticky_y_.end(), {mesh->y_edges.front(), mesh->y_edges.back()});
    QuadMesh& ref = *mesh;
    children_.push_back(std::move(mesh));
    autoscale_view();
    return ref;
}

void Axes::set_aspect(double ratio) {
    if (ratio <= 0 || !std::isfinite(ratio)) {
        throw ValueError("set_aspect: ratio must be positive and finite");
    }
    aspect_ = ratio;
}

void Axes::set_aspect(std::string_view mode) {
    if (mode == "auto") {
        aspect_.reset();
    } else if (mode == "equal") {
        aspect_ = 1.0;
    } else {
        throw ValueError("set_aspect: expected 'auto', 'equal' or a positive number");
    }
}

AxesImage& Axes::imshow(std::span<const double> data, int rows, int cols, const ImshowOpts& opts) {
    if (rows <= 0 || cols <= 0 ||
        data.size() != static_cast<size_t>(rows) * static_cast<size_t>(cols)) {
        throw ValueError("imshow: data must be rows*cols values");
    }
    auto im = std::make_unique<AxesImage>();
    im->axes = this;
    im->data.assign(data.begin(), data.end());
    im->rows = rows;
    im->cols = cols;
    im->cmap = &get_cmap(opts.cmap.empty() ? std::string_view(rc().str("image.cmap")) : opts.cmap);
    const Normalize norm = detail::autoscaled_norm(data, opts.vmin, opts.vmax);
    im->vmin = norm.vmin;
    im->vmax = norm.vmax;
    const std::string_view origin = opts.origin.empty() ? "upper" : opts.origin; // rc image.origin
    if (origin != "upper" && origin != "lower") {
        throw ValueError("imshow: origin must be 'upper' or 'lower'");
    }
    im->origin_upper = origin == "upper";
    if (opts.extent) {
        im->extent = *opts.extent;
    } else if (im->origin_upper) { // mpl default extents (cell-centered indices)
        im->extent = {-0.5, cols - 0.5, rows - 0.5, -0.5};
    } else {
        im->extent = {-0.5, cols - 0.5, -0.5, rows - 0.5};
    }
    const std::string_view interp = opts.interpolation.empty() ? "nearest" : opts.interpolation;
    if (interp == "nearest" || interp == "auto") { // 'auto' -> nearest (D12)
        im->interpolation = Interp::nearest;
    } else if (interp == "bilinear") {
        im->interpolation = Interp::bilinear;
    } else {
        throw ValueError("imshow: interpolation must be 'nearest', 'bilinear' or 'auto'");
    }
    im->alpha = checked_alpha(opts.alpha);

    // rc image.aspect = 'equal': imshow forces square pixels unless told not to.
    const std::string_view aspect = opts.aspect.empty() ? "equal" : opts.aspect;
    if (aspect != "equal" && aspect != "auto") {
        throw ValueError("imshow: aspect must be 'equal' or 'auto'");
    }
    set_aspect(aspect);

    // mpl sets the view straight from the extent — origin 'upper' therefore
    // INVERTS the y axis (0 at the top); no margins around images.
    // They leave autoscaling on, and only act where it is.
    const auto [left, right, bottom, top] = im->extent;
    update_datalim({{Point{left, bottom}, Point{right, top}}});
    sticky_x_.insert(sticky_x_.end(), {left, right});
    sticky_y_.insert(sticky_y_.end(), {bottom, top});
    if (autoscale_x_) {
        set_lim(Axis::Kind::x, left, right, std::nullopt);
    }
    if (autoscale_y_) {
        set_lim(Axis::Kind::y, bottom, top, std::nullopt);
    }
    AxesImage& ref = *im;
    children_.push_back(std::move(im));
    return ref;
}

Affine2D Axes::trans_data(Size canvas) const {
    // Nonlinear scales: the affine maps scale-space -> px; artists pre-map
    // their coordinates through scale_point (DESIGN §4).
    const Point lo = scale_point({vx0_, vy0_});
    const Point hi = scale_point({vx1_, vy1_});
    const Bbox view = Bbox::from_extents(lo.x, lo.y, hi.x, hi.y);
    return bbox_transform_from(view).then(bbox_transform_to(bbox_pixels(canvas)));
}

Affine2D Axes::blended_transform(bool x_fraction, bool y_fraction, Size canvas) const {
    const Affine2D data = trans_data(canvas);
    const Affine2D axes = bbox_transform_to(bbox_pixels(canvas)); // unit -> px
    // Both transforms are axis-aligned (no shear): blend the diagonals.
    const Affine2D& fx = x_fraction ? axes : data;
    const Affine2D& fy = y_fraction ? axes : data;
    return {fx.a(), 0.0, 0.0, fy.d(), fx.e(), fy.f()};
}

void Axes::draw_grid(Renderer& renderer, const Decorations& deco) const {
    const Size canvas = renderer.canvas_size();
    const Bbox bpx = bbox_pixels(canvas);
    const Affine2D tf = trans_data(canvas);
    GraphicsContext gc;
    gc.color = style_.grid_color;
    gc.linewidth = style_.grid_linewidth;
    gc.clip_rect = bpx;
    renderer.open_group("grid");
    for (const double loc : show_x_axis_ ? deco.x.ticks.locs : std::vector<double>{}) {
        const double px = tf.apply(scale_point({loc, 1.0})).x;
        Path p;
        p.move_to(px, bpx.y0());
        p.line_to(px, bpx.y1());
        renderer.draw_path(gc, p, Affine2D::identity());
    }
    for (const double loc : show_y_axis_ ? deco.y.ticks.locs : std::vector<double>{}) {
        const double py = tf.apply(scale_point({1.0, loc})).y;
        Path p;
        p.move_to(bpx.x0(), py);
        p.line_to(bpx.x1(), py);
        renderer.draw_path(gc, p, Affine2D::identity());
    }
    renderer.close_group();
}

// Tick marks, tick labels, offset text and axis label (Axis.draw).
void Axes::draw_axis(Renderer& renderer, const AxisLayout& layout, Axis::Kind kind) {
    const bool is_x = kind == Axis::Kind::x;
    const Axis& axis = is_x ? xaxis_ : yaxis_;
    axis.draw_ticks(renderer, *this, layout.ticks, layout.far_side,
                    is_x ? show_x_ticklabels_ : show_y_ticklabels_);
    axis.draw_minor_ticks(renderer, *this, axis.compute_minor_ticks(*this), layout.far_side,
                          is_x ? show_x_ticklabels_ : show_y_ticklabels_);
    if (layout.offset_shown) {
        GraphicsContext gc;
        gc.color = axis.style_.color;
        const FontProperties font{axis.style_.labelsize, false, false};
        const HAlign ha = is_x || layout.far_side ? HAlign::right : HAlign::left;
        const VAlign va = !is_x ? VAlign::baseline : layout.far_side ? VAlign::bottom : VAlign::top;
        renderer.draw_text(gc, layout.offset_pos, layout.ticks.offset_text, font, 0.0, ha, va);
    }
    Text& label = is_x ? xlabel_ : ylabel_;
    if (!label.text.empty()) {
        label.position = layout.label_pos;
        label.va = layout.label_va;
        label.draw(renderer);
    }
}

void Axes::draw(Renderer& renderer) {
    renderer.open_group("axes");
    const Size canvas = renderer.canvas_size();
    const Bbox bpx = bbox_pixels(canvas);

    const auto box_path = [&bpx] {
        Path p;
        p.move_to(bpx.x0(), bpx.y0());
        p.line_to(bpx.x1(), bpx.y0());
        p.line_to(bpx.x1(), bpx.y1());
        p.line_to(bpx.x0(), bpx.y1());
        p.close_subpath();
        return p;
    }();

    // The background comes first whatever its zorder (edge drawn by the
    // spines; twins keep the host's visible).
    if (!figure_->transparent_render() && !axis_off_ && !frame_off_ && !patch_off_) {
        GraphicsContext gc;
        gc.color.a = 0; // no stroke
        renderer.draw_path(gc, box_path, Affine2D::identity(), style_.facecolor);
    }

    // Ticks are computed at draw time from the current view (DESIGN §3).
    const Decorations deco = layout_decorations(canvas, renderer.points_to_pixels(1.0));

    // Everything else interleaves by zorder (stable: insertion order on ties).
    std::vector<std::pair<double, std::function<void()>>> order;
    order.reserve(children_.size() + 5);
    for (const auto& child : children_) {
        order.emplace_back(child->zorder, [&renderer, c = child.get()] { c->draw(renderer); });
    }
    if (!axis_off_ && !frame_off_) {
        order.emplace_back(2.5, [&] { // spines
            GraphicsContext gc;
            gc.color = style_.edgecolor;
            gc.linewidth = style_.linewidth;
            gc.capstyle = CapStyle::projecting;
            renderer.open_group("spines");
            const Point corners[] = {{bpx.x0(), bpx.y0()},
                                     {bpx.x0(), bpx.y1()},
                                     {bpx.x1(), bpx.y0()},
                                     {bpx.x1(), bpx.y1()}};
            // left, right, bottom, top; the projecting caps close the corners.
            constexpr std::array<std::pair<size_t, size_t>, 4> kSpines{
                {{0, 1}, {2, 3}, {0, 2}, {1, 3}}};
            for (const auto& [from, to] : kSpines) {
                Path spine;
                spine.move_to(corners[from].x, corners[from].y);
                spine.line_to(corners[to].x, corners[to].y);
                renderer.draw_path(gc, spine, Affine2D::identity());
            }
            renderer.close_group();
        });
    }
    if (!axis_off_) {
        order.emplace_back(axisbelow_zorder_, [&] {
            if (grid_on_) {
                draw_grid(renderer, deco);
            }
            if (show_x_axis_) {
                draw_axis(renderer, deco.x, Axis::Kind::x);
            }
            if (show_y_axis_) {
                draw_axis(renderer, deco.y, Axis::Kind::y);
            }
        });
    }
    if (!title_.text.empty()) {
        title_.position = deco.title_pos;
        order.emplace_back(title_.zorder, [&] { title_.draw(renderer); });
    }
    if (legend_) {
        order.emplace_back(legend_->zorder, [&] { legend_->draw(renderer); });
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& item : order) {
        item.second();
    }
    renderer.close_group();
}

} // namespace graphlib
