// Backend contract tests that need no baseline: non-finite and off-canvas
// geometry, pixel snapping, markers, compositing, clipping, PDF objects.
// Pixel and vertex expectations come from matplotlib 3.10.8's RendererAgg and
// Path.cleaned() for the same primitives.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <stb_image.h>

#include "core/fmt.hpp"
#include "core/path_converters.hpp"
#include "graphlib/axes.hpp"
#include "graphlib/backend/agg.hpp"
#include "graphlib/backend/pdf.hpp"
#include "graphlib/backend/svg.hpp"
#include "graphlib/collections.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "graphlib/markers.hpp"
#include "graphlib/rc.hpp"

using namespace graphlib;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
const Affine2D kIdentity = Affine2D::identity();
const Color kBlack{0, 0, 0, 1};

struct Pixel {
    int r, g, b, a;
    bool operator==(const Pixel&) const = default;
};

/// Pixel at column x, row y from the TOP.
Pixel pixel(const AggRenderer& r, int x, int y) {
    const auto w = static_cast<int>(r.canvas_size().width);
    const unsigned char* p = &r.buffer()[static_cast<size_t>((y * w + x) * 4)];
    return {p[0], p[1], p[2], p[3]};
}

std::vector<int> alpha_column(const AggRenderer& r, int x) {
    std::vector<int> out;
    for (int y = 0; y < static_cast<int>(r.canvas_size().height); ++y) {
        out.push_back(pixel(r, x, y).a);
    }
    return out;
}

std::vector<int> alpha_row(const AggRenderer& r, int y) {
    std::vector<int> out;
    for (int x = 0; x < static_cast<int>(r.canvas_size().width); ++x) {
        out.push_back(pixel(r, x, y).a);
    }
    return out;
}

GraphicsContext stroke(double lw) {
    GraphicsContext gc;
    gc.linewidth = lw;
    return gc;
}

GraphicsContext no_stroke() {
    GraphicsContext gc;
    gc.color.a = 0.0;
    return gc;
}

Path polyline(std::vector<Point> v) {
    return Path(std::move(v));
}

Path square(double x0, double y0, double x1, double y1) {
    Path p;
    p.move_to(x0, y0);
    p.line_to(x1, y0);
    p.line_to(x1, y1);
    p.line_to(x0, y1);
    p.close_subpath();
    return p;
}

/// "code x y;..." — compact form for comparing converter output.
std::string dump(const Path& p) {
    std::string out;
    for (size_t i = 0; i < p.size(); ++i) {
        out += std::to_string(static_cast<int>(p.code_at(i)));
        if (p.code_at(i) != PathCode::closepoly) {
            out += " " + detail::fmt_trim(p.vertices()[i].x) + " " +
                   detail::fmt_trim(p.vertices()[i].y);
        }
        out += ";";
    }
    return out;
}

size_t count(const std::string& s, const std::string& what) {
    size_t n = 0;
    for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + 1)) {
        ++n;
    }
    return n;
}

/// Every stream of a PDF, inflated.
std::vector<std::string> pdf_streams(const std::string& pdf) {
    std::vector<std::string> out;
    static const std::string kBegin = "\nstream\n";
    for (size_t at = pdf.find(kBegin); at != std::string::npos; at = pdf.find(kBegin, at + 1)) {
        const size_t len_at = pdf.rfind("/Length ", at) + 8;
        const int len = std::atoi(pdf.c_str() + len_at);
        int n = 0;
        char* data = stbi_zlib_decode_malloc(pdf.data() + at + kBegin.size(), len, &n);
        REQUIRE(data != nullptr);
        out.emplace_back(data, static_cast<size_t>(n));
        std::free(data);
    }
    return out;
}

bool has_non_finite(const std::string& s) {
    return s.find("nan") != std::string::npos || s.find("inf") != std::string::npos;
}

} // namespace

// ------------------------------------------------------------- converters

TEST_CASE("SVG keeps every marker that touches the canvas", "[backend][svg]") {
    const auto drawn = [](double at, double size) {
        Figure fig({.figsize = {{4.0, 3.0}}});
        Axes& ax = fig.add_axes(Bbox::from_extents(0, 0, 1, 1));
        ax.set_xlim(0.1, 12.4);
        ax.set_ylim(0.1, 12.4);
        const std::vector<double> xy{0.1 - at, 12.4 + at};
        ax.plot(xy, xy, "o", {.markersize = size});
        SvgRenderer svg(288, 216);
        fig.draw(svg);
        const std::string out = svg.finalize();
        int n = 0;
        for (size_t i = out.find("<use"); i != std::string::npos; i = out.find("<use", i + 1)) {
            ++n;
        }
        return n;
    };
    const int ticks = drawn(1e6, 6.0);   // tick marks only
    CHECK(drawn(0.0, 6.0) == ticks + 2); // on the edge, give or take a rounding error
    CHECK(drawn(0.2, 40.0) == ticks + 2);
}

TEST_CASE("remove_nonfinite cuts whole segments and never bridges a gap", "[backend][path]") {
    using C = PathCode;
    const Path broken({{10, 10}, {20, kNan}, {30, 10}, {40, 20}, {10, 10}},
                      {C::moveto, C::lineto, C::lineto, C::lineto, C::closepoly});
    // The close becomes a line back to the original start.
    CHECK(dump(detail::remove_nonfinite(broken)) == "1 10 10;1 30 10;2 30 10;2 40 20;2 10 10;");

    const Path curves(
        {{10, 10}, {20, 20}, {kInf, 0}, {30, 10}, {40, 20}, {50, 20}, {0, 0}},
        {C::moveto, C::curve3, C::curve3, C::curve4, C::curve4, C::curve4, C::closepoly});
    CHECK(dump(detail::remove_nonfinite(curves)) ==
          "1 10 10;1 30 10;4 30 10;4 40 20;4 50 20;2 10 10;");

    const Path bad_start({{kNan, 1}, {25, 30}, {20, 30}, {0, 0}},
                         {C::moveto, C::lineto, C::lineto, C::closepoly});
    CHECK(dump(detail::remove_nonfinite(bad_start)) == "1 25 30;2 25 30;2 20 30;");

    const Path plain = polyline({{1, 1}, {2, 2}, {3, -kInf}, {4, 4}, {5, 5}});
    CHECK(dump(detail::remove_nonfinite(plain)) == "1 1 1;2 2 2;1 4 4;2 5 5;");
    CHECK(detail::remove_nonfinite(polyline({{kNan, 0}, {0, kNan}})).empty());
}

TEST_CASE("clip_to_canvas follows mpl's PathClipper", "[backend][path]") {
    CHECK(dump(detail::clip_to_canvas(polyline({{10, 20}, {20, 1e65}, {30, 20}}), 100, 80)) ==
          "1 10 20;2 10 81;1 30 81;2 30 20;");
    CHECK(dump(detail::clip_to_canvas(square(-20, 10, 50, 40), 100, 80)) ==
          "1 -1 10;2 50 10;2 50 40;2 -1 40;");
    CHECK(detail::clip_to_canvas(polyline({{200, 0}, {200, 50}}), 100, 80).empty());
}

TEST_CASE("Path::line opens a gap at infinities too", "[path]") {
    const std::vector<double> x{0, 1, 2, 3, 4};
    const std::vector<double> y{1, 2, kInf, 2, 1};
    CHECK(dump(Path::line(x, y)) == "1 0 1;2 1 2;1 3 2;2 4 1;");
}

TEST_CASE("fmt_fixed never fails on finite values", "[backend]") {
    CHECK(detail::fmt_fixed(1e65, 2).size() == 68);
    CHECK(detail::fmt_fixed(-std::numeric_limits<double>::max(), 4).size() == 315);
    CHECK(detail::fmt_trim(1e70).find_first_not_of("0123456789") == std::string::npos);
}

// ------------------------------------------- non-finite input, all backends

TEST_CASE("no backend emits or chokes on non-finite coordinates", "[backend]") {
    Path mixed = polyline({{10, 10}, {20, 40}, {30, kInf}, {40, 40}, {kNan, 5}, {60, 10}});
    const auto draw = [&](Renderer& r) {
        r.draw_path(stroke(1), mixed, kIdentity, std::nullopt);
        r.draw_path(stroke(1), mixed, kIdentity, Color{1, 0, 0, 1});
        r.draw_path(no_stroke(), square(10, 10, 30, kNan), kIdentity, kBlack);
        r.draw_path(stroke(1), square(10, 10, 30, 1e300), kIdentity, kBlack);
        r.draw_path(stroke(1), mixed, Affine2D::translation(kNan, 0), kBlack);
        r.draw_markers(stroke(1), get_marker("s").path, Affine2D::scaling(6, 6), mixed, kIdentity,
                       kBlack);
        r.draw_markers(stroke(1), get_marker("o").path, Affine2D::scaling(kNan, 6), mixed,
                       kIdentity, kBlack);
        r.draw_text(stroke(1), {kNan, 10}, "hey", {}, 0.0, HAlign::left, VAlign::baseline);
        r.draw_text(stroke(1), {10, kInf}, "$x$", {}, 0.0, HAlign::left, VAlign::baseline);
        r.draw_image(stroke(1), Bbox::from_extents(kNan, 0, 5, 5), {1, 1, {0, 0, 0, 255}},
                     Interp::nearest);
    };
    AggRenderer agg(80, 60, 72);
    draw(agg); // must terminate

    SvgRenderer svg(80, 60);
    draw(svg);
    const std::string doc = svg.finalize();
    CHECK_FALSE(has_non_finite(doc));
    CHECK(count(doc, "<use ") == 4); // only the finite positions
    CHECK(doc.find("M 10 50 L 20 20 M 40 20") != std::string::npos);

    PdfRenderer pdf(80, 60);
    draw(pdf);
    CHECK_FALSE(has_non_finite(pdf_streams(pdf.finalize()).at(0)));
}

TEST_CASE("scatter with per-point sizes skips NaN points", "[backend]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> x{0, 1, 2, 3, 4};
    const std::vector<double> y{1, 2, kNan, 2, 1};
    const std::vector<double> s{10, 20, 30, 40, 50};
    ax.scatter(x, y, {.s = s});
    SvgRenderer svg(fig.figsize[0] * 72, fig.figsize[1] * 72);
    fig.draw(svg);
    const std::string doc = svg.finalize();
    CHECK_FALSE(has_non_finite(doc));
    const size_t begin = doc.find("<g id=\"pathcollection");
    CHECK(count(doc.substr(begin, doc.find("</g>", begin) - begin), "<path") == 4);
}

TEST_CASE("coordinates far off-canvas are clipped, not overflowed", "[backend]") {
    AggRenderer agg(100, 100, 72);
    agg.draw_path(stroke(2), polyline({{0, 0}, {1e9, 1e9}}), kIdentity, std::nullopt);
    for (const int k : {10, 50, 90}) {
        CHECK(pixel(agg, k, 99 - k).a == 255); // the diagonal
        CHECK(pixel(agg, k, std::abs(89 - k)).a == 0);
    }
    AggRenderer fill(100, 100, 72); // filled paths reach the rasterizer unclipped
    Path tri;
    tri.move_to(0, 0);
    tri.line_to(1e9, 0);
    tri.line_to(1e9, 1e9);
    tri.close_subpath();
    fill.draw_path(no_stroke(), tri, kIdentity, kBlack);
    CHECK(pixel(fill, 80, 90).a == 255);
    CHECK(pixel(fill, 10, 10).a == 0);

    SvgRenderer svg(500, 400);
    svg.draw_path(stroke(1), polyline({{74, 92}, {236, 1e65}, {398, 92}}), kIdentity, std::nullopt);
    CHECK(svg.finalize().find("d=\"M 74 308 L 74 -1 M 398 -1 L 398 308\"") != std::string::npos);
}

// ------------------------------------------------------------- AGG pixels

TEST_CASE("rectilinear paths snap to the pixel grid like mpl", "[backend][agg]") {
    using V = std::vector<int>;
    // The default axes frame: 0.8 pt at 100 dpi.
    AggRenderer frame(12, 10, 100);
    GraphicsContext gc = stroke(0.8);
    gc.capstyle = CapStyle::projecting;
    gc.joinstyle = JoinStyle::miter;
    frame.draw_path(gc, square(2.5, 2.5, 20, 20), kIdentity, std::nullopt);
    CHECK(alpha_row(frame, 3) == V{0, 0, 14, 255, 14, 0, 0, 0, 0, 0, 0, 0});
    CHECK(alpha_column(frame, 6) == V{0, 0, 0, 0, 0, 0, 0, 14, 255, 14});

    // Even pixel widths sit on pixel edges.
    AggRenderer even(12, 10, 100);
    even.draw_path(stroke(1.2), polyline({{2.2, 5.5}, {9.8, 5.5}}), kIdentity, std::nullopt);
    CHECK(alpha_column(even, 5) == V{0, 0, 0, 0, 213, 213, 0, 0, 0, 0});

    // Oblique paths are left alone, and gc.snap overrides the choice.
    const Path line = polyline({{2, 5.25}, {10, 5.25}});
    AggRenderer off(12, 10, 72);
    gc = stroke(1);
    gc.snap = false;
    off.draw_path(gc, line, kIdentity, std::nullopt);
    CHECK(alpha_column(off, 5) == V{0, 0, 0, 0, 192, 64, 0, 0, 0, 0});
    AggRenderer on(12, 10, 72);
    gc.snap = std::nullopt;
    on.draw_path(gc, line, kIdentity, std::nullopt);
    CHECK(alpha_column(on, 5) == V{0, 0, 0, 0, 0, 255, 0, 0, 0, 0});
}

TEST_CASE("text outlines are never snapped", "[backend][agg]") {
    // "l" is a rectangle: snapping would make its fractional position vanish.
    AggRenderer agg(20, 20, 72);
    GraphicsContext gc;
    agg.draw_text(gc, {5.4, 5}, "l", {}, 0.0, HAlign::left, VAlign::baseline);
    bool partial = false;
    for (const int a : alpha_row(agg, 10)) {
        partial = partial || (a > 0 && a < 255);
    }
    CHECK(partial);
}

// mpl's Text.draw flips y with the exact canvas height, not the buffer's.
TEST_CASE("text keeps its place under a fractional canvas height", "[backend][agg]") {
    AggRenderer whole(20, 20, 72);
    AggRenderer fractional(20, 20, 72);
    fractional.set_canvas_size({20.0, 20.75});
    const GraphicsContext gc;
    whole.draw_text(gc, {5, 5}, "gy", {}, 0.0, HAlign::left, VAlign::baseline);
    fractional.draw_text(gc, {5, 5.75}, "gy", {}, 0.0, HAlign::left, VAlign::baseline);
    CHECK(std::equal(whole.buffer().begin(), whole.buffer().end(), fractional.buffer().begin()));
}

TEST_CASE("markers land on floor(x + 0.5) like mpl", "[backend][agg]") {
    struct Case {
        double at;
        int col0, row0; // first covered column / row of a 4 px square
    };
    for (const Case& c : {Case{5.2, 3, 5}, Case{5.5, 4, 5}, Case{5.8, 4, 4}}) {
        INFO(c.at);
        AggRenderer agg(12, 12, 72);
        GraphicsContext gc = stroke(0);
        const Affine2D tf = get_marker("s").prepare(gc, 4.0);
        agg.draw_markers(gc, get_marker("s").path, tf, polyline({{c.at, c.at}}), kIdentity, kBlack);
        for (int y = 0; y < 12; ++y) {
            for (int x = 0; x < 12; ++x) {
                const bool in = x >= c.col0 && x < c.col0 + 4 && y >= c.row0 && y < c.row0 + 4;
                CHECK(pixel(agg, x, y).a == (in ? 255 : 0));
            }
        }
    }
    // Circles are not snapped but centered in their pixel.
    AggRenderer agg(10, 10, 72);
    GraphicsContext gc = stroke(1);
    const Affine2D tf = get_marker("o").prepare(gc, 5.0);
    agg.draw_markers(gc, get_marker("o").path, tf, polyline({{5.2, 4.6}}), kIdentity, kBlack);
    CHECK(alpha_row(agg, 3) == std::vector<int>{0, 0, 3, 188, 243, 253, 243, 188, 3, 0});
    CHECK(alpha_row(agg, 8) == std::vector<int>{0, 0, 0, 3, 76, 124, 76, 3, 0, 0});
}

TEST_CASE("transparent canvases composite in straight alpha", "[backend][agg]") {
    AggRenderer agg(12, 10, 72);
    GraphicsContext gc = stroke(3);
    gc.color = {1, 0, 0, 1};
    agg.draw_path(gc, polyline({{1, 1}, {11, 8}}), kIdentity, std::nullopt);
    CHECK(pixel(agg, 0, 5) == Pixel{255, 255, 255, 0});
    CHECK(pixel(agg, 2, 5) == Pixel{255, 0, 0, 10}); // edges keep the full color
    CHECK(pixel(agg, 3, 5) == Pixel{255, 0, 0, 150});
    CHECK(pixel(agg, 5, 5) == Pixel{255, 0, 0, 255});
}

TEST_CASE("gc.antialiased=false gives hard edges", "[backend]") {
    GraphicsContext gc = no_stroke();
    gc.antialiased = false;
    Path tri;
    tri.move_to(1, 1);
    tri.line_to(9, 1);
    tri.line_to(1, 6.5);
    tri.close_subpath();
    AggRenderer agg(12, 8, 72);
    agg.draw_path(gc, tri, kIdentity, kBlack);
    const std::vector<int> covered{0, 1, 3, 4, 5, 7, 8, 0}; // pixels per row, from mpl
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 12; ++x) {
            const bool in = x >= 1 && x <= covered[static_cast<size_t>(y)];
            CHECK(pixel(agg, x, y).a == (in ? 255 : 0));
        }
    }
    SvgRenderer svg(12, 8);
    svg.draw_path(gc, tri, kIdentity, kBlack);
    CHECK(count(svg.finalize(), "crispEdges") == 0); // jagged on a sloping edge
    SvgRenderer mesh(12, 8);
    Path cell;
    cell.move_to(1, 1);
    cell.line_to(5, 1);
    cell.line_to(5, 5);
    cell.line_to(1, 5);
    cell.close_subpath();
    mesh.draw_path(gc, cell, kIdentity, kBlack);
    gc.antialiased = true;
    mesh.draw_path(gc, cell, kIdentity, kBlack);
    CHECK(count(mesh.finalize(), "shape-rendering=\"crispEdges\"") == 1);
}

TEST_CASE("pcolormesh shows no seams between cells", "[backend][agg]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    std::vector<double> edges(38);
    for (size_t i = 0; i < edges.size(); ++i) {
        edges[i] = static_cast<double>(i);
    }
    ax.pcolormesh(edges, edges, std::vector<double>(37 * 37, 1.0), {.vmin = 0.0, .vmax = 1.0});
    AggRenderer agg(640, 480, 100);
    fig.draw(agg);
    bool uniform = true;
    for (int y = 80; y < 400; ++y) {
        for (int x = 120; x < 560; ++x) {
            uniform = uniform && pixel(agg, x, y) == Pixel{253, 231, 37, 255};
        }
    }
    CHECK(uniform);
}

TEST_CASE("agg.path.chunksize draws every segment", "[backend][agg]") {
    // 1 px steps along a staircase; all of it must be inked, joints included.
    std::vector<Point> v;
    for (int i = 0; i < 90; ++i) {
        v.push_back({5.0 + i, 20.0 + 10.0 * ((i / 10) % 2)});
    }
    Path path = polyline(v);
    path.move_to(5, 45); // a second subpath: no chunk may bridge the gap
    path.line_to(94, 45);
    const auto render = [&](double chunksize) {
        rc().set("agg.path.chunksize", chunksize);
        AggRenderer agg(100, 60, 72);
        agg.draw_path(stroke(1), path, kIdentity, std::nullopt);
        rc().set("agg.path.chunksize", 0.0);
        return std::vector<unsigned char>(agg.buffer().begin(), agg.buffer().end());
    };
    const auto whole = render(0);
    for (const double chunk : {2.0, 7.0, 91.0, 92.0}) {
        INFO("chunksize " << chunk);
        const auto chunked = render(chunk);
        // A cut on a corner loses its round join; a lost segment would show 255.
        int max_diff = 0;
        for (size_t i = 3; i < whole.size(); i += 4) {
            max_diff = std::max(max_diff, whole[i] - chunked[i]);
            if (whole[i] == 0) {
                max_diff = std::max<int>(max_diff, chunked[i]);
            }
        }
        CHECK(max_diff < 64);
    }
}

TEST_CASE("write_png reports IO errors and round-trips", "[backend][agg]") {
    namespace fs = std::filesystem;
    AggRenderer agg(7, 5, 72);
    agg.draw_path(no_stroke(), square(0, 0, 3, 5), kIdentity, Color{0, 0, 1, 1});
    const fs::path file = fs::temp_directory_path() / "graphlib_write_png_test.png";
    agg.write_png(file);
    int w = 0;
    int h = 0;
    int n = 0;
    std::ifstream in(file, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    unsigned char* img = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(bytes.data()),
                                               static_cast<int>(bytes.size()), &w, &h, &n, 4);
    REQUIRE(img != nullptr);
    CHECK((w == 7 && h == 5));
    CHECK(std::equal(agg.buffer().begin(), agg.buffer().end(), img));
    stbi_image_free(img);
    in.close();
    fs::remove(file);

    CHECK_THROWS_AS(agg.write_png(fs::temp_directory_path() / "no_such_dir" / "x.png"), Error);
    if (fs::exists("/dev/full")) { // Linux: every write fails with ENOSPC
        CHECK_THROWS_AS(agg.write_png("/dev/full"), Error);
    }
}

// ---------------------------------------------------------------- markers

TEST_CASE("markers carry mpl's join styles and snapping rules", "[markers]") {
    const std::map<JoinStyle, std::string> joins{{JoinStyle::miter, "v^<>8spPhHXDd"},
                                                 {JoinStyle::bevel, "*"},
                                                 {JoinStyle::round, ".,o1234+x|_"}};
    for (const auto& [join, names] : joins) {
        for (const char c : names) {
            INFO(c);
            CHECK(get_marker(std::string_view(&c, 1)).joinstyle == join);
        }
    }
    GraphicsContext gc = stroke(1);
    gc.capstyle = CapStyle::projecting;
    const Affine2D tf = get_marker("D").prepare(gc, 6.0);
    CHECK(tf.a() == 6.0);
    CHECK(gc.joinstyle == JoinStyle::miter);
    CHECK(gc.capstyle == CapStyle::butt);
    CHECK(gc.snap == true); // at least 5 px
    (void)get_marker("D").prepare(gc, 4.9);
    CHECK(gc.snap == false);
    (void)get_marker("o").prepare(gc, 100.0);
    CHECK(gc.snap == false);
    (void)get_marker("h").prepare(gc, 100.0);
    CHECK_FALSE(gc.snap.has_value());
    // The pixel marker is one pixel at any size, without an edge.
    CHECK(get_marker(",").prepare(gc, 100.0).a() == 1.0);
    CHECK(gc.linewidth == 0.0);
}

TEST_CASE("line and legend markers are stroked with the marker's join", "[markers]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> x{0, 1, 2};
    ax.plot(x, x, "s", {.label = "squares"});
    ax.legend();
    SvgRenderer svg(fig.figsize[0] * 72, fig.figsize[1] * 72);
    fig.draw(svg);
    const std::string doc = svg.finalize();
    for (size_t at = doc.find("<use "); at != std::string::npos; at = doc.find("<use ", at + 1)) {
        const size_t group = doc.rfind("<g", at);
        CHECK(doc.substr(group, at - group).find("linejoin") == std::string::npos); // miter
    }
    CHECK(count(doc, "<use ") == 4);
}

// -------------------------------------------------------------------- SVG

TEST_CASE("SVG ids name their content", "[backend][svg]") {
    const auto render = [](double clip_width, const char* marker) {
        SvgRenderer svg(100, 100);
        GraphicsContext gc = stroke(1);
        gc.clip_rect = Bbox::from_extents(0, 0, clip_width, 50);
        svg.draw_markers(gc, get_marker(marker).path, kIdentity, polyline({{5, 5}}), kIdentity,
                         kBlack);
        const std::string doc = svg.finalize();
        const auto id = [&doc](const std::string& before) {
            const size_t at = doc.find(before) + before.size();
            return doc.substr(at, doc.find('"', at) - at);
        };
        const std::string clip = id("<clipPath id=\"");
        const std::string mark = id("<path id=\"");
        CHECK(doc.find("url(#" + clip + ")") != std::string::npos);
        CHECK(doc.find("href=\"#" + mark + "\"") != std::string::npos);
        return std::pair(clip, mark);
    };
    const auto a = render(50, "s");
    CHECK(a == render(50, "s"));
    const auto b = render(60, "^");
    CHECK(a.first != b.first);
    CHECK(a.second != b.second);
}

// -------------------------------------------------------------------- PDF

TEST_CASE("PDF ToUnicode maps astral codepoints in blocks of 100", "[backend][pdf]") {
    PdfRenderer pdf(400, 100);
    std::string text = "\xF0\x9D\x94\xB8"; // U+1D538
    for (int cp = 0xC0; cp < 0xC0 + 140; ++cp) {
        text += static_cast<char>(0xC0 | (cp >> 6));
        text += static_cast<char>(0x80 | (cp & 0x3F));
    }
    pdf.draw_text({}, {10, 10}, text, {}, 0.0, HAlign::left, VAlign::baseline);
    std::string cmap;
    for (const std::string& s : pdf_streams(pdf.finalize())) {
        if (s.find("begincmap") != std::string::npos) {
            cmap = s;
        }
    }
    CHECK(count(cmap, "> <D835DD38>\n") == 1);
    CHECK(count(cmap, "100 beginbfchar\n") == 1);
    CHECK(count(cmap, "41 beginbfchar\n") == 1);
    CHECK(count(cmap, "endbfchar\n") == 2);
}

TEST_CASE("PDF images carry a soft mask only when translucent", "[backend][pdf]") {
    ImageBuffer image{2, 2, {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0, 9, 8, 7, 255}};
    const auto render = [&] {
        PdfRenderer pdf(100, 100);
        pdf.draw_image({}, Bbox::from_extents(10, 20, 50, 80), image, Interp::nearest,
                       std::nullopt);
        return pdf.finalize();
    };
    const std::string masked = render();
    CHECK(masked.find("/SMask 6 0 R") != std::string::npos);
    CHECK(masked.find("/Width 2 /Height 2 /ColorSpace /DeviceRGB") != std::string::npos);
    const auto streams = pdf_streams(masked);
    REQUIRE(streams.size() == 3); // page content, RGB, alpha
    CHECK(streams[0].find("40 0 0 60 10 20 cm\n/Im1 Do") != std::string::npos);
    CHECK(streams[1] == std::string("\xFF\0\0\0\xFF\0\0\0\xFF\x09\x08\x07", 12));
    CHECK(streams[2] == std::string("\xFF\x80\0\xFF", 4));

    for (size_t i = 3; i < image.rgba.size(); i += 4) {
        image.rgba[i] = 255;
    }
    const std::string opaque = render();
    CHECK(opaque.find("/SMask") == std::string::npos);
    CHECK(pdf_streams(opaque).size() == 2);
}

TEST_CASE("PDF text prints literal dollars", "[backend][pdf]") {
    // Not math: one glyph run each, without the backslash of "\$".
    const auto glyphs = [](const char* text) {
        PdfRenderer pdf(100, 100);
        pdf.draw_text({}, {10, 10}, text, {}, 0.0, HAlign::left, VAlign::baseline);
        const std::string content = pdf_streams(pdf.finalize()).at(0);
        const size_t at = content.find("[<");
        REQUIRE(at != std::string::npos);
        return content.substr(at);
    };
    CHECK(glyphs("\\$5") == glyphs("$5"));
}
