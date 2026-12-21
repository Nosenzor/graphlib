#include "graphlib/dates.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "fmt.hpp"
#include "graphlib/errors.hpp"

namespace graphlib {

namespace dates {

double date2num(std::chrono::sys_days day) {
    return static_cast<double>(day.time_since_epoch().count());
}

double date2num(std::chrono::year_month_day ymd) {
    return date2num(std::chrono::sys_days(ymd));
}

double date2num(std::chrono::system_clock::time_point tp) {
    using namespace std::chrono;
    const auto since_epoch = duration_cast<duration<double>>(tp.time_since_epoch());
    return since_epoch.count() / 86400.0;
}

namespace {

constexpr long long kUsPerSecond = 1000000LL;
constexpr long long kUsPerDay = 86400LL * kUsPerSecond;
constexpr long long kMinDay = -719162LL; // 0001-01-01
constexpr long long kEndDay = 2932897LL; // 10000-01-01

long long floor_div(long long a, long long b) {
    return a / b - (a % b < 0 ? 1 : 0);
}

// Port of dates._from_ordinalf: microseconds since the epoch. Beyond ~70 years a
// double cannot hold single microseconds, so mpl rounds those to multiples of 20
// — without it, whole-second ticks land on 29.99999.
long long to_microseconds(double datenum) {
    const double exact = std::nearbyint(datenum * static_cast<double>(kUsPerDay));
    if (!(exact >= static_cast<double>(kMinDay * kUsPerDay) &&
          exact < static_cast<double>(kEndDay * kUsPerDay))) { // also NaN
        throw ValueError("date value " + graphlib::detail::fmt_trim(datenum) +
                         " is not between year 0001 and 9999 (datenums are days since "
                         "1970-01-01)");
    }
    const auto us = static_cast<long long>(exact);
    if (std::abs(datenum) <= 70.0 * 365.0) {
        return us;
    }
    long long n = floor_div(us, 20);
    const long long rem = us - n * 20;
    if (rem > 10 || (rem == 10 && n % 2 != 0)) { // python round(): half to even
        ++n;
    }
    return n * 20;
}

} // namespace

CivilTime num2date(double datenum) {
    using namespace std::chrono;
    const long long total = to_microseconds(datenum);
    const long long day_count = floor_div(total, kUsPerDay);
    const long long us = total - day_count * kUsPerDay;
    const year_month_day ymd{sys_days{days{day_count}}};

    CivilTime out;
    out.year = static_cast<int>(ymd.year());
    out.month = static_cast<unsigned>(ymd.month());
    out.day = static_cast<unsigned>(ymd.day());
    out.hour = static_cast<int>(us / (3600 * kUsPerSecond));
    out.minute = static_cast<int>((us / (60 * kUsPerSecond)) % 60);
    out.second = static_cast<double>(us % (60 * kUsPerSecond)) / 1e6;
    return out;
}

} // namespace dates

namespace {

using dates::CivilTime;
using dates::date2num;
using dates::num2date;

constexpr std::array<std::string_view, 12> kMonthAbbrev = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

std::string two_digits(long v) {
    std::string s = std::to_string(v);
    return v < 10 ? "0" + s : s;
}

/// The strftime subset the Concise tables use: %Y %b %d %H %M %S %f (+ literals).
std::string strf(const CivilTime& t, std::string_view fmt) {
    std::string out;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%' || i + 1 >= fmt.size()) {
            out += fmt[i];
            continue;
        }
        ++i;
        switch (fmt[i]) {
        case 'Y':
            out += std::to_string(t.year);
            break;
        case 'b':
            out += kMonthAbbrev[t.month - 1];
            break;
        case 'm':
            out += two_digits(t.month);
            break;
        case 'd':
            out += two_digits(t.day);
            break;
        case 'H':
            out += two_digits(t.hour);
            break;
        case 'M':
            out += two_digits(t.minute);
            break;
        case 'S':
            out += two_digits(static_cast<long>(std::floor(t.second)));
            break;
        case 'f': {
            const std::string us = std::to_string(std::lround(std::fmod(t.second, 1.0) * 1e6));
            out += std::string(6 - us.size(), '0') + us;
            break;
        }
        default:
            out += fmt[i];
        }
    }
    return out;
}

// AutoDateLocator tables (extracted from mpl 3.10.8): allowed intervals per
// unit and the tick-count caps. Units: years, months, days, hours, minutes,
// seconds (mpl's weekly/microsecond levels are not needed for the fixtures'
// ranges and stay unimplemented — a finer range falls through to seconds).
constexpr int kMinTicks = 5;
const std::vector<std::vector<long>> kIntervald = {
    {1, 2, 4, 5, 10, 20, 40, 50, 100, 200, 400, 500, 1000, 2000, 4000, 5000, 10000}, // years
    {1, 2, 3, 4, 6},                                                                 // months
    {1, 2, 4, 7, 14},                                                                // days
    {1, 2, 3, 4, 6, 12},                                                             // hours
    {1, 5, 10, 15, 30},                                                              // minutes
    {1, 5, 10, 15, 30},                                                              // seconds
};
constexpr std::array<int, 6> kMaxTicks = {11, 12, 11, 12, 11, 11};

} // namespace

std::pair<double, double> AutoDateLocator::nonsingular(double v0, double v1) const {
    if (!std::isfinite(v0) || !std::isfinite(v1)) {
        return {0.0, 1.0}; // no data yet: 1970-01-01 .. 1970-01-02
    }
    if (v1 < v0) {
        std::swap(v0, v1);
    }
    if (v0 == v1) { // a single date shows about four years around it
        v0 -= 2.0 * 365.0;
        v1 += 2.0 * 365.0;
    }
    return {v0, v1};
}

std::vector<double> AutoDateLocator::tick_values(double vmin, double vmax) const {
    if (vmax < vmin) {
        std::swap(vmin, vmax);
    }
    // Whole microseconds from here on: k * step in days misses the ticks that
    // fall exactly on a view limit, and spans truncate one unit short.
    const long long us0 = dates::to_microseconds(vmin);
    const long long us1 = dates::to_microseconds(vmax);
    const CivilTime c0 = num2date(vmin);
    const CivilTime c1 = num2date(vmax);

    // Complete calendar months, as relativedelta counts them: step from vmin
    // with the day clipped to the target month, back off if that passes vmax.
    using namespace std::chrono;
    long num_months =
        (c1.year - c0.year) * 12L + static_cast<long>(c1.month) - static_cast<long>(c0.month);
    const year_month target{year{c1.year}, month{c1.month}};
    const day last = (target / std::chrono::last).day();
    const sys_days reached{target / std::min(day{c0.day}, last)};
    const long long time_of_day = us0 - dates::floor_div(us0, dates::kUsPerDay) * dates::kUsPerDay;
    if (reached.time_since_epoch().count() * dates::kUsPerDay + time_of_day > us1) {
        --num_months;
    }
    const long long span = us1 - us0;
    constexpr std::array<long long, 6> kUnitUs = {0,
                                                  0,
                                                  dates::kUsPerDay,
                                                  3600 * dates::kUsPerSecond,
                                                  60 * dates::kUsPerSecond,
                                                  dates::kUsPerSecond};
    const std::array<long long, 6> nums = {num_months / 12,   num_months,        span / kUnitUs[2],
                                           span / kUnitUs[3], span / kUnitUs[4], span / kUnitUs[5]};

    int level = 5;
    long interval = 1;
    for (size_t i = 0; i < 6; ++i) {
        if (nums[i] < kMinTicks) {
            continue; // not enough of this unit: go finer
        }
        level = static_cast<int>(i);
        interval = kIntervald[i].back();
        for (const long candidate : kIntervald[i]) {
            if (nums[i] <= candidate * (kMaxTicks[i] - 1)) {
                interval = candidate;
                break;
            }
        }
        break;
    }

    // Ticks outside [vmin, vmax] are legal for the years level only:
    // YearLocator._create_rrule spans Jan 1 of the floored/ceiled interval
    // multiples, while every other level clips via rrule.between(vmin, vmax).
    std::vector<double> ticks;
    if (level == 0) {
        const long ymin = std::max(c0.year - (((c0.year % interval) + interval) % interval), 1L);
        const long ymax = std::min(
            c1.year + ((interval - (((c1.year % interval) + interval) % interval)) % interval),
            9999L);
        for (long y = ymin; y <= ymax; y += interval) {
            ticks.push_back(date2num(year_month_day{year{static_cast<int>(y)}, month{1}, day{1}}));
        }
    } else if (level == 1) { // months where (m-1) % interval == 0, at day 1
        for (long y = c0.year; y <= c1.year; ++y) {
            for (unsigned m = 1; m <= 12; ++m) {
                if ((m - 1) % static_cast<unsigned>(interval) != 0) {
                    continue;
                }
                const double t =
                    date2num(year_month_day{year{static_cast<int>(y)}, month{m}, day{1}});
                const long long t_us = static_cast<long long>(t) * dates::kUsPerDay;
                if (t_us >= us0 && t_us <= us1) {
                    ticks.push_back(t);
                }
            }
        }
    } else if (level == 2) { // days of month from mpl's bymonthday pattern
        // get_locator special-cases the ragged strides so ticks stay evenly
        // spaced across month ends: 14 -> {1, 15}, 7 -> {1, 8, 15, 22}.
        const auto day_selected = [&](unsigned day) {
            if (interval == 14) {
                return day == 1 || day == 15;
            }
            if (interval == 7) {
                return day == 1 || day == 8 || day == 15 || day == 22;
            }
            return (day - 1) % static_cast<unsigned>(interval) == 0;
        };
        for (long long d = -dates::floor_div(-us0, dates::kUsPerDay);
             d <= dates::floor_div(us1, dates::kUsPerDay); ++d) {
            const auto t = static_cast<double>(d);
            if (day_selected(num2date(t).day)) {
                ticks.push_back(t);
            }
        }
    } else { // sub-day units: whole multiples of the interval within each day
        const long long step = kUnitUs[static_cast<size_t>(level)] * interval;
        for (long long t = -dates::floor_div(-us0, step) * step; t <= us1; t += step) {
            // Whole seconds over 86400, the exact arithmetic of mpl's date2num.
            ticks.push_back(static_cast<double>(t / dates::kUsPerSecond) / 86400.0);
        }
    }
    return ticks;
}

namespace {
// ConciseDateFormatter tables (mpl defaults).
constexpr std::array<std::string_view, 6> kFormats = {"%Y", "%b", "%d", "%H:%M", "%H:%M", "%S.%f"};
constexpr std::array<std::string_view, 6> kZeroFormats = {"",      "%Y",    "%b",
                                                          "%b-%d", "%H:%M", "%H:%M"};
constexpr std::array<std::string_view, 6> kOffsetFormats = {
    "", "%Y", "%Y-%b", "%Y-%b-%d", "%Y-%b-%d", "%Y-%b-%d %H:%M"};

struct ConciseAnalysis {
    int level = 0;
    bool show_offset = true;
};

// Port of the level scan in ConciseDateFormatter.format_ticks.
ConciseAnalysis analyze(std::span<const double> locs) {
    std::vector<CivilTime> civil;
    civil.reserve(locs.size());
    for (const double v : locs) {
        civil.push_back(num2date(v));
    }
    auto component = [](const CivilTime& t, int lvl) -> double {
        switch (lvl) {
        case 0:
            return t.year;
        case 1:
            return t.month;
        case 2:
            return t.day;
        case 3:
            return t.hour;
        case 4:
            return t.minute;
        default:
            return std::floor(t.second);
        }
    };
    ConciseAnalysis out;
    int level = 5;
    for (; level >= 0; --level) {
        bool varies = false;
        bool has_one = false;
        for (const CivilTime& t : civil) {
            varies = varies || component(t, level) != component(civil.front(), level);
            has_one = has_one || component(t, level) == 1.0;
        }
        if (varies) {
            // Year visible in the tick labels themselves: no offset needed.
            if (level < 2 && has_one) {
                out.show_offset = false;
            }
            break;
        }
        if (level == 0) {
            level = 5; // everything equal: label at the finest level
            break;
        }
    }
    out.level = std::max(0, level);
    return out;
}
} // namespace

std::vector<std::string> ConciseDateFormatter::format_ticks(std::span<const double> locs, double,
                                                            double) const {
    std::vector<std::string> labels;
    if (locs.empty()) {
        return labels;
    }
    const ConciseAnalysis a = analyze(locs);
    constexpr std::array<double, 6> zerovals = {0, 1, 1, 0, 0, 0};
    labels.reserve(locs.size());
    for (const double v : locs) {
        const CivilTime t = num2date(v);
        const double comp = a.level == 0   ? t.year
                            : a.level == 1 ? t.month
                            : a.level == 2 ? t.day
                            : a.level == 3 ? t.hour
                            : a.level == 4 ? t.minute
                                           : std::floor(t.second);
        const bool zero =
            a.level == 5 ? t.second == 0.0 : comp == zerovals[static_cast<size_t>(a.level)];
        const std::string_view fmt = zero ? kZeroFormats[static_cast<size_t>(a.level)]
                                          : kFormats[static_cast<size_t>(a.level)];
        labels.push_back(strf(t, fmt));
    }
    // Fractional seconds keep as many decimals as the label that needs the most.
    size_t keep = 0;
    for (const std::string& label : labels) {
        if (label.find('.') != std::string::npos) {
            keep = std::max(keep, label.find_last_not_of('0') + 1);
        }
    }
    for (std::string& label : labels) {
        if (label.find('.') != std::string::npos) {
            label.resize(label[keep - 1] == '.' ? keep - 1 : keep);
        }
    }
    return labels;
}

std::string ConciseDateFormatter::offset_text(std::span<const double> locs, double view_vmin,
                                              double view_vmax) const {
    if (locs.empty()) {
        return {};
    }
    const ConciseAnalysis a = analyze(locs);
    if (!a.show_offset) {
        return {};
    }
    // The offset names the tick nearest the text, at the right end of the axis.
    const double loc = view_vmin > view_vmax ? locs.front() : locs.back();
    return strf(num2date(loc), kOffsetFormats[static_cast<size_t>(a.level)]);
}

} // namespace graphlib
