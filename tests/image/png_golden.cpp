// PNG image-comparison tests (image-tests skill): render via AggRenderer,
// compare against committed baselines with RMS <= 1.0 (0-255 scale) unless a
// commented per-test override says why. Regenerate via update-baselines.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#include "graphlib/backend/agg.hpp"
#include "graphlib/figure.hpp"
#include "graphlib/util.hpp"

#include "conformance_scene.hpp"
#include "harness.hpp"

using namespace graphlib;
namespace fs = std::filesystem;

namespace {

struct Image {
    int w = 0;
    int h = 0;
    std::vector<unsigned char> rgba;
};

Image render(const Figure& fig, double dpi) {
    const int w = static_cast<int>(std::lround(fig.figsize[0] * dpi));
    const int h = static_cast<int>(std::lround(fig.figsize[1] * dpi));
    AggRenderer renderer(w, h, dpi);
    fig.draw(renderer);
    return {w, h, {renderer.buffer().begin(), renderer.buffer().end()}};
}

double rms(const Image& a, const Image& b) {
    REQUIRE(a.rgba.size() == b.rgba.size()); // check_png reports size mismatches itself
    double sum = 0.0;
    for (size_t i = 0; i < a.rgba.size(); ++i) {
        const double d = static_cast<double>(a.rgba[i]) - static_cast<double>(b.rgba[i]);
        sum += d * d;
    }
    return std::sqrt(sum / static_cast<double>(a.rgba.size()));
}

void write_png(const fs::path& p, const Image& im) {
    fs::create_directories(p.parent_path());
    stbi_write_png(p.string().c_str(), im.w, im.h, 4, im.rgba.data(), im.w * 4);
}

void check_png(const std::string& name, const Figure& fig, double tol = 1.0, double dpi = 100.0) {
    const Image got = render(fig, dpi);
    const fs::path baseline = test::baseline_path(name, "png");
    if (test::update_mode()) {
        write_png(baseline, got);
        WARN("baseline updated: " << baseline.string());
        return;
    }
    int w = 0;
    int h = 0;
    int comp = 0;
    unsigned char* data = stbi_load(baseline.string().c_str(), &w, &h, &comp, 4);
    if (data == nullptr) {
        test::fail_missing_baseline(baseline);
    }
    Image expected{w, h, {data, data + static_cast<size_t>(w) * static_cast<size_t>(h) * 4}};
    stbi_image_free(data);

    const fs::path dir = test::failure_dir(name);
    if (got.w != expected.w || got.h != expected.h) {
        write_png(dir / "got.png", got);
        write_png(dir / "expected.png", expected);
        FAIL("PNG size " << got.w << "x" << got.h << " != baseline " << expected.w << "x"
                         << expected.h << " for '" << name << "' — inspect "
                         << fs::absolute(dir).string());
    }
    const double err = rms(got, expected);
    if (err > tol) {
        write_png(dir / "got.png", got);
        write_png(dir / "expected.png", expected);
        Image diff = got;
        for (size_t i = 0; i < diff.rgba.size(); ++i) {
            const int d =
                std::abs(static_cast<int>(got.rgba[i]) - static_cast<int>(expected.rgba[i]));
            diff.rgba[i] = static_cast<unsigned char>(std::min(255, d * 8)); // amplified
        }
        for (size_t i = 3; i < diff.rgba.size(); i += 4) {
            diff.rgba[i] = 255; // opaque alpha so the diff is viewable
        }
        write_png(dir / "diff.png", diff);
        FAIL("PNG RMS " << err << " > " << tol << " for '" << name << "' — inspect "
                        << fs::absolute(dir).string());
    }
    SUCCEED();
}

} // namespace

TEST_CASE("png golden: backend conformance scene", "[golden][png]") {
    Figure fig;
    build_conformance_scene(fig);
    check_png("conformance_agg", fig);
}

TEST_CASE("png golden: parabola at 150 dpi (dpi scaling)", "[golden][png]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const auto x = linspace(-2.0, 2.0, 41);
    std::vector<double> y(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        y[i] = x[i] * x[i] - 1.0;
    }
    ax.plot(x, y);
    ax.set_title("dpi = 150");
    ax.set_xlabel("x");
    ax.set_ylabel("f(x)");
    check_png("parabola_150dpi", fig, 1.0, 150.0);
}

TEST_CASE("png golden: scatter sizes + legend 'best'", "[golden][png]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    // Data crowds the upper right; 'best' must dodge into another corner.
    std::vector<double> x;
    std::vector<double> y;
    std::vector<double> s;
    for (int i = 0; i < 12; ++i) {
        x.push_back(1.0 + 0.18 * i);
        y.push_back(1.0 + 0.16 * i);
        s.push_back(20.0 + 12.0 * i);
    }
    ax.scatter(x, y, {.s = s, .label = "growing"});
    const std::vector<double> lx{1.0, 3.0};
    const std::vector<double> ly{2.9, 1.1};
    ax.plot(lx, ly, "--", {.label = "guide"});
    ax.legend();
    ax.grid(true);
    check_png("scatter_legend_best", fig);
}

TEST_CASE("png golden: everyday plots scene (v0.3)", "[golden][png]") {
    Figure fig;
    // Panel via subplots to also pin GridSpec geometry.
    auto grid = fig.subplots(1, 2);
    Axes& left = *grid[0][0];
    const std::vector<double> h{2.0, 5.0, 3.5};
    left.bar(std::vector<std::string>{"a", "b", "c"}, h, {.label = "bars"});
    left.axhline(4.0, 0, 1, {.color = "0.3", .linewidth = 0.8, .linestyle = "--"});
    left.set_title("bars + axhline");

    Axes& right = *grid[0][1];
    const auto x = linspace(1.0, 100.0, 60);
    std::vector<double> y(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        y[i] = x[i] * x[i] * 0.5;
    }
    right.plot(x, y);
    right.set_xscale("log");
    right.set_yscale("log");
    right.grid(true);
    right.set_title("log-log");
    check_png("everyday_scene", fig);
}

TEST_CASE("png golden: imshow nearest + bilinear (draw_image contract)", "[golden][png]") {
    Figure fig;
    auto grid = fig.subplots(1, 2);
    std::vector<double> z;
    for (int r = 0; r < 6; ++r) {
        for (int c = 0; c < 8; ++c) {
            z.push_back(((r + c) % 2) * 2.0 + r * 0.3);
        }
    }
    grid[0][0]->imshow(z, 6, 8, {.cmap = "coolwarm"});
    grid[0][0]->set_title("nearest");
    grid[0][1]->imshow(z, 6, 8, {.cmap = "coolwarm", .interpolation = "bilinear"});
    grid[0][1]->set_title("bilinear");
    check_png("imshow_interp", fig);
}

TEST_CASE("png golden: fields scene (contourf, pcolormesh, colorbar, scatter c=)",
          "[golden][png]") {
    Figure fig;
    auto grid = fig.subplots(1, 2);
    const auto gx = linspace(-2.0, 2.0, 40);
    const auto gy = linspace(-1.5, 1.5, 30);
    std::vector<double> z;
    for (const double yy : gy) {
        for (const double xx : gx) {
            z.push_back(xx * xx - yy * yy); // saddle point (its ambiguous cells: test_contour.cpp)
        }
    }
    grid[0][0]->contourf(gx, gy, z);
    grid[0][0]->contour(gx, gy, z, {.colors = "k", .linewidths = 0.5});
    grid[0][0]->set_title("saddle");

    const auto xe = linspace(0.0, 4.0, 9);
    const auto ye = linspace(0.0, 3.0, 7);
    std::vector<double> c;
    for (size_t r = 0; r + 1 < ye.size(); ++r) {
        for (size_t k = 0; k + 1 < xe.size(); ++k) {
            c.push_back(static_cast<double>((r * 2 + k) % 5));
        }
    }
    QuadMesh& mesh = grid[0][1]->pcolormesh(xe, ye, c, {.cmap = "viridis"});
    grid[0][1]->set_title("mesh");
    fig.colorbar(mesh, {.label = "level"});
    check_png("fields_scene", fig);
}

TEST_CASE("png golden: one panel per plot kind", "[golden][png]") {
    Figure fig{{.figsize = {{9.0, 6.0}}}};
    auto grid = fig.subplots(2, 3);
    const double nan = std::nan("");
    const std::vector<double> x{0, 1, 2, 3, 4};
    const std::vector<double> y{1, 3, 2, 5, 4};

    grid[0][0]->bar(x, std::vector<double>{1, 10, 100, 50, 5}, {.label = "log bars"});
    grid[0][0]->set_yscale("log");
    grid[0][0]->legend({.loc = "upper left"});
    grid[0][0]->set_title("bar");

    grid[0][1]->hist(std::vector<double>{1, 2, 2, 3, 3, 3, 4, 4, 5, 9}, {.bins = 8});
    grid[0][1]->set_title("hist");

    const std::vector<double> err{0.5, 0.2, 0.4, 0.3, 0.6};
    grid[0][2]->errorbar(x, y, {.yerr = err, .capsize = 4.0});
    grid[0][2]->set_title("errorbar");

    grid[1][0]->fill_between(x, std::vector<double>{1, 2, nan, 3, 4}, {}, {.alpha = 0.4});
    grid[1][0]->step(x, y);
    grid[1][0]->set_title("fill_between, step");

    grid[1][1]->pie(std::vector<double>{3, 2, 1}, {.labels = {"three", "two", "one"}});
    grid[1][1]->set_title("pie");

    grid[1][2]->barh(x, y, {.color = "tab:green"});
    grid[1][2]->axvspan(1.0, 2.0, {.color = "tab:orange", .alpha = 0.3});
    grid[1][2]->set_title("barh, axvspan");

    fig.tight_layout();
    check_png("plots_panel", fig);
}

TEST_CASE("png: transparent render has transparent corners", "[png]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> v{0.0, 1.0};
    ax.plot(v, v);
    const fs::path tmp = fs::path("image_failures") / "transparent_probe.png";
    fs::create_directories(tmp.parent_path());
    fig.savefig(tmp.string(), {.transparent = true});
    int w = 0;
    int h = 0;
    int comp = 0;
    unsigned char* data = stbi_load(tmp.string().c_str(), &w, &h, &comp, 4);
    REQUIRE(data != nullptr);
    CHECK(data[3] == 0);                                        // top-left alpha
    CHECK(data[(static_cast<size_t>(w) * h - 1) * 4 + 3] == 0); // bottom-right alpha
    stbi_image_free(data);
}
