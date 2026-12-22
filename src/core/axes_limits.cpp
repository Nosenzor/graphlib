// Axes view state: data limits, autoscaling, scales, sharing, ticks setters and
// interactive navigation (matplotlib axes/_base.py and axis.py).
#include <algorithm>
#include <cmath>
#include <tuple>

#include "core/tick_labels.hpp"
#include "core/warn.hpp"
#include "graphlib/axes.hpp"
#include "graphlib/dates.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"

namespace graphlib {

namespace {

Axes::Scale parse_scale(std::string_view scale) {
    if (scale == "linear") {
        return Axes::Scale::linear;
    }
    if (scale == "log") {
        return Axes::Scale::log;
    }
    throw ValueError("scale must be 'linear' or 'log' (symlog/logit: icebox)");
}

void check_tick_labels(const std::vector<double>& locs, const std::vector<std::string>& labels,
                       const char* what) {
    if (!labels.empty() && labels.size() != locs.size()) {
        throw ValueError(std::string(what) + ": labels must match the number of locations");
    }
}

} // namespace

// ---- data limits ----

void Axes::update_datalim(std::span<const Point> points, bool update_x, bool update_y) {
    for (const Point& p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
            continue; // a point counts only when both coordinates are finite
        }
        if (update_x) {
            data_x_.update(p.x);
        }
        if (update_y) {
            data_y_.update(p.y);
        }
    }
}

std::vector<Axes*> Axes::shared_axes(Axis::Kind kind) const {
    const auto& group = kind == Axis::Kind::x ? share_x_ : share_y_;
    // A lone axes is its own group.
    return group ? group->members : std::vector<Axes*>{const_cast<Axes*>(this)};
}

Axes::DataInterval Axes::shared_data_interval(Axis::Kind kind) const {
    DataInterval out;
    for (const Axes* ax : shared_axes(kind)) {
        out.merge(kind == Axis::Kind::x ? ax->data_x_ : ax->data_y_);
    }
    return out;
}

double Axes::minpos_x() const {
    return shared_data_interval(Axis::Kind::x).minpos;
}
double Axes::minpos_y() const {
    return shared_data_interval(Axis::Kind::y).minpos;
}

// ---- autoscaling ----

void Axes::autoscale_view(bool scale_x, bool scale_y) {
    if (scale_x && autoscale_x_) {
        autoscale_axis(Axis::Kind::x);
    }
    if (scale_y && autoscale_y_) {
        autoscale_axis(Axis::Kind::y);
    }
}

// Port of autoscale_view's handle_single_axis (autolimit_mode='data'): the
// locator widens degenerate ranges, then margins are added in scale space
// without crossing a sticky edge of any axes in the share group.
void Axes::autoscale_axis(Axis::Kind kind) {
    const bool is_x = kind == Axis::Kind::x;
    const auto [view0, view1] = is_x ? get_xlim() : get_ylim();
    const DataInterval data = shared_data_interval(kind);
    constexpr double inf = std::numeric_limits<double>::infinity();
    double lo = -inf;
    double hi = inf;
    if (!data.empty()) {
        lo = data.lo;
        hi = data.hi;
    } else if ((view0 != 0.0 || view1 != 1.0) &&
               !(is_x ? placeholder_view_x_ : placeholder_view_y_)) {
        return; // no data, but the limits were already changed
    }

    const bool log = (is_x ? xscale_ : yscale_) == Scale::log;
    if (log) { // LogLocator.nonsingular's view of the data
        if (data.empty()) {
            lo = 1.0;
            hi = 10.0;
        } else if (hi <= 0.0) {
            detail::warn("Data has no positive values, and therefore cannot be log-scaled.");
            lo = 1.0;
            hi = 10.0;
        } else if (lo <= 0.0) {
            lo = data.minpos;
        }
    }
    const Locator& locator = (is_x ? xaxis_ : yaxis_).major_locator();
    std::tie(lo, hi) = locator.nonsingular(lo, hi);

    std::vector<double> stickies;
    for (const Axes* ax : shared_axes(kind)) {
        const auto& own = is_x ? ax->sticky_x_ : ax->sticky_y_;
        stickies.insert(stickies.end(), own.begin(), own.end());
    }
    std::optional<double> lo_bound; // largest sticky edge not above lo
    std::optional<double> hi_bound; // smallest sticky edge not below hi
    const double tol = 1e-5 * std::abs(hi - lo);
    for (const double s : stickies) {
        if (s < lo + tol) {
            lo_bound = std::max(lo_bound.value_or(s), s);
        }
        if (s >= hi - tol) {
            hi_bound = std::min(hi_bound.value_or(s), s);
        }
    }

    const double margin = is_x ? margin_x_ : margin_y_;
    if (log) {
        const double lo_t = std::log10(lo);
        const double hi_t = std::log10(hi);
        const double delta = (hi_t - lo_t) * margin;
        lo = std::pow(10.0, lo_t - delta);
        hi = std::pow(10.0, hi_t + delta);
    } else {
        const double delta = (hi - lo) * margin;
        if (std::isfinite(delta)) {
            lo -= delta;
            hi += delta;
        }
    }
    if (lo_bound) {
        lo = std::max(lo, *lo_bound);
    }
    if (hi_bound) {
        hi = std::min(hi, *hi_bound);
    }
    if (log) { // LogLocator.view_limits: the margins may have left the range of a double
        lo = lo <= 0.0 ? data.minpos : lo;
        std::tie(lo, hi) = locator.nonsingular(lo, hi);
    }
    if (view1 < view0) { // set_xbound keeps an inverted axis inverted
        std::swap(lo, hi);
    }
    set_view(kind, lo, hi);
    for (Axes* ax : shared_axes(kind)) {
        (is_x ? ax->placeholder_view_x_ : ax->placeholder_view_y_) = data.empty();
        ax->view_from_plot_x_ = is_x || ax->view_from_plot_x_;
    }
}

// Port of apply_aspect's adjustable='datalim' branch, which twinned axes use:
// the box stays, and the limits of the axis that is not shared grow or shrink.
void Axes::apply_datalim_aspect(Size canvas) {
    settle_view(); // the figure is being drawn or laid out
    if (!adjust_datalim_ || !aspect_) {
        return;
    }
    const double box_hw = position.height() * canvas.height / (position.width() * canvas.width);
    const Point lo = scale_point({vx0_, vy0_});
    const Point hi = scale_point({vx1_, vy1_});
    const double xsize = std::max(std::abs(hi.x - lo.x), 1e-30);
    const double ysize = std::max(std::abs(hi.y - lo.y), 1e-30);
    const double data_ratio = box_hw / *aspect_;
    if (std::abs(data_ratio * xsize / ysize - 1.0) < 0.005) {
        return;
    }
    const bool shared_x = shared_axes(Axis::Kind::x).size() > 1;
    const bool shared_y = shared_axes(Axis::Kind::y).size() > 1;
    if (shared_x && shared_y) { // a RuntimeError in mpl
        detail::warn("the aspect of a twinned Axes is ignored when both of its axes are shared.");
        return;
    }
    const Point mid{0.5 * (lo.x + hi.x), 0.5 * (lo.y + hi.y)};
    const double sx = std::copysign(0.5, hi.x - lo.x); // keeps an inverted axis inverted
    const double sy = std::copysign(0.5, hi.y - lo.y);
    if (shared_x) {
        const double span = data_ratio * xsize;
        set_view(Axis::Kind::y, inverse_scale_point({lo.x, mid.y - sy * span}).y,
                 inverse_scale_point({lo.x, mid.y + sy * span}).y);
    } else {
        const double span = ysize / data_ratio;
        set_view(Axis::Kind::x, inverse_scale_point({mid.x - sx * span, lo.y}).x,
                 inverse_scale_point({mid.x + sx * span, lo.y}).x);
    }
}

// ---- view limits ----

void Axes::settle_view() {
    for (Axes* ax : shared_axes(Axis::Kind::x)) {
        ax->view_from_plot_x_ = false;
    }
}

void Axes::set_view(Axis::Kind kind, double v0, double v1) {
    for (Axes* ax : shared_axes(kind)) {
        if (kind == Axis::Kind::x) {
            ax->vx0_ = v0;
            ax->vx1_ = v1;
            ax->placeholder_view_x_ = false;
            ax->view_from_plot_x_ = false;
        } else {
            ax->vy0_ = v0;
            ax->vy1_ = v1;
            ax->placeholder_view_y_ = false;
        }
    }
}

// Port of Axis._set_lim. `autoscale` is mpl's `auto` (nullopt: leave as is).
void Axes::set_lim(Axis::Kind kind, double v0, double v1, std::optional<bool> autoscale) {
    if (!std::isfinite(v0) || !std::isfinite(v1)) {
        throw ValueError("Axis limits cannot be NaN or Inf");
    }
    const bool is_x = kind == Axis::Kind::x;
    const std::string name = is_x ? "xlim" : "ylim";
    settle_view();
    if ((is_x ? xscale_ : yscale_) == Scale::log && (v0 <= 0.0 || v1 <= 0.0)) {
        detail::warn("Attempt to set non-positive " + name +
                     " on a log-scaled axis will be ignored.");
        const auto [old0, old1] = is_x ? get_xlim() : get_ylim();
        v0 = v0 <= 0.0 ? old0 : v0;
        v1 = v1 <= 0.0 ? old1 : v1;
    }
    if (v0 == v1) {
        detail::warn("Attempting to set identical low and high " + name +
                     "s makes transformation singular; automatically expanding.");
    }
    const bool inverted = v0 > v1;
    std::tie(v0, v1) =
        (is_x ? xaxis_ : yaxis_).major_locator().nonsingular(std::min(v0, v1), std::max(v0, v1));
    if (inverted) {
        std::swap(v0, v1);
    }
    set_view(kind, v0, v1);
    if (autoscale) {
        for (Axes* ax : shared_axes(kind)) {
            (is_x ? ax->autoscale_x_ : ax->autoscale_y_) = *autoscale;
        }
    }
}

void Axes::set_xlim(double left, double right) {
    set_lim(Axis::Kind::x, left, right, false);
}
void Axes::set_ylim(double bottom, double top) {
    set_lim(Axis::Kind::y, bottom, top, false);
}

// ---- scales ----

void Axes::set_scale(Axis::Kind kind, Scale scale) {
    const bool is_x = kind == Axis::Kind::x;
    const Scale old = is_x ? xscale_ : yscale_;
    for (Axes* ax : shared_axes(kind)) {
        (is_x ? ax->xscale_ : ax->yscale_) = scale;
    }
    // The tickers are shared by the group; each member installs its own set in
    // mpl, so the last one ends up owning them. Grouper.get_siblings lists the
    // members in creation order, except that the first two are swapped.
    const std::vector<Axes*> group = shared_axes(kind);
    Axes& last = group.size() == 2 ? *group.front() : *group.back();
    Axis& axis = is_x ? last.xaxis_ : last.yaxis_;
    constexpr double inf = std::numeric_limits<double>::infinity();
    const auto old_default = axis.major_locator().nonsingular(-inf, inf);
    if (scale == Scale::log) {
        axis.set_major_locator(std::make_unique<LogLocator>());
        axis.set_major_formatter(std::make_unique<LogFormatter>());
        axis.set_minor_locator(std::make_unique<LogLocator>(/*minor_subs=*/true));
    } else {
        axis.set_major_locator(std::make_unique<MaxNLocator>());
        axis.set_major_formatter(std::make_unique<ScalarFormatter>());
        axis.set_minor_locator(nullptr);
    }
    axis.ticker_->default_locator = true;
    axis.ticker_->default_formatter = true;
    // Port of Axis._set_axes_scale: autoscale if the default limits differ, as they
    // also do when this replaces a date locator.
    if (scale != old || axis.major_locator().nonsingular(-inf, inf) != old_default) {
        autoscale_view(is_x, !is_x);
        settle_view();
        for (Axes* ax : shared_axes(kind)) {
            (is_x ? ax->placeholder_view_x_ : ax->placeholder_view_y_) = false;
        }
    }
}

void Axes::set_xscale(std::string_view scale) {
    set_scale(Axis::Kind::x, parse_scale(scale));
}
void Axes::set_yscale(std::string_view scale) {
    set_scale(Axis::Kind::y, parse_scale(scale));
}

Path Axes::scale_path(Path path, bool x_fraction, bool y_fraction) const {
    if (!nonlinear_scale()) {
        return path; // the affine alone maps the data
    }
    return path.mapped([&](Point p) {
        const Point s = scale_point(p);
        return Point{x_fraction ? p.x : s.x, y_fraction ? p.y : s.y};
    });
}

// ---- ticks ----

// Port of Axis._update_axisinfo: ticks and labels chosen by the user stay, and
// the date ones still count as defaults.
void Axes::xaxis_date() {
    Axis::Ticker& ticker = *xaxis_.ticker_;
    if (ticker.default_formatter) {
        xaxis_.set_major_formatter(std::make_unique<ConciseDateFormatter>());
        ticker.default_formatter = true;
    }
    if (!ticker.default_locator) {
        return;
    }
    xaxis_.set_major_locator(std::make_unique<AutoDateLocator>());
    ticker.default_locator = true;
    // mpl autoscales when the limits are first needed, so with this locator even
    // if the data came first. Limits set in any other way, or used since, stay.
    if (view_from_plot_x_) {
        autoscale_view(true, false);
    }
}

void Axes::minorticks_on() {
    if (xscale_ == Scale::linear) {
        xaxis_.set_minor_locator(std::make_unique<AutoMinorLocator>(&xaxis_.major_locator()));
    }
    if (yscale_ == Scale::linear) {
        yaxis_.set_minor_locator(std::make_unique<AutoMinorLocator>(&yaxis_.major_locator()));
    }
}

// Port of Axis._set_tick_locations: the view grows to show every tick (keeping
// its direction and the autoscale state).
void Axes::set_ticks(Axis::Kind kind, std::vector<double> locs, std::vector<std::string> labels) {
    const bool is_x = kind == Axis::Kind::x;
    if (!locs.empty()) {
        settle_view();
        const auto [mn, mx] = std::minmax_element(locs.begin(), locs.end());
        const auto [v0, v1] = is_x ? get_xlim() : get_ylim();
        if (v0 <= v1) {
            set_view(kind, std::min(v0, *mn), std::max(v1, *mx));
        } else {
            set_view(kind, std::max(v0, *mx), std::min(v1, *mn));
        }
    }
    Axis& axis = is_x ? xaxis_ : yaxis_;
    if (!labels.empty()) {
        axis.set_major_formatter(std::make_unique<detail::TickLabelFormatter>(locs, labels));
    }
    axis.set_major_locator(std::make_unique<FixedLocator>(std::move(locs)));
}

void Axes::set_xticks(std::vector<double> locs, std::vector<std::string> labels) {
    check_tick_labels(locs, labels, "set_xticks");
    set_ticks(Axis::Kind::x, std::move(locs), std::move(labels));
}

void Axes::set_yticks(std::vector<double> locs, std::vector<std::string> labels) {
    check_tick_labels(locs, labels, "set_yticks");
    set_ticks(Axis::Kind::y, std::move(locs), std::move(labels));
}

// ---- sharing ----

// Port of _AxesBase.sharex/sharey: the newcomer takes over the group's
// tickers, scale, limits and autoscale state.
void Axes::join_share_x(const std::shared_ptr<ShareGroup>& group) {
    share_x_ = group;
    if (std::find(group->members.begin(), group->members.end(), this) != group->members.end()) {
        return;
    }
    if (!group->members.empty()) {
        const Axes& other = *group->members.front();
        xaxis_.share_ticker(other.xaxis_);
        xscale_ = other.xscale_;
        vx0_ = other.vx0_;
        vx1_ = other.vx1_;
        autoscale_x_ = other.autoscale_x_;
        placeholder_view_x_ = other.placeholder_view_x_;
        view_from_plot_x_ = other.view_from_plot_x_;
    }
    group->members.push_back(this);
}

void Axes::join_share_y(const std::shared_ptr<ShareGroup>& group) {
    share_y_ = group;
    if (std::find(group->members.begin(), group->members.end(), this) != group->members.end()) {
        return;
    }
    if (!group->members.empty()) {
        const Axes& other = *group->members.front();
        yaxis_.share_ticker(other.yaxis_);
        yscale_ = other.yscale_;
        vy0_ = other.vy0_;
        vy1_ = other.vy1_;
        autoscale_y_ = other.autoscale_y_;
        placeholder_view_y_ = other.placeholder_view_y_;
    }
    group->members.push_back(this);
}

Axes& Axes::make_twin() {
    settle_view();
    Axes& twin = figure_->add_axes(position);
    twin.subplot_spec_ = subplot_spec_;
    twin.anchor_x_ = anchor_x_;
    twin.patch_off_ = true; // the host's background stays visible
    twin.is_twin_ = true;
    adjust_datalim_ = true;
    twin.adjust_datalim_ = true;
    if (!twin_group_) {
        twin_group_ = std::make_shared<ShareGroup>();
        twin_group_->members.push_back(this);
    }
    twin.twin_group_ = twin_group_;
    twin_group_->members.push_back(&twin);
    return twin;
}

Axes& Axes::twinx() {
    Axes& twin = make_twin();
    twin.show_x_axis_ = false; // the host draws the shared x axis
    twin.yaxis_.tick_right();
    twin.yaxis_.set_label_position("right");
    yaxis_.tick_left();
    auto group = share_x_ ? share_x_ : std::make_shared<ShareGroup>();
    join_share_x(group);
    twin.join_share_x(group);
    return twin;
}

Axes& Axes::twiny() {
    Axes& twin = make_twin();
    twin.show_y_axis_ = false;
    twin.xaxis_.tick_top();
    twin.xaxis_.set_label_position("top");
    xaxis_.tick_bottom();
    auto group = share_y_ ? share_y_ : std::make_shared<ShareGroup>();
    join_share_y(group);
    twin.join_share_y(group);
    return twin;
}

// ---- interactive navigation ----

void Axes::set_view_if_valid(Point lo, Point hi) {
    // Extreme pans and zooms overflow; the view then simply stays put.
    const auto usable = [](double a, double b, Scale scale) {
        return std::isfinite(a) && std::isfinite(b) && a != b &&
               (scale == Scale::linear || (a > 0.0 && b > 0.0));
    };
    if (usable(lo.x, hi.x, xscale_)) {
        set_xlim(lo.x, hi.x); // share groups follow
    }
    if (usable(lo.y, hi.y, yscale_)) {
        set_ylim(lo.y, hi.y);
    }
}

// Twinned axes move together (backend_bases._start_event_axes_interaction). All
// the new views come first: applying one changes the limits the twins share.
void Axes::move_twins(const std::function<std::pair<Point, Point>(const Axes&)>& new_view) {
    std::vector<Axes*> group{this};
    if (twin_group_) {
        group = twin_group_->members;
    }
    std::vector<std::pair<Point, Point>> views;
    views.reserve(group.size());
    for (const Axes* ax : group) {
        views.push_back(new_view(*ax));
    }
    for (size_t i = 0; i < group.size(); ++i) {
        group[i]->set_view_if_valid(views[i].first, views[i].second);
    }
}

void Axes::pan(double dx_px, double dy_px, Size canvas) {
    const Bbox box = bbox_pixels(canvas);
    if (box.width() <= 0 || box.height() <= 0) {
        return;
    }
    // Convert the pixel delta into scale-space spans, shift, and map back —
    // log axes therefore pan multiplicatively, like mpl.
    move_twins([&](const Axes& ax) {
        const Point lo_t = ax.scale_point({ax.vx0_, ax.vy0_});
        const Point hi_t = ax.scale_point({ax.vx1_, ax.vy1_});
        const double dx_t = -dx_px * (hi_t.x - lo_t.x) / box.width(); // drag right: data right
        const double dy_t = -dy_px * (hi_t.y - lo_t.y) / box.height();
        return std::pair{ax.inverse_scale_point({lo_t.x + dx_t, lo_t.y + dy_t}),
                         ax.inverse_scale_point({hi_t.x + dx_t, hi_t.y + dy_t})};
    });
}

void Axes::zoom_at(double factor, Point center_px, Size canvas) {
    if (!(factor > 0)) {
        return;
    }
    const double s = 1.0 / factor; // factor > 1 shrinks the span (zoom in)
    move_twins([&](const Axes& ax) {
        const Affine2D inv = ax.trans_data(canvas).inverted();
        const Point center_t = inv.apply(center_px); // scale-space anchor
        const Point lo_t = ax.scale_point({ax.vx0_, ax.vy0_});
        const Point hi_t = ax.scale_point({ax.vx1_, ax.vy1_});
        return std::pair{ax.inverse_scale_point({center_t.x + (lo_t.x - center_t.x) * s,
                                                 center_t.y + (lo_t.y - center_t.y) * s}),
                         ax.inverse_scale_point({center_t.x + (hi_t.x - center_t.x) * s,
                                                 center_t.y + (hi_t.y - center_t.y) * s})};
    });
}

void Axes::save_home() {
    home_view_ = {vx0_, vx1_, vy0_, vy1_};
    home_autoscale_x_ = autoscale_x_;
    home_autoscale_y_ = autoscale_y_;
}

void Axes::restore_home() {
    if (!home_view_) {
        return;
    }
    set_view(Axis::Kind::x, (*home_view_)[0], (*home_view_)[1]);
    set_view(Axis::Kind::y, (*home_view_)[2], (*home_view_)[3]);
    autoscale_x_ = home_autoscale_x_;
    autoscale_y_ = home_autoscale_y_;
}

} // namespace graphlib
