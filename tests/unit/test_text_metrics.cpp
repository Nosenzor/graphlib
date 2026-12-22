#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "text/font_manager.hpp"

using namespace graphlib;
using Catch::Matchers::WithinAbs;
using detail::FontManager;

TEST_CASE("line metrics are ink-based, like mpl get_text_width_height_descent", "[text]") {
    const auto& fm = FontManager::instance();
    const auto x = fm.line_metrics("x", 100.0);
    CHECK_THAT(x.descent, WithinAbs(0.0, 1e-9)); // sits on the baseline
    CHECK_THAT(x.height, WithinAbs(54.7, 0.5));  // DejaVu Sans x-height 0.547 em
    const auto lp = fm.line_metrics("lp", 100.0);
    CHECK(lp.descent > 15.0); // the 'p' tail
    CHECK(lp.height > x.height + lp.descent);
}

TEST_CASE("widths order and scale sensibly", "[text]") {
    const auto& fm = FontManager::instance();
    const double iii = fm.line_metrics("iii", 10.0).width;
    const double mmm = fm.line_metrics("MMM", 10.0).width;
    CHECK(iii < mmm);
    // linear in em size
    CHECK_THAT(fm.line_metrics("MMM", 20.0).width, WithinAbs(2.0 * mmm, 1e-6));
    // bold is wider
    CHECK(fm.line_metrics("MMM", 10.0, /*bold=*/true).width > mmm);
}

TEST_CASE("kerning tightens pairs", "[text]") {
    const auto& fm = FontManager::instance();
    const double av = fm.line_metrics("AVA", 10.0).width;
    const double apart = fm.line_metrics("AAA", 10.0).width - fm.line_metrics("A", 10.0).width +
                         fm.line_metrics("V", 10.0).width;
    CHECK(av < apart); // DejaVu kerns A/V
}

TEST_CASE("UTF-8: unicode minus measures wider than the digit alone", "[text]") {
    const auto& fm = FontManager::instance();
    const auto cps = detail::decode_utf8("−1"); // U+2212 then '1'
    REQUIRE(cps.size() == 2);
    CHECK(cps[0] == char32_t{0x2212});
    CHECK(fm.line_metrics("−1", 10.0).width > fm.line_metrics("1", 10.0).width);
}

TEST_CASE("glyph outlines are non-empty closed paths inside the metrics box", "[text]") {
    const auto& fm = FontManager::instance();
    const Path p = fm.text_path("Ag", 10.0);
    REQUIRE_FALSE(p.empty());
    REQUIRE(p.has_codes());
    const Bbox box = p.get_extents();
    const auto m = fm.line_metrics("Ag", 10.0);
    CHECK(box.x0() >= -0.5);
    CHECK(box.x1() <= m.width + 0.5);
    CHECK_THAT(box.y1(), WithinAbs(m.height - m.descent, 0.05));
    CHECK_THAT(box.y0(), WithinAbs(-m.descent, 0.05)); // 'g' descends below the baseline
    CHECK(box.y0() < -0.5);
}
