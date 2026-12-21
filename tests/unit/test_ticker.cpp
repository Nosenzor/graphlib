#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "graphlib/figure.hpp"
#include "graphlib/ticker.hpp"

#include "fixtures/fixtures.inc"

using namespace graphlib;

namespace {
bool close(double a, double b) {
    return std::abs(a - b) <= 1e-9 * std::max({1.0, std::abs(a), std::abs(b)});
}
} // namespace

TEST_CASE("MaxNLocator matches the matplotlib oracle (48 ranges)", "[ticker]") {
    for (const auto& c : fixtures::ticker_raw) {
        INFO("range [" << c.vmin << ", " << c.vmax << "] nbins=" << c.nbins);
        MaxNLocator::Params p;
        p.nbins = c.nbins; // -1 encodes 'auto' (no axis attached -> 9)
        const MaxNLocator loc{p};
        const auto got = loc.tick_values(c.vmin, c.vmax);
        REQUIRE(got.size() == c.ticks.size());
        for (size_t i = 0; i < got.size(); ++i) {
            INFO("tick " << i << ": got " << got[i] << " expected " << c.ticks[i]);
            CHECK(close(got[i], c.ticks[i]));
        }
    }
}

TEST_CASE("ScalarFormatter labels match the matplotlib oracle", "[ticker]") {
    const ScalarFormatter fmt;
    for (const auto& c : fixtures::axis_ticks) {
        INFO("view [" << c.vmin << ", " << c.vmax << "]");
        const auto labels = fmt.format_ticks(c.xticks, c.vmin, c.vmax);
        REQUIRE(labels.size() == c.xlabels.size());
        for (size_t i = 0; i < labels.size(); ++i) {
            INFO("loc " << c.xticks[i]);
            CHECK(labels[i] == c.xlabels[i]);
        }
    }
}

TEST_CASE("Locator::nonsingular expands degenerate ranges", "[ticker]") {
    const MaxNLocator loc;
    auto [a, b] = loc.nonsingular(2.0, 2.0);
    CHECK(a == 1.9);
    CHECK(b == 2.1);
    std::tie(a, b) = loc.nonsingular(0.0, 0.0);
    CHECK(a == -0.05);
    CHECK(b == 0.05);
    // non-finite input collapses to the expander interval
    std::tie(a, b) = loc.nonsingular(std::numeric_limits<double>::infinity(),
                                     -std::numeric_limits<double>::infinity());
    CHECK(a == -0.05);
    CHECK(b == 0.05);
}

TEST_CASE("FixedLocator and NullLocator", "[ticker]") {
    const FixedLocator fixed({1.0, 2.0, 3.0});
    CHECK(fixed.tick_values(0, 10) == std::vector<double>{1.0, 2.0, 3.0});
    const NullLocator null;
    CHECK(null.tick_values(0, 10).empty());
}

TEST_CASE("visible ticks and labels match the matplotlib oracle, all scales", "[ticker]") {
    for (const auto& c : fixtures::axis_pipeline) {
        INFO(c.scale << " " << c.axis << " [" << c.vmin << ", " << c.vmax << "] on " << c.w << "x"
                     << c.h << " in");
        Figure fig({.figsize = std::array<double, 2>{c.w, c.h}});
        Axes& ax = fig.add_subplot();
        const bool is_x = c.axis == "x";
        if (c.scale == "log") {
            is_x ? ax.set_xscale("log") : ax.set_yscale("log");
        } else if (c.scale == "date") {
            ax.xaxis_date();
        } else {
            ax.minorticks_on(); // before set_ticks: the minor locator must follow
        }
        if (!c.fixed.empty()) {
            is_x ? ax.set_xticks(c.fixed) : ax.set_yticks(c.fixed);
        }
        is_x ? ax.set_xlim(c.vmin, c.vmax) : ax.set_ylim(c.vmin, c.vmax);

        const Axis& axis = is_x ? ax.xaxis() : ax.yaxis();
        const double span = std::abs(c.vmax - c.vmin);
        const auto check_locs = [&](const std::vector<double>& got,
                                    const std::vector<double>& want) {
            REQUIRE(got.size() == want.size());
            for (size_t i = 0; i < got.size(); ++i) {
                INFO("tick " << i << ": got " << got[i] << " expected " << want[i]);
                CHECK(std::abs(got[i] - want[i]) <=
                      1e-9 * (c.scale == "log" ? std::abs(want[i]) : 1e3 * span));
            }
        };
        const std::vector<double> minor = axis.compute_minor_ticks(ax); // needs no major pass
        const Axis::TickData major = axis.compute_ticks(ax);
        check_locs(major.locs, c.major);
        CHECK(major.labels == c.major_labels);
        CHECK(major.offset_text == c.offset);
        check_locs(minor, c.minor);
        CHECK(axis.minor_tick_labels(ax, minor) == c.minor_labels);
    }
}
