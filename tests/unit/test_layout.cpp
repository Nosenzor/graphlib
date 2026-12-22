// Figure-level behavior: grids, sharing, twins, colorbars, the current axes.
// Where things land on the canvas is covered by test_figure_oracle.cpp.
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "graphlib/rc.hpp"
#include "graphlib/style.hpp"
#include "unit/svg_probe.hpp"

using namespace graphlib;
using Catch::Matchers::WithinAbs;
using V = std::vector<double>;
using Labels = std::vector<std::string>;

namespace {
const V kUnit{0.0, 1.0};

// Records the alpha of every image's first pixel.
class ImageAlphas : public Renderer {
public:
    ImageAlphas() : Renderer(72.0) {}
    void draw_path(const GraphicsContext&, const Path&, const Affine2D&,
                   const std::optional<Color>&) override {}
    void draw_image(const GraphicsContext&, const Bbox&, const ImageBuffer& image, Interp,
                    const std::optional<Affine2D>&) override {
        alphas.push_back(image.rgba[3]);
    }
    [[nodiscard]] Size canvas_size() const override { return {460.8, 345.6}; }
    std::vector<int> alphas;
};
} // namespace

TEST_CASE("figure and grid sizes are validated", "[figure]") {
    CHECK_THROWS_AS(Figure({.figsize = {{0.0, 4.0}}}), ValueError);
    CHECK_THROWS_AS(Figure({.figsize = {{6.0, -4.0}}}), ValueError);
    Figure fig;
    CHECK_THROWS_AS(fig.subplots(0, 1), ValueError);
    CHECK_THROWS_AS(fig.subplots(-1, 1), ValueError);
    CHECK_THROWS_AS(fig.add_subplot(2, 2, 5), ValueError);
    CHECK_THROWS_AS(fig.add_subplot(2, 2, 0), ValueError);
    CHECK(fig.axes().empty());
}

TEST_CASE("a 2x2 grid uses rc figure.subplot.*", "[subplots]") {
    Figure fig;
    const auto axs = fig.subplots(2, 2); // positions from plt.subplots(2, 2)
    CHECK_THAT(axs[0][0]->position.y0(), WithinAbs(0.53, 1e-12));
    CHECK_THAT(axs[0][0]->position.x1(), WithinAbs(0.4772727272727273, 1e-12));
    CHECK_THAT(axs[1][1]->position.x0(), WithinAbs(0.5477272727272727, 1e-12));
    CHECK_THAT(axs[1][1]->position.y1(), WithinAbs(0.46, 1e-12));
}

TEST_CASE("shared axes share scale, ticks and labels", "[sharing]") {
    Figure fig;
    const auto axs = fig.subplots(2, 1, {.sharex = true});
    axs[0][0]->plot(kUnit, kUnit);
    axs[0][0]->set_xticks({0.0, 0.5, 1.0}, {"a", "b", "c"});
    CHECK(axs[1][0]->xaxis().compute_ticks(*axs[1][0]).labels == Labels{"a", "b", "c"});
    axs[1][0]->set_xscale("log");
    CHECK(axs[0][0]->xscale() == Axes::Scale::log);
    CHECK(axs[0][0]->yscale() == Axes::Scale::linear);
}

TEST_CASE("twins overlay their host with ticks on the far side", "[twins]") {
    Figure fig;
    Axes& host = fig.add_subplot();
    host.set_xscale("log");
    host.plot(V{1, 10, 100}, V{1, 2, 3});
    Axes& right = host.twinx();
    CHECK(right.is_twin());
    CHECK(right.yaxis().ticks_far_side());
    CHECK_FALSE(host.yaxis().ticks_far_side());
    const Size canvas{460.8, 345.6};
    CHECK_THAT(right.trans_data(canvas).apply(right.scale_point({10.0, 1.0})).x,
               WithinAbs(host.trans_data(canvas).apply(host.scale_point({10.0, 1.0})).x, 1e-9));
    Axes& top = fig.add_subplot().twiny();
    CHECK(top.xaxis().ticks_far_side());
}

TEST_CASE("tick_top and tick_right move the ticks", "[ticks]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::string before = svg_probe::render(fig);
    ax.xaxis().tick_top();
    const std::string top = svg_probe::render(fig);
    CHECK(top != before);
    ax.xaxis().tick_bottom();
    CHECK(svg_probe::render(fig) == before);
    ax.yaxis().tick_right();
    CHECK(svg_probe::render(fig) != before);
    ax.yaxis().tick_left();
    CHECK(svg_probe::render(fig) == before);
}

TEST_CASE("minor ticks survive a changed major locator", "[ticks]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.plot(kUnit, kUnit);
    ax.minorticks_on(); // AutoMinorLocator divides whatever locator is current
    ax.set_xticks({0.0, 0.5, 1.0});
    CHECK(ax.xaxis().compute_minor_ticks(ax).size() >= 6);
    CHECK_FALSE(ax.yaxis().compute_minor_ticks(ax).empty());
    ax.xaxis_date();
    CHECK_NOTHROW(svg_probe::render(fig));
}

TEST_CASE("the current axes is the one activated last", "[figure]") {
    Figure fig;
    Axes& a = fig.add_subplot(1, 2, 1);
    Axes& b = fig.add_subplot(1, 2, 2);
    CHECK(&fig.gca() == &b);
    fig.sca(a);
    CHECK(&fig.gca() == &a);
    fig.colorbar(a.imshow(V{0, 1, 2, 3}, 2, 2)); // leaves the current axes alone
    CHECK(&fig.gca() == &a);
    CHECK(fig.axes().size() == 3);
    Figure other;
    CHECK_THROWS_AS(fig.sca(other.add_subplot()), ValueError);
}

TEST_CASE("colorbar scale, label and constant data", "[colorbar]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    AxesImage& im = ax.imshow(V{5, 5, 5, 5}, 2, 2);
    Axes& cax = fig.colorbar(im, {.label = "level"}).ax();
    // mpl widens the constant norm (expander 0.1), of the image as well
    CHECK_THAT(cax.get_ylim().first, WithinAbs(4.5, 1e-12));
    CHECK_THAT(cax.get_ylim().second, WithinAbs(5.5, 1e-12));
    CHECK_THAT(im.vmin, WithinAbs(4.5, 1e-12));
    CHECK_THAT(im.vmax, WithinAbs(5.5, 1e-12));
    CHECK(cax.yaxis().ticks_far_side());
    Figure other;
    CHECK_THROWS_AS(other.colorbar(im), ValueError);
}

TEST_CASE("a colorbar shows the mappable's alpha and never a grid", "[colorbar][rc]") {
    const V z{0, 1, 2, 3};
    style::use("ggplot");
    Figure fig;
    Axes& ax = fig.add_subplot();
    fig.colorbar(ax.imshow(z, 2, 2, {.alpha = 0.4}));
    style::use("default");
    ax.grid(false);
    ImageAlphas images;
    fig.draw(images);
    CHECK(images.alphas == std::vector<int>{102, 102});
    CHECK(svg_probe::count(svg_probe::render(fig), "id=\"grid_") == 0);
}

TEST_CASE("set_title keeps the color of the axes and re-reads the pad", "[title][rc]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    style::use("dark_background");
    rc().set("axes.titlepad", 25.0);
    ax.set_title("t");
    style::use("default");
    const std::string got = svg_probe::render(fig);
    Figure other;
    other.add_subplot().set_title("t");
    const std::string plain = svg_probe::render(other);
    CHECK(got != plain); // further up
    CHECK(svg_probe::count(got, "#ffffff") == svg_probe::count(plain, "#ffffff"));
}

TEST_CASE("the aspect of twins follows the canvas, not figsize", "[twins][aspect]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.plot(kUnit, kUnit);
    ax.set_aspect("equal");
    ax.twinx();
    SvgRenderer wide(960, 480);
    fig.draw(wide);
    // matplotlib at figsize 9.6 x 4.8 in.
    CHECK_THAT(ax.get_ylim().first, WithinAbs(0.2268, 1e-4));
    CHECK_THAT(ax.get_ylim().second, WithinAbs(0.7732, 1e-4));
}

TEST_CASE("set_label_position takes the sides of its axis", "[ticks]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.xaxis().set_label_position("top");
    CHECK(ax.xaxis().label_far_side());
    ax.xaxis().set_label_position("bottom");
    CHECK_FALSE(ax.xaxis().label_far_side());
    CHECK_THROWS_AS(ax.xaxis().set_label_position("left"), ValueError);
    CHECK_THROWS_AS(ax.yaxis().set_label_position("top"), ValueError);
}

TEST_CASE("clear resets axes and figures", "[figure]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::string fresh = svg_probe::render(fig);
    ax.plot(V{1, 10}, V{5, 6}, {.label = "l"});
    ax.legend();
    ax.set_title("t");
    ax.set_xscale("log");
    ax.set_xticks({1, 10});
    ax.grid();
    ax.clear();
    CHECK(svg_probe::render(fig) == fresh);
    CHECK(ax.plot(kUnit, kUnit).color == to_color("C0"));
    fig.suptitle("s");
    fig.clear();
    CHECK(fig.axes().empty());
    CHECK(svg_probe::render(fig) == svg_probe::render(Figure{})); // no suptitle either
}

TEST_CASE("a figure can be moved", "[figure]") {
    auto source = std::make_unique<Figure>(FigureOpts{.figsize = {{3.0, 2.0}}});
    Axes& ax = source->add_subplot();
    ax.plot(kUnit, kUnit);
    source->suptitle("s");
    const std::string before = svg_probe::render(*source);
    Figure moved = std::move(*source);
    CHECK(source->axes().empty());
    CHECK(&source->gca() != &ax); // a new axes of its own
    source.reset();
    CHECK(&ax.figure() == &moved);
    CHECK(&moved.gca() == &ax);
    CHECK(svg_probe::render(moved) == before);

    Figure assigned;
    assigned.add_subplot();
    assigned = std::move(moved);
    CHECK(&ax.figure() == &assigned);
    CHECK(svg_probe::render(assigned) == before);
}
