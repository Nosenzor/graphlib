#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

#include "fixtures/figures.inc"
#include "graphlib/errors.hpp"

#include "text/font_manager.hpp"
#include "text/mathtext.hpp"

using namespace graphlib;
using detail::FontManager;

namespace {
constexpr double kEm = 100.0 / 72.0 * 12.0; // 12pt at 100dpi
}

TEST_CASE("math run splitting and detection", "[mathtext]") {
    CHECK(detail::contains_math("a $x$ b"));
    CHECK_FALSE(detail::contains_math("costs \\$5"));
    CHECK_FALSE(detail::contains_math("plain"));

    const auto runs = detail::split_math_runs("pre $x^2$ mid \\$5 $y$");
    REQUIRE(runs.size() == 4);
    CHECK((runs[0].text == "pre " && !runs[0].math));
    CHECK((runs[1].text == "x^2" && runs[1].math));
    CHECK((runs[2].text == " mid $5 " && !runs[2].math));
    CHECK((runs[3].text == "y" && runs[3].math));

    CHECK_THROWS_AS(detail::split_math_runs("odd $x"), ValueError);
}

TEST_CASE("scripts scale by 0.7 and shift by the mpl constants", "[mathtext]") {
    const auto& fm = FontManager::instance();
    const double x_height = FontManager::x_height(kEm);

    const detail::MathBox plain = detail::layout_math("x", kEm);
    const detail::MathBox sup = detail::layout_math("x^2", kEm);
    const detail::MathBox sub = detail::layout_math("x_2", kEm);

    // Superscript: shifted up by sup1 (0.7) * xHeight; the raised digit's top
    // sets the box height (digit metrics at SHRINK_FACTOR 0.7 em).
    const auto two = fm.glyph_metrics(U'2', 0.7 * kEm, detail::FaceId::regular);
    CHECK(sup.height == Catch::Approx(0.7 * x_height + two.ymax).margin(1e-6));
    CHECK(sup.width > plain.width);
    // Subscript: shifted down by sub1 (0.3) * xHeight; '2' has no descender,
    // so the script's drop is the whole depth.
    CHECK(sub.depth == Catch::Approx(0.3 * x_height).margin(0.5));
    CHECK(sub.depth > plain.depth);
    CHECK(sub.height == Catch::Approx(plain.height).margin(1e-6));
}

TEST_CASE("frac stacks numerator and denominator around the bar", "[mathtext]") {
    const detail::MathBox frac = detail::layout_math("\\frac{1}{2}", kEm);
    const detail::MathBox one = detail::layout_math("1", kEm);
    CHECK(frac.height > one.height);
    CHECK(frac.depth > 0.5); // denominator hangs below the baseline
    CHECK_FALSE(frac.path.empty());
}

TEST_CASE("symbols map through the generated tex2uni table", "[mathtext]") {
    // Codepoints pinned from matplotlib 3.10.8 _mathtext_data.tex2uni.
    CHECK_NOTHROW(detail::layout_math("\\alpha\\pi\\Omega\\times\\infty\\leq", kEm));
    CHECK_NOTHROW(detail::layout_math("\\sum_{i=0}^{n} i", kEm));
    CHECK_NOTHROW(detail::layout_math("\\int_0^1 f", kEm));
    CHECK_NOTHROW(detail::layout_math("\\sqrt[3]{x}", kEm));
    CHECK_NOTHROW(detail::layout_math("\\mathrm{d}x + \\mathbf{v}", kEm));
    CHECK_NOTHROW(detail::layout_math("f'(x)", kEm));
}

TEST_CASE("unsupported mathtext names ValueError with the command", "[mathtext]") {
    CHECK_THROWS_AS(detail::layout_math("\\notacommand", kEm), ValueError);
    CHECK_THROWS_AS(detail::layout_math("\\left( x \\right)", kEm), ValueError);
    CHECK_THROWS_AS(detail::layout_math("x^2^3", kEm), ValueError);
    CHECK_THROWS_AS(detail::layout_math("{unclosed", kEm), ValueError);
    for (const char* missing : {"x_}", "\\frac{a}}", "{x_}}", "x_^2", "x^_2", "\\sqrt}", "\\sqrt^2",
                                "\\frac^2 3", "}", "x^"}) {
        CAPTURE(missing);
        CHECK_THROWS_AS(detail::layout_math(missing, kEm), ValueError);
    }
    try {
        detail::layout_math("\\left( x \\right)", kEm);
    } catch (const ValueError& e) {
        CHECK(std::string(e.what()).find("\\left") != std::string::npos);
    }
}

TEST_CASE("text extent grows for tall math", "[mathtext]") {
    const auto& fm = FontManager::instance();
    const auto plain = fm.line_metrics("x", kEm);
    const auto math = fm.line_metrics("$\\frac{a}{b}$", kEm);
    CHECK(math.height > plain.height);
    CHECK(math.descent > plain.descent);
    const auto mixed = fm.line_metrics("pre $x$ post", kEm);
    CHECK(mixed.width > fm.line_metrics("pre  post", kEm).width);
}

TEST_CASE("math boxes have matplotlib's width, height and depth", "[mathtext][oracle]") {
    for (const auto& c : fixtures::math_boxes) {
        const auto box = detail::layout_math(c.tex, 100.0);
        INFO(c.tex << ": " << box.width << " " << box.height << " " << box.depth);
        // mpl rounds up to whole pixels; graphlib packs by advance width (D19).
        CHECK(box.width == Catch::Approx(c.box[0]).margin(3.0));
        CHECK(box.height == Catch::Approx(c.box[1]).margin(3.0));
        CHECK(box.depth == Catch::Approx(c.box[2]).margin(3.0));

        for (const auto& [x, y, w, h] : c.rules) { // fraction and root bars
            const auto found = [&, x = x, y = y, w = w, h = h] {
                const auto& v = box.path.vertices();
                for (size_t i = 0; i + 2 < v.size(); ++i) {
                    if (std::abs(v[i].x - x) < 3.0 && std::abs(v[i].y - y) < 1.5 &&
                        std::abs(v[i + 2].x - x - w) < 3.0 && std::abs(v[i + 2].y - y - h) < 1.5) {
                        return true;
                    }
                }
                return false;
            }();
            CHECK(found);
        }
    }
}

TEST_CASE("a string is math only with an even number of dollars", "[mathtext]") {
    // cbook.is_math_text; widths from mpl's text_to_path at size 100.
    CHECK_FALSE(detail::contains_math("cost in $"));
    CHECK_FALSE(detail::contains_math("$5 to \\$6"));
    CHECK(detail::contains_math("$x\\$y$"));
    const auto& fm = FontManager::instance();
    const auto width = [&](const char* s) { return fm.line_metrics(s, 100.0).width; };
    CHECK(width("cost in $") == Catch::Approx(425.8).margin(0.1));
    CHECK(width("$5 to \\$6") == Catch::Approx(418.5).margin(0.1));
    CHECK(width("\\$5") == Catch::Approx(127.2).margin(0.1));
    CHECK(width("\\$5 and \\$6 $x$") == Catch::Approx(597.2).margin(0.1));
    CHECK(width("$x\\$y$") == Catch::Approx(182.0).margin(0.1));
    // Drawing agrees with measuring: no backslash outline.
    CHECK(fm.text_path("\\$5", 100.0).size() == fm.text_path("$5", 100.0).size());
}

TEST_CASE("font commands parse their argument as math", "[mathtext]") {
    const auto width = [](const char* s) { return detail::layout_math(s, 100.0).width; };
    // Widths from mpl (which rounds the box up to whole pixels).
    CHECK(width("\\mathrm{\\mu m}") == Catch::Approx(161.5).margin(0.6));
    CHECK(width("\\mathrm{m^2}") == Catch::Approx(145.5).margin(0.6));
    CHECK(width("\\mathbf{\\alpha}") == Catch::Approx(68.7).margin(0.1));
    CHECK(width("\\mathrm{a-b}") == Catch::Approx(247.5).margin(0.6));
    CHECK(width("\\mathrm{km\\,s^{-1}}") == Catch::Approx(330.5).margin(0.6));
    CHECK(width("\\mathbf{\\sin x}") == Catch::Approx(223.5).margin(0.6)); // \sin stays regular

    const auto same = [](const char* a, const char* b, bool bold = false) {
        const auto pa = detail::layout_math(a, 100.0, bold).path;
        const auto pb = detail::layout_math(b, 100.0, bold).path;
        return pa.size() == pb.size() &&
               std::equal(pa.vertices().begin(), pa.vertices().end(), pb.vertices().begin(),
                          [](Point p, Point q) { return p.x == q.x && p.y == q.y; });
    };
    CHECK(same("\\mathit{x2}", "x2")); // 'it' slants letters only
    CHECK_FALSE(same("\\mathrm{x}", "x"));
    CHECK_FALSE(same("\\mathbf{x}", "\\mathrm{x}")); // bold is really bold
    CHECK(same("\\mathdefault{x2}", "\\mathrm{x2}"));
    CHECK(same("\\mathdefault{x2}", "\\mathbf{x2}", /*bold=*/true)); // the text's own face
    CHECK(same("\\mathrm{\\mathit{x}}", "x"));
    CHECK(same("\\mathrm{x}y", "{\\mathrm{x}}{y}")); // the font ends with the group
    CHECK_THROWS_AS(detail::layout_math("\\mathrm{x", 100.0), ValueError);
}

TEST_CASE("tie and missing glyph diagnostics", "[mathtext]") {
    CHECK(detail::layout_math("a~b", 100.0).width == detail::layout_math("a\\ b", 100.0).width);
    try {
        detail::layout_math("\xE4\xB8\xAD", 100.0);
        FAIL("DejaVu Sans has no U+4E2D");
    } catch (const ValueError& e) {
        CHECK(std::string(e.what()).find("U+4E2D") != std::string::npos);
    }
}
