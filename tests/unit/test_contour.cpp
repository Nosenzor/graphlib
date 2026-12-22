// Contour tracing against contourpy's output, compared as sets of segments.
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "fixtures/figures.inc"
#include "graphlib/contour.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "unit/svg_probe.hpp"

using namespace graphlib;

namespace {
using Segment = std::array<double, 4>;

// Undirected, sorted, without the zero-length ones: the fixture's form.
std::vector<Segment> segments(const Path& path) {
    std::vector<Segment> out;
    const auto add = [&](Point a, Point b) {
        const auto round9 = [](double v) { return std::round(v * 1e9) / 1e9 + 0.0; };
        std::array<double, 2> p{round9(a.x), round9(a.y)};
        std::array<double, 2> q{round9(b.x), round9(b.y)};
        if (p == q) {
            return;
        }
        if (q < p) {
            std::swap(p, q);
        }
        out.push_back({p[0], p[1], q[0], q[1]});
    };
    Point start{};
    Point pen{};
    const auto& codes = path.codes();
    for (size_t i = 0; i < path.vertices().size(); ++i) {
        const Point p = path.vertices()[i];
        const PathCode code =
            codes.empty() ? (i == 0 ? PathCode::moveto : PathCode::lineto) : codes[i];
        if (code == PathCode::moveto) {
            start = p;
        } else {
            add(pen, code == PathCode::closepoly ? start : p);
        }
        pen = code == PathCode::closepoly ? start : p;
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool same(const std::vector<Segment>& a, const std::vector<Segment>& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](const Segment& s, const Segment& t) {
               for (size_t i = 0; i < 4; ++i) {
                   if (std::abs(s[i] - t[i]) > 1e-7) {
                       return false;
                   }
               }
               return true;
           });
}

std::vector<std::array<double, 2>> ring_starts(const Path& path) {
    std::vector<std::array<double, 2>> out;
    std::array<double, 2> start{};
    const auto round9 = [](double v) { return std::round(v * 1e9) / 1e9 + 0.0; };
    for (size_t i = 0; i < path.vertices().size(); ++i) {
        if (path.codes()[i] == PathCode::moveto) {
            start = {round9(path.vertices()[i].x), round9(path.vertices()[i].y)};
        } else if (path.codes()[i] == PathCode::closepoly) {
            out.push_back(start);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}
} // namespace

TEST_CASE("contour lines and bands match contourpy", "[contour][oracle]") {
    for (const auto& c : fixtures::contours) {
        DYNAMIC_SECTION(c.name << (c.filled ? " filled" : " lines")) {
            std::vector<double> x(static_cast<size_t>(c.cols));
            std::vector<double> y(c.z.size() / x.size());
            std::iota(x.begin(), x.end(), 0.0);
            std::iota(y.begin(), y.end(), 0.0);
            const detail::ContourGrid grid{x, y, c.z};
            double zmin = std::numeric_limits<double>::infinity();
            for (const double v : c.z) {
                zmin = std::fmin(zmin, v); // skips NaN
            }
            for (size_t i = 0; i < c.segments.size(); ++i) {
                CAPTURE(i, c.levels);
                // Like ContourSet::draw: the lowest band includes the data minimum.
                const double lower = i == 0 && c.levels[0] == zmin ? zmin - 1.0 : c.levels[i];
                const Path path = c.filled ? detail::contour_band(grid, lower, c.levels[i + 1])
                                           : detail::contour_lines(grid, c.levels[i]);
                const auto got = segments(path);
                CAPTURE(got, c.segments[i]);
                CHECK(same(got, c.segments[i]));
                if (!c.filled) {
                    CHECK(ring_starts(path) == c.ring_starts[i]);
                }
            }
        }
    }
}

TEST_CASE("contour validates levels like matplotlib", "[contour]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> g{0.0, 1.0};
    const std::vector<double> z{0.0, 1.0, 2.0, 3.0};
    const std::vector<double> decreasing{2.0, 1.0, 0.0};
    const std::vector<double> single{1.0};
    CHECK_THROWS_AS(ax.contourf(g, g, z, {.levels = decreasing}), ValueError);
    CHECK_THROWS_AS(ax.contour(g, g, z, {.levels = decreasing}), ValueError);
    CHECK_THROWS_AS(ax.contourf(g, g, z, {.levels = single}), ValueError);
    CHECK_NOTHROW(ax.contour(g, g, z, {.levels = single}));
}

TEST_CASE("contour keeps levels that the data never reaches", "[contour]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> g{0.0, 1.0};
    const std::vector<double> z{0.0, 1.0, 2.0, 3.0};
    const std::vector<double> levels{5.0, 6.0};
    CHECK(ax.contour(g, g, z, {.levels = levels}).levels == levels);
    CHECK_NOTHROW(svg_probe::render(fig));
}
