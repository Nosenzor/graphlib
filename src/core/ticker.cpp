#include "graphlib/ticker.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "fmt.hpp"
#include "graphlib/errors.hpp"

namespace graphlib {

namespace detail {

// Port of matplotlib.transforms.nonsingular (increasing=True).
std::pair<double, double> nonsingular(double vmin, double vmax, double expander, double tiny) {
    if (!std::isfinite(vmin) || !std::isfinite(vmax)) {
        return {-expander, expander};
    }
    if (vmax < vmin) {
        std::swap(vmin, vmax);
    }
    const double maxabsvalue = std::max(std::abs(vmin), std::abs(vmax));
    if (maxabsvalue < (1e6 / tiny) * std::numeric_limits<double>::min()) {
        vmin = -expander;
        vmax = expander;
    } else if (vmax - vmin <= maxabsvalue * tiny) {
        if (vmax == 0.0 && vmin == 0.0) {
            vmin = -expander;
            vmax = expander;
        } else {
            vmin -= expander * std::abs(vmin);
            vmax += expander * std::abs(vmax);
        }
    }
    return {vmin, vmax};
}

namespace {

// Port of matplotlib.ticker.scale_range.
std::pair<double, double> scale_range(double vmin, double vmax, int n, double threshold = 100) {
    const double dv = std::abs(vmax - vmin); // > 0: nonsingular ran before
    const double meanv = (vmax + vmin) / 2.0;
    double offset = 0.0;
    if (std::abs(meanv) / dv >= threshold) {
        offset = std::copysign(std::pow(10.0, std::floor(std::log10(std::abs(meanv)))), meanv);
    }
    const double scale = std::pow(10.0, std::floor(std::log10(dv / n)));
    return {scale, offset};
}

// Port of matplotlib.ticker._Edge_integer: integer multiples of `step` with
// floating-point slop that grows with the magnitude of `offset`.
class EdgeInteger {
public:
    EdgeInteger(double step, double offset) : step_(step), offset_(std::abs(offset)) {}

    [[nodiscard]] double le(double x) const { // largest n with n*step <= x
        const auto [d, m] = divmod(x);
        return closeto(m / step_, 1.0) ? d + 1 : d;
    }
    [[nodiscard]] double ge(double x) const { // smallest n with n*step >= x
        const auto [d, m] = divmod(x);
        return closeto(m / step_, 0.0) ? d : d + 1;
    }

private:
    [[nodiscard]] std::pair<double, double> divmod(double x) const { // python divmod semantics
        const double d = std::floor(x / step_);
        return {d, x - d * step_};
    }
    [[nodiscard]] bool closeto(double ms, double edge) const {
        double tol = 1e-10;
        if (offset_ > 0) {
            const double digits = std::log10(offset_ / step_);
            tol = std::min(0.4999, std::max(1e-10, std::pow(10.0, digits - 12)));
        }
        return std::abs(ms - edge) < tol;
    }

    double step_;
    double offset_;
};

// python round(x, n) rounds half to even; nearbyint honors FE_TONEAREST which is
// round-half-even — this must match numpy for ScalarFormatter's threshold scan.
double round_to_decimals(double x, int n) {
    const double scale = std::pow(10.0, n);
    return std::nearbyint(x * scale) / scale;
}

// Python's float floor division: exact (via fmod), where floor(a / b) can round
// the quotient up to the next integer.
double floordiv(double a, double b) {
    const double mod = std::fmod(a, b);
    double div = (a - mod) / b;
    if (mod != 0.0 && (b < 0.0) != (mod < 0.0)) {
        div -= 1.0;
    }
    const double floored = std::floor(div);
    return div - floored > 0.5 ? floored + 1.0 : floored;
}

// rcParams axes.unicode_minus (default true): U+2212 instead of ASCII hyphen —
// everywhere, including exponents ("1e−9").
std::string fix_minus(std::string s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : s) {
        if (c == '-') {
            out += "−";
        } else {
            out += c;
        }
    }
    return out;
}

} // namespace
} // namespace detail

std::pair<double, double> Locator::nonsingular(double v0, double v1) const {
    return detail::nonsingular(v0, v1, /*expander=*/0.05);
}

MaxNLocator::MaxNLocator(Params p) : params_(std::move(p)) {
    // _staircase: 0.1 * steps[:-1] ++ steps ++ [10 * steps[1]]
    const auto& s = params_.steps;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        extended_steps_.push_back(0.1 * s[i]);
    }
    extended_steps_.insert(extended_steps_.end(), s.begin(), s.end());
    if (s.size() > 1) {
        extended_steps_.push_back(10.0 * s[1]);
    }
}

std::vector<double> MaxNLocator::tick_values(double vmin, double vmax) const {
    std::tie(vmin, vmax) = detail::nonsingular(vmin, vmax, /*expander=*/1e-13, /*tiny=*/1e-14);
    return raw_ticks(vmin, vmax);
}

// Port of MaxNLocator._raw_ticks (autolimit_mode='data' branch; the
// 'round_numbers' large_steps refinement lands with rc autolimit_mode support
std::vector<double> MaxNLocator::raw_ticks(double vmin, double vmax) const {
    int nbins = 0;
    if (params_.nbins == -1) { // 'auto'
        nbins = tick_space_ ? std::clamp(*tick_space_, std::max(1, params_.min_n_ticks - 1), 9) : 9;
    } else {
        nbins = params_.nbins;
    }

    const auto [scale, offset] = detail::scale_range(vmin, vmax, nbins);
    const double svmin = vmin - offset;
    const double svmax = vmax - offset;

    std::vector<double> steps;
    steps.reserve(extended_steps_.size());
    for (const double s : extended_steps_) {
        steps.push_back(s * scale);
    }

    const double raw_step = (svmax - svmin) / nbins;
    size_t istep = steps.size() - 1; // fall back to the largest step
    for (size_t i = 0; i < steps.size(); ++i) {
        if (steps[i] >= raw_step) {
            istep = i;
            break;
        }
    }

    // Walk from the chosen step down until one yields at least min_n_ticks
    // ticks inside [vmin, vmax].
    std::vector<double> ticks;
    for (size_t k = istep + 1; k-- > 0;) {
        const double step = steps[k];
        const double best_vmin = std::floor(svmin / step) * step;
        const detail::EdgeInteger edge(step, offset);
        const double low = edge.le(svmin - best_vmin);
        const double high = edge.ge(svmax - best_vmin);
        ticks.clear();
        for (double n = low; n <= high; n += 1.0) {
            ticks.push_back(n * step + best_vmin);
        }
        const auto inside = std::count_if(ticks.begin(), ticks.end(),
                                          [&](double t) { return t >= svmin && t <= svmax; });
        if (inside >= params_.min_n_ticks) {
            break;
        }
    }
    for (double& t : ticks) {
        t += offset;
    }
    return ticks;
}

namespace {
// rc axes.formatter.limits / .offset_threshold (mpl defaults)
constexpr int kPowerLimitLo = -5;
constexpr int kPowerLimitHi = 6;
constexpr int kOffsetThreshold = 4;

std::vector<double> locs_in_view(std::span<const double> locs, double vmin, double vmax) {
    if (vmax < vmin) {
        std::swap(vmin, vmax);
    }
    std::vector<double> out;
    for (const double v : locs) {
        if (v >= vmin && v <= vmax) {
            out.push_back(v);
        }
    }
    return out;
}

// Port of ScalarFormatter.format_data (plain text): "1.5e-3", or just the
// significand when the exponent is zero.
std::string sci_string(double v) {
    const int oom = static_cast<int>(std::floor(std::log10(std::abs(v))));
    const double significand = graphlib::detail::round_to_decimals(v / std::pow(10.0, oom), 10);
    std::string out = graphlib::detail::fmt_trim(significand, 9); // %1.10g
    if (oom != 0) {
        out += "e" + std::to_string(oom);
    }
    return out;
}
} // namespace

// Port of ScalarFormatter._compute_offset.
double ScalarFormatter::compute_offset(std::span<const double> locs, double view_vmin,
                                       double view_vmax) const {
    const std::vector<double> vis = locs_in_view(locs, view_vmin, view_vmax);
    if (vis.empty()) {
        return 0.0;
    }
    const auto [mn, mx] = std::minmax_element(vis.begin(), vis.end());
    const double lmin = *mn;
    const double lmax = *mx;
    // Offset only when at least two ticks share a sign.
    if (lmin == lmax || (lmin <= 0.0 && 0.0 <= lmax)) {
        return 0.0;
    }
    double abs_min = std::abs(lmin);
    double abs_max = std::abs(lmax);
    if (abs_min > abs_max) {
        std::swap(abs_min, abs_max);
    }
    const double sign = std::copysign(1.0, lmin);
    using detail::floordiv;
    // Smallest power of ten where abs_min and abs_max first differ.
    const int oom_max = static_cast<int>(std::ceil(std::log10(abs_max)));
    int oom = oom_max;
    for (int o = oom_max; o > oom_max - 60; --o) {
        if (floordiv(abs_min, std::pow(10.0, o)) != floordiv(abs_max, std::pow(10.0, o))) {
            oom = 1 + o;
            break;
        }
    }
    if ((abs_max - abs_min) / std::pow(10.0, oom) <= 1e-2) {
        // The ticks straddle a multiple of a large power of ten: use the
        // smallest power where they are no more than 1 apart instead.
        for (int o = oom_max; o > oom_max - 60; --o) {
            if (floordiv(abs_max, std::pow(10.0, o)) - floordiv(abs_min, std::pow(10.0, o)) > 1.0) {
                oom = 1 + o;
                break;
            }
        }
    }
    // Apply only when it saves at least offset_threshold digits.
    const double n = std::pow(10.0, kOffsetThreshold - 1);
    return floordiv(abs_max, std::pow(10.0, oom)) >= n
               ? sign * floordiv(abs_max, std::pow(10.0, oom)) * std::pow(10.0, oom)
               : 0.0;
}

// Port of ScalarFormatter._set_order_of_magnitude.
int ScalarFormatter::order_of_magnitude(std::span<const double> locs, double offset,
                                        double view_vmin, double view_vmax) const {
    std::vector<double> vis = locs_in_view(locs, view_vmin, view_vmax);
    if (vis.empty()) {
        return 0;
    }
    int oom = 0;
    if (offset != 0.0) {
        const double span = std::abs(view_vmax - view_vmin);
        oom = static_cast<int>(std::floor(std::log10(span)));
    } else {
        double val = 0.0;
        for (const double v : vis) {
            val = std::max(val, std::abs(v));
        }
        oom = val == 0.0 ? 0 : static_cast<int>(std::floor(std::log10(val)));
    }
    if (oom <= kPowerLimitLo || oom >= kPowerLimitHi) {
        return oom;
    }
    return 0;
}

// Port of ScalarFormatter._set_format, over offset/oom-transformed locations.
int ScalarFormatter::decimals_for(std::span<const double> locs, double offset, int oom,
                                  double view_vmin, double view_vmax) const {
    const double scale = std::pow(10.0, oom);
    std::vector<double> ext;
    ext.reserve(locs.size() + 2);
    for (const double v : locs) {
        ext.push_back((v - offset) / scale);
    }
    const bool augmented = ext.size() < 2;
    if (augmented) { // use the axis end points for the range estimate only
        ext.push_back((view_vmin - offset) / scale);
        ext.push_back((view_vmax - offset) / scale);
    }
    const auto [mn, mx] = std::minmax_element(ext.begin(), ext.end());
    double loc_range = *mx - *mn;
    if (loc_range == 0.0) {
        loc_range = std::max(std::abs(*mn), std::abs(*mx));
    }
    if (loc_range == 0.0) {
        loc_range = 1.0;
    }
    if (augmented) {
        ext.resize(ext.size() - 2);
    }
    const int loc_range_oom = static_cast<int>(std::floor(std::log10(loc_range)));
    int sigfigs = std::max(0, 3 - loc_range_oom);
    const double thresh = 1e-3 * std::pow(10.0, loc_range_oom);
    while (sigfigs >= 0) {
        double worst = 0.0;
        for (const double v : ext) {
            worst = std::max(worst, std::abs(v - detail::round_to_decimals(v, sigfigs)));
        }
        if (worst < thresh) {
            --sigfigs;
        } else {
            break;
        }
    }
    return sigfigs + 1;
}

namespace {
// mpl computes log(v)/log(b), NOT log10(v): the two round differently at exact
// decade boundaries, which changes every floor/ceil taken of the result.
double log_base10(double v) {
    return std::log(v) / std::log(10.0);
}

// Port of ticker._is_close_to_int (math.isclose, rel_tol=1e-9).
bool is_close_to_int(double x) {
    const double n = std::nearbyint(x);
    return std::abs(x - n) <= 1e-9 * std::max(std::abs(x), std::abs(n));
}

// Port of ticker._decade_less for x > 0.
double decade_less(double x) {
    const double less = std::pow(10.0, std::floor(log_base10(x)));
    return less == x ? less / 10.0 : less;
}

// Port of ticker._decade_greater for x > 0.
double decade_greater(double x) {
    const double greater = std::pow(10.0, std::ceil(log_base10(x)));
    return greater == x ? greater * 10.0 : greater;
}
} // namespace

// Port of LogLocator.tick_values (base 10; numticks 'auto' -> tick space).
std::vector<double> LogLocator::tick_values(double vmin, double vmax) const {
    const int numticks = tick_space_ ? std::clamp(*tick_space_, 2, 9) : 9;
    if (vmax < vmin) {
        std::swap(vmin, vmax);
    }
    if (vmin <= 0.0) {
        vmin = minpos_;
        if (vmax < vmin) {
            std::swap(vmin, vmax);
        }
    }
    // mpl never gets here with such limits (set_xlim rejects them, autoscale
    // replaces them); one empty log axes must not make a figure unsavable.
    if (!(vmin > 0.0) || !std::isfinite(vmin) || !std::isfinite(vmax)) {
        return {};
    }
    const double log_vmin = log_base10(vmin);
    const double log_vmax = log_base10(vmax);
    const auto numdec =
        static_cast<int>(std::floor(log_vmax)) - static_cast<int>(std::ceil(log_vmin));
    if (minor_subs_ && numdec > 10) {
        return {}; // subs='auto': no minor ticks over huge ranges
    }
    int stride = numdec / numticks + 1;
    if (stride >= numdec) { // never leave an axis with a single visible decade
        stride = std::max(1, numdec - 1);
    }
    if (minor_subs_ && stride != 1) {
        return {}; // the majors skip decades: minors would sit between the wrong ones
    }
    std::vector<double> ticks;
    const int d0 = static_cast<int>(std::floor(log_vmin)) - stride;
    const int d1 = static_cast<int>(std::ceil(log_vmax)) + 2 * stride;
    for (int d = d0; d < d1; d += stride) {
        const double decade = std::pow(10.0, d);
        if (!minor_subs_) {
            ticks.push_back(decade);
            continue;
        }
        for (int sub = 2; sub < 10; ++sub) {
            ticks.push_back(sub * decade);
        }
    }
    if (minor_subs_) {
        const auto visible = std::count_if(ticks.begin(), ticks.end(),
                                           [&](double t) { return vmin <= t && t <= vmax; });
        if (visible <= 1) { // sub-decade view: linear spacing (AutoLocator)
            return MaxNLocator{}.tick_values(vmin, vmax);
        }
    }
    return ticks;
}

std::pair<double, double> LogLocator::nonsingular(double v0, double v1) const {
    // Port of LogLocator.nonsingular: fall back to a decade around the data.
    if (!std::isfinite(v0) || !std::isfinite(v1)) {
        return {1.0, 10.0};
    }
    if (v1 < v0) {
        std::swap(v0, v1);
    }
    if (v1 <= 0.0) {
        return {1.0, 10.0};
    }
    if (v0 <= 0.0) {
        v0 = minpos_ > 0.0 && std::isfinite(minpos_) ? minpos_ : v1 / 10.0;
    }
    if (v0 == v1) {
        return {decade_less(v0), decade_greater(v1)};
    }
    return {v0, v1};
}

// Port of LogFormatter.set_locs + LogFormatterSciNotation.__call__ (base 10,
// labelOnlyBase=False, minor_thresholds=(1, 0.4)).
std::vector<std::string> LogFormatter::format_ticks(std::span<const double> locs, double view_vmin,
                                                    double view_vmax) const {
    const auto [lo, hi] = std::minmax(view_vmin, view_vmax);
    // Decades spanned by the view decide which coefficients carry a label.
    const double numdec =
        lo > 0.0 ? log_base10(hi) - log_base10(lo) : std::numeric_limits<double>::infinity();
    const auto labeled = [numdec](double coeff) {
        if (coeff == 1.0) {
            return true;
        }
        if (numdec > 1.0) {
            return false;
        }
        // round(geomspace(1, 10, 6)) for up to a decade, everything below 0.4
        return numdec <= 0.4 || coeff == 2.0 || coeff == 3.0 || coeff == 4.0 || coeff == 6.0 ||
               coeff == 10.0;
    };

    std::vector<std::string> out;
    out.reserve(locs.size());
    for (const double v : locs) {
        if (v == 0.0) {
            out.emplace_back("$\\mathdefault{0}$");
            continue;
        }
        if (!std::isfinite(v)) {
            out.emplace_back();
            continue;
        }
        const double fx = log_base10(std::abs(v));
        const bool is_decade = is_close_to_int(fx);
        const double exponent = is_decade ? std::nearbyint(fx) : std::floor(fx);
        double coeff = std::pow(10.0, fx - exponent);
        if (!labeled(std::nearbyint(coeff))) {
            out.emplace_back();
            continue;
        }
        std::string s = v < 0.0 ? "$\\mathdefault{-" : "$\\mathdefault{";
        if (!is_decade) {
            if (is_close_to_int(coeff)) {
                coeff = std::nearbyint(coeff);
            }
            s += detail::fmt_trim(coeff, 5) + "\\times"; // %g of a value in [1, 10)
        }
        s += "10^{" + std::to_string(static_cast<int>(exponent)) + "}}$";
        out.push_back(std::move(s));
    }
    return out;
}

// Port of AutoMinorLocator.__call__ (ndivs 'auto').
std::vector<double> AutoMinorLocator::tick_values(double vmin, double vmax) const {
    std::vector<double> majors = major_->tick_values(vmin, vmax);
    std::sort(majors.begin(), majors.end());
    majors.erase(std::unique(majors.begin(), majors.end()), majors.end());
    if (majors.size() < 2) {
        return {};
    }
    const double majorstep = majors[1] - majors[0];
    const double log_step = std::log10(majorstep);
    const double mantissa = std::pow(10.0, log_step - std::floor(log_step));
    const auto is_close = [mantissa](double b) { // np.isclose defaults
        return std::abs(mantissa - b) <= 1e-8 + 1e-5 * b;
    };
    const int ndivs = is_close(1.0) || is_close(2.5) || is_close(5.0) || is_close(10.0) ? 5 : 4;
    const double step = majorstep / ndivs;

    if (vmax < vmin) {
        std::swap(vmin, vmax);
    }
    // Rounded, not ceil/floor: (v - t0) / step is inexact, so a tick on the view
    // edge must stay in for the Axis' tolerant trim to decide.
    const double t0 = majors[0];
    const double tmin = std::nearbyint((vmin - t0) / step);
    const double tmax = std::nearbyint((vmax - t0) / step);
    if (!(tmax - tmin <= 1e6)) { // majors far too close together for this view
        return {};
    }
    std::vector<double> out;
    for (double i = tmin; i <= tmax; i += 1.0) {
        out.push_back(i * step + t0);
    }
    return out;
}

std::vector<std::string> ScalarFormatter::format_ticks(std::span<const double> locs,
                                                       double view_vmin, double view_vmax) const {
    std::vector<std::string> out;
    if (locs.empty()) {
        return out;
    }
    const double offset = compute_offset(locs, view_vmin, view_vmax);
    const int oom = order_of_magnitude(locs, offset, view_vmin, view_vmax);
    const int decimals = decimals_for(locs, offset, oom, view_vmin, view_vmax);
    const double scale = std::pow(10.0, oom);
    out.reserve(locs.size());
    for (const double v : locs) {
        double xp = (v - offset) / scale;
        if (std::abs(xp) < 1e-8) { // ScalarFormatter.__call__ zero snap
            xp = 0.0;
        }
        out.push_back(detail::fix_minus(detail::fmt_fixed(xp, decimals)));
    }
    return out;
}

std::string ScalarFormatter::offset_text(std::span<const double> locs, double view_vmin,
                                         double view_vmax) const {
    if (locs.empty()) {
        return {};
    }
    const double offset = compute_offset(locs, view_vmin, view_vmax);
    const int oom = order_of_magnitude(locs, offset, view_vmin, view_vmax);
    if (offset == 0.0 && oom == 0) {
        return {};
    }
    std::string s;
    if (oom != 0) {
        s += "1e" + std::to_string(oom);
    }
    if (offset != 0.0) {
        std::string off = sci_string(offset);
        if (offset > 0) {
            off = "+" + off;
        }
        s += off;
    }
    return detail::fix_minus(s);
}

} // namespace graphlib
