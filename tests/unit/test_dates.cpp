#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <limits>

#include "graphlib/dates.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"

#include "fixtures/fixtures.inc"

using namespace graphlib;
using Catch::Matchers::WithinAbs;

TEST_CASE("date2num/num2date round-trip on the 1970 epoch", "[dates]") {
    using namespace std::chrono;
    CHECK(dates::date2num(year_month_day{year{1970}, month{1}, day{1}}) == 0.0);
    CHECK(dates::date2num(year_month_day{year{2026}, month{7}, day{15}}) == 20649.0);
    const auto c = dates::num2date(20649.75); // 18:00
    CHECK(c.year == 2026);
    CHECK(c.month == 7);
    CHECK(c.day == 15);
    CHECK(c.hour == 18);
    CHECK(c.minute == 0);
}

TEST_CASE("date ticks/labels/offset match the matplotlib oracle", "[dates]") {
    const AutoDateLocator locator;
    const ConciseDateFormatter formatter;
    for (const auto& c : fixtures::date_ticks) {
        INFO("range [" << c.vmin << ", " << c.vmax << "]");
        const auto ticks = locator.tick_values(c.vmin, c.vmax);
        REQUIRE(ticks.size() == c.ticks.size());
        for (size_t i = 0; i < ticks.size(); ++i) {
            INFO("tick " << i);
            CHECK_THAT(ticks[i], WithinAbs(c.ticks[i], 1e-6));
        }
        const auto labels = formatter.format_ticks(ticks, c.vmin, c.vmax);
        REQUIRE(labels.size() == c.labels.size());
        for (size_t i = 0; i < labels.size(); ++i) {
            INFO("label " << i << " tick " << ticks[i]);
            CHECK(labels[i] == c.labels[i]);
        }
        CHECK(formatter.offset_text(ticks, c.vmin, c.vmax) == c.offset);
    }
}

TEST_CASE("num2date rounds like mpl: 1 us near the epoch, 20 us beyond 70 years", "[dates]") {
    const auto near = dates::num2date(19000.0 + 7.0 / 86400e6);
    CHECK(near.second == 7e-6);
    // 17:46:30, whose datenum is a hair below the exact second
    const auto far = dates::num2date(36308.0 + 63990.0 / 86400.0 - 4e-11);
    CHECK(far.hour == 17);
    CHECK(far.minute == 46);
    CHECK(far.second == 30.0);
}

TEST_CASE("AutoDateLocator::nonsingular matches the matplotlib oracle", "[dates]") {
    const AutoDateLocator locator;
    for (const auto& c : fixtures::singular_limits) {
        if (c.kind != "date") {
            continue;
        }
        INFO("[" << c.vmin << ", " << c.vmax << "]");
        const auto [lo, hi] = locator.nonsingular(c.vmin, c.vmax);
        CHECK(lo == c.lo);
        CHECK(hi == c.hi);
    }
}

TEST_CASE("a single date autoscales to about four years", "[dates]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.xaxis_date();
    ax.plot(std::vector<double>{19000.0}, std::vector<double>{1.0});
    const auto [x0, x1] = ax.get_xlim();
    CHECK_THAT(x0, WithinAbs(18197.0, 1e-9)); // mpl: 2 * 365 days plus the margin
    CHECK_THAT(x1, WithinAbs(19803.0, 1e-9));
}

TEST_CASE("xaxis_date keeps a panned view", "[dates]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.plot(std::vector<double>{19000.0}, std::vector<double>{1.0});
    ax.pan(50.0, 0.0, {640.0, 480.0});
    const auto view = ax.get_xlim();
    ax.xaxis_date();
    CHECK(ax.get_xlim() == view);
}

TEST_CASE("xaxis_date keeps ticks and labels chosen by the user", "[dates]") {
    Figure fig;
    auto axs = fig.subplots(1, 2);
    Axes& ticks = *axs[0][0];
    ticks.plot(std::vector<double>{19000.0}, std::vector<double>{1.0});
    ticks.set_xticks({18500.0, 19500.0}, {"start", "end"});
    ticks.xaxis_date();
    const auto kept = ticks.xaxis().compute_ticks(ticks);
    CHECK(kept.locs == std::vector<double>{18500.0, 19500.0});
    CHECK(kept.labels == std::vector<std::string>{"start", "end"});

    // Without labels of their own, chosen ticks are labeled as dates.
    Axes& dated = *axs[0][1];
    dated.plot(std::vector<double>{18628.0, 18993.0}, std::vector<double>{1.0, 2.0});
    dated.set_xticks({18628.0, 18993.0}); // 2021-01-01, 2022-01-01
    dated.xaxis_date();
    CHECK(dated.xaxis().compute_ticks(dated).labels == std::vector<std::string>{"2021", "2022"});
}

TEST_CASE("datenums outside years 1..9999 are rejected", "[dates]") {
    const AutoDateLocator locator;
    CHECK_THROWS_AS(locator.tick_values(1.7e9, 1.7e9 + 3e5), ValueError); // unix seconds
    CHECK_THROWS_AS(locator.tick_values(1e9, 2e9), ValueError);
    CHECK_THROWS_AS(locator.tick_values(1e19, 1.1e19), ValueError);
    CHECK_THROWS_AS(locator.tick_values(0.0, 2932897.0), ValueError); // 10000-01-01
    CHECK_THROWS_AS(dates::num2date(-719163.0), ValueError);          // the day before year 1
    CHECK_THROWS_AS(dates::num2date(std::numeric_limits<double>::quiet_NaN()), ValueError);
    CHECK(dates::num2date(-719162.0).year == 1);
    CHECK(dates::num2date(2932896.0).year == 9999);
}
