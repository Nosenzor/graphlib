// What each plotting method creates: geometry, colors, widths and draw order.
// Expected values were read off the same calls in matplotlib 3.10.8.
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "unit/svg_probe.hpp"

using namespace graphlib;
using Catch::Matchers::WithinAbs;
using svg_probe::count;
using svg_probe::render;
using V = std::vector<double>;

namespace {
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
const V kUnit{0.0, 1.0};

Color c(std::string_view spec) {
    return to_color(spec);
}

std::vector<std::string> labels(const Legend& legend) {
    std::vector<std::string> out;
    for (const auto& e : legend.entries) {
        out.push_back(e.label);
    }
    return out;
}
} // namespace

TEST_CASE("lines and patches take colors from separate cycles", "[cycle]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    CHECK(ax.plot(kUnit, kUnit).color == c("C0"));
    CHECK(ax.bar(kUnit, kUnit)[0]->facecolor == c("C0"));
    CHECK(ax.hist(kUnit).patches[0]->facecolor == c("C1")); // hist follows the lines
    CHECK(ax.fill_between(kUnit, kUnit).facecolor == c("C1"));
    CHECK(ax.scatter(kUnit, kUnit).facecolor == c("C2"));
    CHECK(ax.axhspan(0, 1).facecolor == c("C0")); // spans use patch.facecolor
    CHECK(ax.axvspan(0, 1).facecolor == c("C0"));
    CHECK(ax.plot(kUnit, kUnit).color == c("C2"));
    ax.scatter(kUnit, kUnit, {.c_array = kUnit}); // mapped colors leave the cycle alone
    CHECK(ax.scatter(kUnit, kUnit).facecolor == c("C3"));
}

TEST_CASE("alpha replaces the alpha of a color but keeps 'none' invisible", "[alpha]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.set_axis_off();
    ax.plot(kUnit, kUnit, "o", {.markerfacecolor = "none", .alpha = 0.5});
    ax.scatter(kUnit, kUnit, {.alpha = 0.5, .edgecolors = "none"});
    ax.plot(kUnit, kUnit, {.color = "none", .alpha = 0.5});
    std::string svg = render(fig);
    CHECK(count(svg, "#000000") == 0);

    Figure bars;
    Axes& bx = bars.add_subplot();
    bx.set_axis_off();
    bx.bar(V{0.0}, V{1.0}, {.color = "#ff000040", .alpha = 0.5});
    svg = render(bars);
    CHECK(count(svg, "fill-opacity=\"0.5\"") == 1); // replaced, not multiplied
}

TEST_CASE("scatter maps c_array like matplotlib's Normalize", "[scatter][norm]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const V xy{0.0, 1.0, 2.0};
    const auto colors_of = [&](const V& values, std::optional<double> vmin = {},
                               std::optional<double> vmax = {}) {
        std::vector<std::string> out;
        for (const Color& col :
             ax.scatter(xy, xy, {.c_array = values, .vmin = vmin, .vmax = vmax}).facecolors) {
            out.push_back(col.a == 0.0 ? "none" : to_hex(col));
        }
        return out;
    };
    using S = std::vector<std::string>;
    CHECK(colors_of({5, 5, 5}) == S{"#440154", "#440154", "#440154"});
    CHECK(colors_of({kNan, 5, 6}) == S{"none", "#440154", "#fde725"});
    CHECK(colors_of({kInf, 5, 6}) == S{"none", "#440154", "#fde725"});
    CHECK(colors_of({0, 1, 2}, 1.0, 2.0) == S{"#440154", "#440154", "#fde725"});
    CHECK_THROWS_AS(ax.scatter(xy, xy, {.c_array = kUnit}), ValueError);
}

TEST_CASE("scatter outlines follow the marker kind", "[scatter]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    CHECK(ax.scatter(kUnit, kUnit).linewidth == 1.0);
    CHECK(ax.scatter(kUnit, kUnit, {.marker = "x"}).linewidth == 1.5); // lines.linewidth
    CHECK(ax.scatter(kUnit, kUnit, {.marker = "x", .linewidths = 3.0}).linewidth == 3.0);
}

TEST_CASE("marker='none' means no marker", "[plot]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    for (const char* none : {"none", "None", " "}) {
        CHECK(ax.plot(kUnit, kUnit, {.marker = none}).marker == nullptr);
    }
    CHECK_THROWS_AS(ax.plot(kUnit, kUnit, {.marker = "bogus"}), ValueError);
}

TEST_CASE("line options reach the artist", "[plot]") {
    Figure fig;
    Line2D& l = fig.add_subplot().plot(kUnit, kUnit,
                                       {.color = "red",
                                        .linewidth = 4.0,
                                        .linestyle = "--",
                                        .marker = "s",
                                        .markersize = 9.0,
                                        .markerfacecolor = "blue",
                                        .markeredgecolor = "green",
                                        .markeredgewidth = 2.5,
                                        .zorder = 7.0});
    CHECK(l.color == c("red"));
    CHECK(l.linewidth == 4.0);
    CHECK(l.marker->name == "s");
    CHECK(l.markersize == 9.0);
    CHECK(l.markerfacecolor == c("blue"));
    CHECK(l.markeredgecolor == c("green"));
    CHECK(l.markeredgewidth == 2.5);
    CHECK(l.zorder == 7.0);
    CHECK(count(render(fig), "stroke=\"#ff0000\"") == 1);
    l.visible = false;
    CHECK(count(render(fig), "stroke=\"#ff0000\"") == 0);
}

TEST_CASE("text and legend options reach the drawing", "[text][legend]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.text(0.5, 0.5, "x", {.color = "red"});
    CHECK(count(render(fig), "fill=\"#ff0000\"") == 1);

    ax.plot(kUnit, kUnit, {.label = "a label"});
    const auto legend_svg = [&](double fontsize) {
        ax.legend({.fontsize = fontsize});
        const std::string svg = render(fig);
        return svg.substr(svg.find("id=\"legend_1\""));
    };
    CHECK(legend_svg(8.0) != legend_svg(16.0));
}

TEST_CASE("minorticks_on serves both axes", "[ticks]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const auto ticks = [&] { return count(render(fig), "<path"); };
    const int before = ticks();
    ax.minorticks_on();
    // Majors every 0.2 on both axes: 5 intervals of 4 (mpl: 0.2 -> 4 parts).
    CHECK(ticks() == before + 2 * 5 * 3);
}

TEST_CASE("step draws the staircase, with markers only at the data", "[step]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.set_axis_off();
    ax.step(V{0, 1, 2}, V{0, 1, 0.5}, "o-");
    const std::string svg = render(fig);
    CHECK(count(svg, "<use") == 3);
}

TEST_CASE("errorbar matches the ErrorbarContainer layout", "[errorbar]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const V half{0.5};
    const V each{0.1, 0.2};
    const auto r = ax.errorbar(kUnit, V{1.0, 2.0},
                               {.yerr = half, .xerr = each, .capsize = 3.0, .linewidth = 4.0});
    REQUIRE(r.line != nullptr);
    CHECK(r.line->zorder == 2.1); // above its bars
    CHECK(r.barlines.size() == 2);
    CHECK(r.caplines.size() == 4);
    for (const Line2D* bar : r.barlines) {
        CHECK(bar->zorder == 2.0);
        CHECK(bar->linewidth == 4.0); // elinewidth defaults to linewidth
        CHECK(bar->color == r.line->color);
    }
    for (const Line2D* cap : r.caplines) {
        CHECK(cap->markersize == 6.0); // 2 x capsize
        CHECK(cap->markeredgewidth == 1.0);
    }

    const auto bars_only = ax.errorbar(kUnit, kUnit, {.yerr = half, .fmt = "none"});
    CHECK(bars_only.line == nullptr);
    REQUIRE(bars_only.barlines.size() == 1);
    CHECK(bars_only.barlines[0]->color.a == 1.0);

    const V negative{-1.0};
    const V three{1.0, 1.0, 1.0};
    CHECK_THROWS_AS(ax.errorbar(kUnit, kUnit, {.yerr = negative}), ValueError);
    CHECK_THROWS_AS(ax.errorbar(kUnit, kUnit, {.yerr = three}), ValueError);
}

TEST_CASE("bar and barh geometry", "[bar]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const auto v = ax.bar(V{1.0}, V{3.0}, {.width = 0.5, .bottom = 2.0});
    CHECK(v[0]->x == 0.75);
    CHECK(v[0]->y == 2.0);
    CHECK(v[0]->width == 0.5);
    CHECK(v[0]->height == 3.0);
    const auto h = ax.barh(V{1.0}, V{3.0}, {.width = 0.5, .bottom = 2.0});
    CHECK(h[0]->x == 2.0);
    CHECK(h[0]->y == 0.75);
    CHECK(h[0]->width == 3.0);
    CHECK(h[0]->height == 0.5);
}

TEST_CASE("a refused first bar() leaves the categories usable", "[bar]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    CHECK_THROWS_AS(ax.bar({"a", "b"}, kUnit, {.color = "blurple"}), ValueError);
    ax.bar({"a", "b"}, kUnit);
    CHECK(ax.xaxis().compute_ticks(ax).labels == std::vector<std::string>{"a", "b"});
}

TEST_CASE("categorical bars reuse positions by label", "[bar]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.bar({"a", "b", "c"}, V{1, 2, 3});
    const auto second = ax.bar({"b", "d"}, V{5, 6});
    CHECK_THAT(second[0]->x + second[0]->width / 2, WithinAbs(1.0, 1e-12));
    CHECK_THAT(second[1]->x + second[1]->width / 2, WithinAbs(3.0, 1e-12));
    CHECK(ax.xaxis().compute_ticks(ax).labels == std::vector<std::string>{"a", "b", "c", "d"});
}

TEST_CASE("hist handles NaN, rejects what np.histogram rejects", "[hist]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    CHECK(ax.hist(V{kNan, 1, 2, 2, 3, 3, 3}).counts == V{1, 0, 0, 0, 0, 2, 0, 0, 0, 3});
    // np.linspace edges: 3.9 and 4.0 share the last bin with 4.2
    CHECK(ax.hist(V{4.2, 1.2, 3.9, 4.0}).counts == V{1, 0, 0, 0, 0, 0, 0, 0, 0, 3});
    const V edges{0.0, 1.0, 4.0};
    CHECK(ax.hist(V{0.5, 1.0, 4.0, 9.0}, {.edges = edges}).counts == V{1, 2});
    const auto empty = ax.hist(V{});
    CHECK(empty.counts == V(10, 0.0));
    CHECK(empty.edges.front() == 0.0);
    CHECK(empty.edges.back() == 1.0);
    const V decreasing{3.0, 2.0, 1.0};
    CHECK_THROWS_AS(ax.hist(V{1.0, 2.0}, {.edges = decreasing}), ValueError);
    CHECK_THROWS_AS(ax.hist(V{1.0, kInf}), ValueError);
    CHECK_THROWS_AS(ax.hist(V{1.0, 2.0}, {.bins = 0}), ValueError);
}

TEST_CASE("fill_between splits at NaN and honors y2", "[fill]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.set_axis_off();
    const Polygon& poly = ax.fill_between(V{0, 1, 2, 3, 4}, V{1, 2, kNan, 3, 4});
    const Path path = poly.get_path();
    int rings = 0;
    for (size_t i = 0; i < path.vertices().size(); ++i) {
        rings += path.code_at(i) == PathCode::moveto ? 1 : 0;
        CHECK(std::isfinite(path.vertices()[i].y));
        CHECK_FALSE((path.vertices()[i].x > 1.0 && path.vertices()[i].x < 3.0));
    }
    CHECK(rings == 2);

    const Polygon& band = ax.fill_between(V{0, 1}, V{3, 4}, V{1, 2});
    REQUIRE(band.points.size() == 4);
    CHECK(band.points[2].y == 2.0); // back along y2
    CHECK(band.points[3].y == 1.0);
}

TEST_CASE("NaN and huge values never reach the output", "[nan]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.bar(V{0, 1, 2}, V{1, kNan, 3});
    ax.fill_between(V{0, 1, 2}, V{1, kNan, 3});
    ax.scatter(V{0, kNan, 2}, V{0, 1, kInf});
    ax.text(1.0, kNan, "lost");
    ax.plot(V{0, 1, 2}, V{0, 1e65, 0}, "o-");
    ax.set_ylim(0.0, 1.0);
    const std::string svg = render(fig);
    CHECK(count(svg, "nan") == 0);
    CHECK(count(svg, "inf") == 0);
    // The unfilled line is clipped and its far marker dropped.
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    for (auto it = svg.begin(); it != svg.end();) {
        it = std::find_if(it, svg.end(), is_digit);
        const auto end = std::find_if_not(it, svg.end(), is_digit);
        CHECK(end - it < 13);
        it = end;
    }
}

TEST_CASE("alpha outside 0..1 is refused by every plotting method", "[alpha]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const V x{0, 1, 2};
    const V z{1, 2, 3, 4};
    const V grid{0, 1};
    for (const double a : {-0.5, 1.5, kNan}) {
        CAPTURE(a);
        CHECK_THROWS_AS(ax.plot(x, x, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.scatter(x, x, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.bar(x, x, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.barh(x, x, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.hist(x, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.fill_between(x, x, {}, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.axhspan(0, 1, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.errorbar(x, x, {.yerr = x, .alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.errorbar(x, x, {.yerr = x, .fmt = "none", .alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.imshow(z, 2, 2, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.pcolormesh(x, x, z, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.contour(grid, grid, z, {.alpha = a}), ValueError);
        CHECK_THROWS_AS(ax.legend({.framealpha = a}), ValueError);
    }
    CHECK_NOTHROW(ax.plot(x, x, {.alpha = 0.0}));
    CHECK_NOTHROW(ax.plot(x, x, {.alpha = 1.0}));
}

TEST_CASE("pcolormesh refuses non-finite edges", "[pcolormesh]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const V edges{0, 1, 2};
    const V z{1, 2, 3, 4};
    CHECK_THROWS_AS(ax.pcolormesh(V{kNan, 1, 2}, edges, z), ValueError);
    CHECK_THROWS_AS(ax.pcolormesh(edges, V{0, 1, kInf}, z), ValueError);
}

TEST_CASE("bars, fills and spans render on log axes", "[log]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.bar(V{0, 1}, V{1, 20});
    ax.axhspan(2, 10);
    ax.axhline(5);
    ax.fill_between(V{0, 1}, V{1, 20});
    ax.set_yscale("log");
    const Size canvas{460.8, 345.6};
    const Bbox box = ax.bbox_pixels(canvas);
    // A zero baseline is clipped far below the axes instead of becoming -inf.
    CHECK(ax.scale_point({0.0, 0.0}).y == -1000.0);
    const Point top = ax.trans_data(canvas).apply(ax.scale_point({1.0, 20.0}));
    CHECK(top.y > box.y0());
    CHECK(top.y < box.y1());
    const std::string svg = render(fig);
    CHECK(count(svg, "nan") == 0);
    CHECK(count(svg, "inf") == 0);
}

TEST_CASE("pie has no frame but keeps its axes", "[pie]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.pie(V{1, 3});
    const std::string svg = render(fig);
    CHECK(count(svg, "id=\"spines_") == 0);
    CHECK(count(svg, "fill=\"#ffffff\"") == 1); // the figure's background alone
    CHECK(ax.xaxis().compute_ticks(ax).locs.empty());
}

// LineCollections in mpl: butt caps, also in their legend handle.
TEST_CASE("error bars, hlines and vlines end at their value", "[errorbar]") {
    const V err{0.1, 0.1};
    const auto projecting = [](const auto& draw) {
        Figure fig;
        draw(fig.add_subplot());
        return count(render(fig), "stroke-linecap=\"square\"");
    };
    const int empty = projecting([](Axes&) {});
    CHECK(projecting([](Axes& ax) { ax.plot(kUnit, kUnit); }) == empty + 1);
    CHECK(projecting([&](Axes& ax) {
              ax.errorbar(kUnit, kUnit, {.yerr = err, .xerr = err, .fmt = "none"});
              ax.hlines(kUnit, 0, 1, {.label = "h"});
              ax.vlines(kUnit, 0, 1, {.label = "v"});
              ax.legend();
          }) == empty);
}

// mpl 3.10.8 gives limits in log10 units when the axis is log already (D28).
TEST_CASE("hlines and vlines autoscale the same before and after set_xscale", "[log]") {
    Figure fig;
    auto axs = fig.subplots(1, 2);
    const V at{5000, 6e7};
    axs[0][0]->vlines(at, 1, 2);
    axs[0][0]->set_xscale("log");
    axs[0][1]->set_xscale("log");
    axs[0][1]->vlines(at, 1, 2);
    CHECK(axs[0][0]->get_xlim() == axs[0][1]->get_xlim());
}

TEST_CASE("pie labels, start angle and validation", "[pie]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const auto r = ax.pie(V{1, 3}, {.labels = {"a", "b"}, .startangle = 90.0});
    REQUIRE(r.wedges.size() == 2);
    CHECK(r.wedges[0]->theta1 == 90.0);
    CHECK(r.wedges[0]->theta2 == 180.0);
    CHECK(r.wedges[1]->theta2 == 450.0);
    CHECK(r.wedges[0]->facecolor == c("C0"));
    CHECK(r.wedges[1]->facecolor == c("C1"));
    REQUIRE(r.texts.size() == 2);
    CHECK_THAT(r.texts[0]->position.x, WithinAbs(1.1 * std::cos(0.75 * std::numbers::pi), 1e-12));
    CHECK(labels(ax.legend()) == std::vector<std::string>{"a", "b"});
    CHECK_THROWS_AS(ax.pie(V{1.0, kNan}), ValueError);
    CHECK_THROWS_AS(ax.pie(V{1.0, -1.0}), ValueError);
}

TEST_CASE("reference lines and spans mix data and axes coordinates", "[spans]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.set_axis_off();
    ax.plot(V{0, 10}, V{0, 10}, {.linestyle = "none"});
    ax.axvline(5.0, 0.25, 0.75, {.color = "red"});
    // Default axes box: x 57.6..414.72, y 38.016..304.128 pt (y up), so x=5 is
    // the middle and the line covers the middle half of the height.
    const std::string svg = render(fig);
    CHECK(count(svg, "M 236.16 241.06 L 236.16 108") == 1);
}

TEST_CASE("legend collects artists first, containers after, and skips '_'", "[legend]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const V err{0.1};
    ax.bar(kUnit, kUnit, {.label = "bar"});
    ax.errorbar(kUnit, kUnit, {.yerr = err, .label = "err"});
    ax.plot(kUnit, kUnit, {.label = "_hidden"});
    ax.plot(kUnit, kUnit, {.alpha = 0.3, .label = "line"});
    ax.fill_between(kUnit, kUnit, {.alpha = 0.4, .label = "fill"});
    const Legend& legend = ax.legend();
    CHECK(labels(legend) == std::vector<std::string>{"line", "fill", "bar", "err"});
    CHECK(legend.entries[0].color.a == 0.3);
    CHECK(legend.entries[1].patch_swatch);
    CHECK(legend.entries[1].patch_facecolor.a == 0.4);
    REQUIRE(legend.entries[3].errorbars.has_value());
    CHECK(legend.entries[3].errorbars->y);
    CHECK_FALSE(legend.entries[3].errorbars->x);
}

TEST_CASE("a legend without entries is an empty frame", "[legend]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.plot(kUnit, kUnit);
    const Legend& legend = ax.legend();
    CHECK(legend.entries.empty());
    CHECK(count(render(fig), "id=\"legend_") == 1);
}

TEST_CASE("the legend swatch of a ',' scatter has the scatter's size", "[legend]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.scatter(kUnit, kUnit, {.s = V{100.0}, .marker = ",", .label = "p"});
    const int markers = count(render(fig), "<path id=\"m");
    ax.legend();
    CHECK(count(render(fig), "<path id=\"m") == markers); // the handle reuses the points' marker
}

TEST_CASE("imshow follows inverted axes and masks inf", "[imshow]") {
    const V data{0, 1, 2, 3};
    const auto image_of = [&](bool flip) {
        Figure fig;
        Axes& ax = fig.add_subplot();
        ax.set_axis_off();
        ax.imshow(data, 2, 2);
        if (flip) {
            ax.set_ylim(-0.5, 1.5);
        }
        return render(fig);
    };
    CHECK(image_of(false) != image_of(true)); // row 0 moves to the bottom

    Figure fig;
    const AxesImage& im = fig.add_subplot().imshow(V{1, 2, kInf, kNan}, 2, 2);
    CHECK(im.vmin == 1.0);
    CHECK(im.vmax == 2.0);
}

TEST_CASE("pcolormesh takes explicit limits and ignores non-finite cells", "[pcolormesh]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const V edges{0, 1, 2};
    const QuadMesh& free = ax.pcolormesh(edges, edges, V{1, kNan, kInf, 4});
    CHECK(free.vmin == 1.0);
    CHECK(free.vmax == 4.0);
    const QuadMesh& pinned =
        ax.pcolormesh(edges, edges, V{1, 2, 3, 4}, {.vmin = -1.0, .vmax = 9.0});
    CHECK(pinned.vmin == -1.0);
    CHECK(pinned.vmax == 9.0);
    CHECK_THROWS_AS(ax.pcolormesh(kUnit, edges, V{1, 2, 3, 4}), ValueError);
}

TEST_CASE("negative contours are dashed when a single color is used", "[contour]") {
    const auto dashes = [](const ContourOpts& opts) {
        Figure fig;
        Axes& ax = fig.add_subplot();
        ax.set_axis_off();
        ax.contour(kUnit, kUnit, V{-2, -2, 2, 2}, opts);
        return count(render(fig), "stroke-dasharray");
    };
    const V levels{-1.0, 1.0};
    CHECK(dashes({.levels = levels, .colors = "k"}) == 1);
    CHECK(dashes({.levels = levels}) == 0); // a colormap already tells them apart
}
