#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <optional>

#include "graphlib/graphlib.hpp"

#include "core/annotate.hpp"
#include "fixtures/fixtures.inc"
#include "unit/svg_probe.hpp"

using namespace graphlib;
using Catch::Matchers::WithinAbs;

// mpl clips the connector by bisection to 0.01 px; analytic endpoints agree
// within that.
constexpr double kTol = 0.02;

TEST_CASE("arrow geometry matches the FancyArrowPatch oracle", "[annotate]") {
    for (const auto& c : fixtures::annotate_arrows) {
        INFO(c.style << " lw=" << c.lw << " A(" << c.ax << "," << c.ay << ") B(" << c.bx << ","
                     << c.by << ")");
        std::optional<Bbox> patchA;
        if (!c.patchA.empty()) {
            patchA = Bbox::from_extents(c.patchA[0], c.patchA[1], c.patchA[0] + c.patchA[2],
                                        c.patchA[1] + c.patchA[3]);
        }
        const detail::ArrowStyleSpec style = detail::parse_arrowstyle(c.style);
        const detail::ArrowGeometry g =
            detail::build_arrow({c.ax, c.ay}, {c.bx, c.by}, patchA, 2.0, 2.0, style, 10.0, c.lw);

        CHECK_THAT(g.tail_begin.x, WithinAbs(c.tail_x0, kTol));
        CHECK_THAT(g.tail_begin.y, WithinAbs(c.tail_y0, kTol));
        CHECK_THAT(g.tail_end.x, WithinAbs(c.tail_x1, kTol));
        CHECK_THAT(g.tail_end.y, WithinAbs(c.tail_y1, kTol));
        REQUIRE(g.head.size() * 2 == c.head.size());
        for (size_t i = 0; i < g.head.size(); ++i) {
            INFO("head vertex " << i);
            CHECK_THAT(g.head[i].x, WithinAbs(c.head[2 * i], kTol));
            CHECK_THAT(g.head[i].y, WithinAbs(c.head[2 * i + 1], kTol));
        }
        CHECK(g.head_filled == c.filled);
    }
}

TEST_CASE("annotate validates arrowstyle and coordinate tokens", "[annotate]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    CHECK_THROWS_AS(ax.annotate("x", {0.5, 0.5}, {.arrowprops = ArrowProps{.arrowstyle = "fancy"}}),
                    ValueError);
    CHECK_THROWS_AS(ax.annotate("x", {0.5, 0.5}, {.xycoords = "figure fraction"}), ValueError);
    CHECK_THROWS_AS(ax.annotate("x", {0.5, 0.5}, {.textcoords = "polar"}), ValueError);
    // "offset points" is text-only, like mpl's most common usage.
    CHECK_THROWS_AS(ax.annotate("x", {0.5, 0.5}, {.xycoords = "offset points"}), ValueError);
}

TEST_CASE("annotate draws a round text box behind the text", "[annotate]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.annotate("boxed", {0.5, 0.5},
                {.xytext = {{0.2, 0.8}},
                 .arrowprops = ArrowProps{},
                 .bbox = TextBboxProps{.facecolor = "wheat", .alpha = 0.8}});
    SvgRenderer renderer(fig.figsize[0] * 72.0, fig.figsize[1] * 72.0);
    fig.draw(renderer);
    const std::string svg = renderer.finalize();
    CHECK(svg.find("annotation-bbox") != std::string::npos);

    // Bad options are refused at the call: once in the axes, such an annotation
    // would make every later savefig fail.
    const auto annotate = [&](const AnnotateOpts& opts) { ax.annotate("x", {0.1, 0.1}, opts); };
    CHECK_THROWS_AS(annotate({.bbox = TextBboxProps{.boxstyle = "sawtooth"}}), ValueError);
    CHECK_THROWS_AS(annotate({.bbox = TextBboxProps{.facecolor = "blurple"}}), ValueError);
    CHECK_THROWS_AS(annotate({.bbox = TextBboxProps{.edgecolor = "blurple"}}), ValueError);
    CHECK_THROWS_AS(annotate({.bbox = TextBboxProps{.alpha = 1.5}}), ValueError);
    CHECK_THROWS_AS(annotate({.arrowprops = ArrowProps{.color = "blurple"}}), ValueError);
    CHECK(svg_probe::render(fig) == svg);
}

TEST_CASE("an annotation keeps the style it was created under", "[annotate][rc]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.annotate("a", {0.5, 0.5},
                {.xytext = {{0.2, 0.8}},
                 .arrowprops = ArrowProps{.arrowstyle = "-|>"},
                 .bbox = TextBboxProps{}});
    ax.annotate("b", {0.5, 0.5},
                {.xytext = {{0.8, 0.8}},
                 .arrowprops = ArrowProps{.color = "C1"},
                 .bbox = TextBboxProps{.facecolor = "C2", .edgecolor = "C3"}});
    const std::string before = svg_probe::render(fig);
    CHECK(svg_probe::count(before, "#ff7f0e") == 2); // C1: tail and head
    style::use("dark_background");
    const std::string after = svg_probe::render(fig);
    style::use("default");
    CHECK(after == before);
}

TEST_CASE("an annotation's alpha is the text's alone", "[annotate]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    Annotation& ann = ax.annotate("a", {0.5, 0.5},
                                  {.xytext = {{0.2, 0.8}},
                                   .arrowprops = ArrowProps{.color = "none"},
                                   .bbox = TextBboxProps{.facecolor = "#ff0000"}});
    const std::string opaque = svg_probe::render(fig);
    ann.alpha = 0.5;
    const std::string faded = svg_probe::render(fig);
    CHECK(svg_probe::count(faded, "stroke-opacity") == svg_probe::count(opaque, "stroke-opacity"));
    CHECK(svg_probe::count(faded, "fill-opacity=\"0.5\"") == 1);
}

TEST_CASE("the alpha of a text box replaces that of its colors", "[annotate]") {
    Figure fig;
    fig.add_subplot().annotate(
        "a", {0.5, 0.5},
        {.bbox = TextBboxProps{.facecolor = "#ff000040", .edgecolor = "none", .alpha = 0.5}});
    const std::string svg = svg_probe::render(fig);
    CHECK(svg_probe::count(svg, "fill=\"#ff0000\" fill-opacity=\"0.5\"") == 1);
}

TEST_CASE("annotate draws arrow and text into the SVG", "[annotate]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.set_xlim(0.0, 1.0);
    ax.set_ylim(0.0, 1.0);
    ax.annotate("peak", {0.7, 0.3},
                {.xytext = {{0.2, 0.8}},
                 .xycoords = "axes fraction",
                 .arrowprops = ArrowProps{.arrowstyle = "-|>"}});
    ax.annotate("shifted", {0.5, 0.5}, {.xytext = {{10.0, -20.0}}, .textcoords = "offset points"});

    SvgRenderer renderer(fig.figsize[0] * 72.0, fig.figsize[1] * 72.0);
    fig.draw(renderer);
    const std::string svg = renderer.finalize();
    CHECK(svg.find("annotation-arrow") != std::string::npos);
    CHECK(svg.find("text") != std::string::npos);
}
