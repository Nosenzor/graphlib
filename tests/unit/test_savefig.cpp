// savefig end to end: the files it writes, not only the renderers behind it.
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "graphlib/backend/svg.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "stb_image.h"
#include "unit/svg_probe.hpp"

using namespace graphlib;
namespace fs = std::filesystem;
using svg_probe::count;

namespace {
// Relative to the test's working directory (the build tree); one per test, so
// that ctest -j cannot mix them up.
class OutputDir {
public:
    explicit OutputDir(const std::string& name) : path_(fs::path("savefig_out") / name) {
        fs::create_directories(path_);
    }
    ~OutputDir() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    OutputDir(const OutputDir&) = delete;
    OutputDir& operator=(const OutputDir&) = delete;
    fs::path operator/(const char* file) const { return path_ / file; }

private:
    fs::path path_;
};

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void plot(Figure& fig) {
    const std::vector<double> v{0.0, 1.0};
    fig.add_subplot().plot(v, v, {.color = "red"});
}
} // namespace

TEST_CASE("images too large for the PNG encoder are refused", "[savefig]") {
    OutputDir dir("huge");
    Figure fig({.figsize = {{10.0, 10.0}}});
    plot(fig);
    // 2400 dpi overflowed to a negative size, 3300 dpi to a small one (a buffer overflow).
    // From 1.43e9 bytes the encoder's output could overflow, too.
    for (const double dpi : {1891.0, 2400.0, 3300.0, 1e300}) {
        CHECK_THROWS_AS(fig.savefig(dir / "a.png", {.dpi = dpi}), ValueError);
    }
    CHECK_FALSE(fs::exists(dir / "a.png"));

    SvgRenderer svg(100, 100);
    CHECK_THROWS_AS(svg.draw_image({}, Bbox::from_extents(0, 0, 9, 9), {33000, 33000, {}},
                                   Interp::nearest, std::nullopt),
                    ValueError);
}

TEST_CASE("savefig writes SVG at 72 dpi", "[savefig]") {
    OutputDir dir("svg");
    Figure fig;
    plot(fig);
    fig.savefig(dir / "a.svg");
    const std::string opaque = read(dir / "a.svg");
    CHECK(opaque == svg_probe::render(fig));
    CHECK(count(opaque, "</svg>") == 1);
    CHECK(count(opaque, "#ff0000") == 1);
    CHECK(count(opaque, "fill=\"#ffffff\"") == 2); // figure and axes patches
    fig.savefig(dir / "b.SVG", {.transparent = true});
    const std::string transparent = read(dir / "b.SVG");
    CHECK(count(transparent, "#ff0000") == 1);
    CHECK(count(transparent, "fill=\"#ffffff\"") == 0);
}

TEST_CASE("savefig writes PNG at the requested dpi", "[savefig]") {
    OutputDir dir("png");
    Figure fig({.figsize = {{2.05, 1.0}}}); // 205 x 100 px: 2.05 * 100 is 204.99...
    plot(fig);
    const auto load = [](const fs::path& path, int& w, int& h) {
        int channels = 0;
        unsigned char* data = stbi_load(path.string().c_str(), &w, &h, &channels, 4);
        REQUIRE(data != nullptr);
        int red = 0;
        for (int i = 0; i < w * h; ++i) {
            red += data[4 * i] > 200 && data[4 * i + 1] < 80 ? 1 : 0;
        }
        stbi_image_free(data);
        return red;
    };
    int w = 0;
    int h = 0;
    fig.savefig(dir / "a.png");
    CHECK(load(dir / "a.png", w, h) > 50); // the line is there
    CHECK(w == 205);
    CHECK(h == 100);
    fig.savefig(dir / "b.png", {.dpi = 33.5}); // 68.675 x 33.5: truncated, like mpl
    load(dir / "b.png", w, h);
    CHECK(w == 68);
    CHECK(h == 33);
    fig.savefig(dir / "noextension"); // rc savefig.format = 'png'
    CHECK(fs::exists(dir / "noextension.png"));
    fs::create_directories(dir / "out.d"); // the dot of a directory is no extension
    fig.savefig(dir / "out.d" / "figure");
    CHECK(fs::exists(dir / "out.d" / "figure.png"));
    fig.savefig(dir / "trailing.");
    CHECK(fs::exists(dir / "trailing.png"));
}

TEST_CASE("a PNG states its resolution", "[savefig]") {
    OutputDir dir("phys");
    Figure fig({.figsize = {{0.5, 0.5}}});
    fig.savefig(dir / "a.png", {.dpi = 300});
    const std::string png = read(dir / "a.png");
    // The pHYs chunk Pillow writes for dpi=300: 11811 pixels per meter.
    const unsigned char want[] = {0,    0, 0, 9,    'p',  'H',  'Y',  's',  0,    0,   0x2E,
                                  0x23, 0, 0, 0x2E, 0x23, 0x01, 0x78, 0xA5, 0x3F, 0x76};
    CHECK(png.substr(33, sizeof want) ==
          std::string(reinterpret_cast<const char*>(want), sizeof want));
    CHECK(png.substr(33 + sizeof want + 4, 4) == "IDAT");
}

// mpl truncates the pixel buffer, not the layout.
TEST_CASE("a fractional pixel size keeps the layout exact", "[savefig]") {
    OutputDir dir("fractional");
    Figure fig;
    fig.add_subplot();
    fig.savefig(dir / "a.png", {.dpi = 72.0}); // 460.8 x 345.6
    int w = 0;
    int h = 0;
    int channels = 0;
    unsigned char* data = stbi_load((dir / "a.png").string().c_str(), &w, &h, &channels, 4);
    REQUIRE(data != nullptr);
    CHECK(w == 460);
    CHECK(h == 345);
    std::vector<int> dark; // the frame's left and right lines
    for (int x = 0; x < w; ++x) {
        if (data[4 * (100 * w + x)] < 100) {
            dark.push_back(x);
        }
    }
    stbi_image_free(data);
    CHECK(dark == std::vector<int>{58, 415}); // from matplotlib
}

TEST_CASE("savefig writes PDF", "[savefig]") {
    OutputDir dir("pdf");
    Figure fig;
    plot(fig);
    fig.savefig(dir / "a.pdf");
    const std::string pdf = read(dir / "a.pdf");
    CHECK(pdf.starts_with("%PDF-"));
    CHECK(count(pdf, "%%EOF") == 1);
    CHECK(pdf.size() > 1000);
}

TEST_CASE("savefig reports what it cannot do", "[savefig]") {
    OutputDir dir("errors");
    Figure fig;
    plot(fig);
    CHECK_THROWS_AS(fig.savefig(dir / "a.bmp"), ValueError);
    CHECK_THROWS_AS(fig.savefig(dir / "missing" / "a.svg"), Error);
    CHECK_THROWS_AS(fig.savefig(dir / "missing" / "a.pdf"), Error);
    CHECK_THROWS_AS(fig.savefig(dir / "missing" / "a.png"), Error);
    CHECK_THROWS_AS(fig.savefig(dir / "a.png", {.dpi = 0.0}), ValueError);
    CHECK_THROWS_AS(fig.savefig(dir / "a.png", {.dpi = -100.0}), ValueError);
    CHECK_THROWS_AS(fig.savefig(dir / "a.png", {.dpi = std::numeric_limits<double>::quiet_NaN()}),
                    ValueError);
    CHECK_THROWS_AS(fig.savefig(dir / "a.png", {.dpi = 0.1}), ValueError); // no pixels
}

TEST_CASE("a failed transparent save leaves the figure opaque", "[savefig]") {
    OutputDir dir("guard");
    Figure fig;
    plot(fig);
    const std::string before = svg_probe::render(fig);
    fig.axes()[0]->set_title("$\\notacommand$");
    CHECK_THROWS_AS(fig.savefig(dir / "a.svg", {.transparent = true}), ValueError);
    fig.axes()[0]->set_title("");
    CHECK(svg_probe::render(fig) == before);
}
