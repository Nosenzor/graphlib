#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <vector>

#include "graphlib/backend/agg.hpp"
#include "graphlib/colormaps.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"

using namespace graphlib;
using Catch::Matchers::WithinAbs;

TEST_CASE("imshow origin 'upper' inverts y and pins the extent", "[imshow]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> z{0.0, 1.0, 2.0, 3.0, 4.0, 5.0};
    AxesImage& im = ax.imshow(z, 2, 3);
    CHECK(im.vmin == 0.0);
    CHECK(im.vmax == 5.0); // autoscaled to the data
    CHECK(im.zorder == 0.0);
    const auto [x0, x1] = ax.get_xlim();
    const auto [y0, y1] = ax.get_ylim();
    CHECK(x0 == -0.5);
    CHECK(x1 == 2.5);
    CHECK(y0 == 1.5);  // inverted: bottom of the view is the LAST row
    CHECK(y1 == -0.5); // row 0 at the top, like matplotlib
}

TEST_CASE("imshow origin 'lower' keeps normal orientation", "[imshow]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> z{0.0, 1.0, 2.0, 3.0};
    ax.imshow(z, 2, 2, {.origin = "lower"});
    const auto [y0, y1] = ax.get_ylim();
    CHECK(y0 == -0.5);
    CHECK(y1 == 1.5);
}

TEST_CASE("imshow equal aspect shrinks the box to square pixels", "[imshow]") {
    Figure fig; // 640x480 canvas at dpi 100
    Axes& ax = fig.add_subplot();
    std::vector<double> z(40 * 60, 0.5);
    ax.imshow(z, 40, 60); // y span 40, x span 60 -> box h/w must be 2/3
    const Bbox box = ax.bbox_pixels({640.0, 480.0});
    CHECK_THAT(box.height() / box.width(), WithinAbs(40.0 / 60.0, 1e-9));
}

TEST_CASE("imshow validates input", "[imshow]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> z{1.0, 2.0, 3.0};
    CHECK_THROWS_AS(ax.imshow(z, 2, 2), ValueError); // wrong size
    const std::vector<double> ok{1.0, 2.0, 3.0, 4.0};
    CHECK_THROWS_AS(ax.imshow(ok, 2, 2, {.origin = "middle"}), ValueError);
    CHECK_THROWS_AS(ax.imshow(ok, 2, 2, {.interpolation = "lanczos"}), ValueError);
    CHECK_THROWS_AS(ax.set_aspect(-1.0), ValueError);
}

TEST_CASE("imshow on a log axis puts every cell at its data coordinates", "[imshow][log]") {
    for (const bool flipped : {false, true}) {
        CAPTURE(flipped);
        Figure fig;
        Axes& ax = fig.add_subplot();
        const std::vector<double> z{0, 1, 2, 3, 4, 5, 6, 7};
        ax.imshow(z, 2, 4, {.extent = {{1.0, 5.0, 1.0, 3.0}}, .aspect = "auto"});
        ax.set_xscale("log");
        ax.set_yscale("log");
        if (flipped) {
            ax.set_xlim(5.0, 1.0);
            ax.set_ylim(3.0, 1.0);
        }
        AggRenderer agg(640, 480, 100.0);
        fig.draw(agg);
        const auto cell = [&](double x, double y) { // index of the value drawn at (x, y)
            const Point p = ax.trans_data(agg.canvas_size()).apply(ax.scale_point({x, y}));
            const auto col = static_cast<size_t>(p.x);
            const auto row = static_cast<size_t>(480.0 - p.y);
            const unsigned char* px = agg.buffer().data() + 4 * (640 * row + col);
            const Colormap& cmap = get_cmap("viridis");
            for (size_t i = 0; i < z.size(); ++i) {
                const Color want = cmap(z[i] / 7.0);
                if (std::lround(want.r * 255.0) == px[0] && std::lround(want.g * 255.0) == px[1] &&
                    std::lround(want.b * 255.0) == px[2]) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        for (int col = 0; col < 4; ++col) {
            CAPTURE(col);
            for (const double x : {col + 1.03, col + 1.9}) { // row 0 spans y = 2..3
                CHECK(cell(x, 2.95) == col);
                CHECK(cell(x, 2.03) == col);
                CHECK(cell(x, 1.97) == col + 4);
                CHECK(cell(x, 1.05) == col + 4);
            }
        }
    }
}

TEST_CASE("imshow never paints outside the axes", "[imshow][agg]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.imshow(std::vector<double>(20, 1.0), 4, 5, {.interpolation = "nearest", .aspect = "auto"});
    AggRenderer agg(640, 480, 100.0);
    fig.draw(agg);
    // The frame's top line is on row 58; the row above it shows no color.
    const unsigned char* above = agg.buffer().data() + 4 * (640 * 57 + 300);
    CHECK(above[0] == above[1]);
    CHECK(above[1] == above[2]);
}
