#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "graphlib/backend/renderer.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "graphlib/ticker.hpp"
#include "text/mathtext.hpp"

#include "fixtures/fixtures.inc"

using namespace graphlib;

namespace {
bool close(double a, double b) {
    return std::abs(a - b) <= 1e-9 * std::max({1.0, std::abs(a), std::abs(b)});
}

/// Collects the text drawn inside the minor tick groups.
class TickTextRecorder final : public Renderer {
public:
    TickTextRecorder() : Renderer(72.0) {}
    void draw_path(const GraphicsContext&, const Path&, const Affine2D&,
                   const std::optional<Color>&) override {}
    void draw_text(const GraphicsContext&, Point pos, std::string_view text, const FontProperties&,
                   double, HAlign, VAlign) override {
        finite = finite && std::isfinite(pos.x) && std::isfinite(pos.y);
        if (group_ == "xtick_minor" || group_ == "ytick_minor") {
            minor.emplace_back(std::string(text), pos);
        }
    }
    void draw_image(const GraphicsContext&, const Bbox&, const ImageBuffer&, Interp,
                    const std::optional<Affine2D>&) override {}
    [[nodiscard]] Size canvas_size() const override { return {460.8, 345.6}; }
    void open_group(std::string_view tag, std::string_view) override { group_ = tag; }
    void close_group() override { group_.clear(); }

    std::vector<std::pair<std::string, Point>> minor;
    bool finite = true; // every text position so far

private:
    std::string group_;
};
} // namespace

TEST_CASE("log-scale ticks match the matplotlib oracle", "[log]") {
    for (const auto& c : fixtures::log_ticks) {
        INFO("range [" << c.vmin << ", " << c.vmax << "]");
        Figure fig;
        Axes& ax = fig.add_subplot();
        ax.set_xscale("log");
        ax.set_xlim(c.vmin, c.vmax);
        // Compare untrimmed locator output (the fixture records get_xticks()).
        LogLocator loc;
        loc.set_tick_space(9); // default axes width -> 9, like the oracle run
        const auto got = loc.tick_values(c.vmin, c.vmax);
        REQUIRE(got.size() == c.major.size());
        for (size_t i = 0; i < got.size(); ++i) {
            INFO("major " << i);
            CHECK(close(got[i], c.major[i]));
        }
        // Minor subs: the fixture records the untrimmed locator output too.
        LogLocator minor_loc{/*minor_subs=*/true};
        minor_loc.set_tick_space(9);
        const auto minor = minor_loc.tick_values(c.vmin, c.vmax);
        REQUIRE(minor.size() == c.minor.size());
        for (size_t i = 0; i < minor.size(); ++i) {
            INFO("minor " << i << " got " << minor[i] << " want " << c.minor[i]);
            CHECK(close(minor[i], c.minor[i]));
        }
    }
}

TEST_CASE("log labels are mpl's mathtext", "[log]") {
    for (const auto& c : fixtures::log_ticks) {
        INFO("range [" << c.vmin << ", " << c.vmax << "]");
        CHECK(LogFormatter{}.format_ticks(c.major, c.vmin, c.vmax) == c.labels);
    }
}

TEST_CASE("\\mathdefault typesets its argument upright through the normal parser", "[log]") {
    const double em = 100.0;
    const auto width = [&](const char* tex) { return detail::layout_math(tex, em).width; };
    CHECK(width("\\mathdefault{2\\times10^{-3}}") == width("2\\times10^{-3}"));
    CHECK(width("\\mathdefault{abc}") == width("\\mathrm{abc}"));
    CHECK(width("\\mathdefault{x}x") == width("\\mathrm{x}x")); // the style ends with the group
    CHECK_THROWS_AS(width("\\mathdefault{10"), ValueError);
    CHECK_THROWS_AS(width("\\mathdefault 10"), ValueError);
}

TEST_CASE("LogLocator::nonsingular matches the matplotlib oracle", "[log]") {
    const LogLocator locator;
    for (const auto& c : fixtures::singular_limits) {
        if (c.kind != "log") {
            continue;
        }
        INFO("[" << c.vmin << ", " << c.vmax << "]");
        const auto [lo, hi] = locator.nonsingular(c.vmin, c.vmax);
        CHECK(close(lo, c.lo));
        CHECK(close(hi, c.hi));
    }
}

TEST_CASE("LogLocator yields no ticks for limits it cannot use", "[log]") {
    const double inf = std::numeric_limits<double>::infinity();
    for (const bool minor : {false, true}) {
        LogLocator locator{minor};
        for (const double minpos : {0.0, inf}) { // unset, and an axes without data
            locator.set_minpos(minpos);
            CHECK(locator.tick_values(0.0, 1.0).empty());
            CHECK(locator.tick_values(-2.0, -1.0).empty());
            CHECK(locator.tick_values(1.0, inf).empty());
        }
        locator.set_minpos(0.01); // mpl: a nonpositive limit starts at minpos
        CHECK(locator.tick_values(0.0, 1.0) == locator.tick_values(0.01, 1.0));
    }
}

TEST_CASE("an empty log axes does not make the figure undrawable", "[log]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.set_xscale("log"); // y stays linear and has labels to place
    TickTextRecorder rec;
    CHECK_NOTHROW(fig.draw(rec));
    CHECK(rec.finite); // NaN glyph outlines hang the raster backend
}

TEST_CASE("minor tick labels are drawn at the minor pad", "[log]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.set_yscale("log");
    ax.set_ylim(2, 8);
    TickTextRecorder rec;
    fig.draw(rec);
    REQUIRE(rec.minor.size() == 4); // 2, 3, 4 and 6
    CHECK(rec.minor[3].first == "$\\mathdefault{6\\times10^{0}}$");
    // rc ytick.minor.size + ytick.minor.pad left of the axes box, in points
    const double edge = ax.bbox_pixels(rec.canvas_size()).x0();
    CHECK(close(rec.minor[3].second.x, edge - (2.0 + 3.4)));
}

TEST_CASE("inner shared axes hide their minor tick labels", "[log]") {
    Figure fig;
    const auto grid = fig.subplots(1, 2, {.sharey = true});
    for (Axes* ax : grid[0]) {
        ax->set_yscale("log");
    }
    grid[0][0]->set_ylim(2, 8);
    TickTextRecorder rec;
    fig.draw(rec);
    CHECK(rec.minor.size() == 4); // from the left axes only
}

TEST_CASE("tight_layout makes room for minor tick labels", "[log]") {
    const auto left_edge = [](double lo, double hi) {
        Figure fig;
        Axes& ax = fig.add_subplot();
        ax.set_yscale("log");
        ax.set_ylim(lo, hi);
        fig.tight_layout();
        return ax.bbox_pixels({460.8, 345.6}).x0();
    };
    CHECK(left_edge(2, 8) > left_edge(1, 100) + 10.0); // "6x10^0" against "10^2"
}

TEST_CASE("AutoMinorLocator follows a replaced major locator", "[minor]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    ax.minorticks_on();
    ax.set_xticks({0.0, 0.5, 1.0}); // destroys the locator minorticks_on() saw
    ax.set_xlim(0.0, 1.0);
    const auto minor = ax.xaxis().compute_minor_ticks(ax);
    const std::vector<double> want{0.1, 0.2, 0.3, 0.4, 0.6, 0.7, 0.8, 0.9};
    REQUIRE(minor.size() == want.size());
    for (size_t i = 0; i < want.size(); ++i) {
        CHECK(close(minor[i], want[i]));
    }
}

TEST_CASE("AutoMinorLocator matches the matplotlib oracle", "[minor]") {
    for (const auto& c : fixtures::minor_ticks) {
        INFO("range [" << c.vmin << ", " << c.vmax << "]");
        Figure fig;
        Axes& ax = fig.add_subplot();
        ax.set_xlim(c.vmin, c.vmax);
        ax.minorticks_on();
        const auto minor = ax.xaxis().compute_minor_ticks(ax);
        REQUIRE(minor.size() == c.minor.size());
        for (size_t i = 0; i < minor.size(); ++i) {
            INFO("minor " << i << " got " << minor[i] << " want " << c.minor[i]);
            CHECK(close(minor[i], c.minor[i]));
        }
    }
}

TEST_CASE("AutoMinorLocator gives up on majors too dense for the view", "[minor]") {
    const FixedLocator major{{0.0, 1e-12}};
    CHECK(AutoMinorLocator{&major}.tick_values(1e9, 1e9 + 1.0).empty());
}

TEST_CASE("log autoscale clips to positive data with log-space margins", "[log]") {
    Figure fig;
    Axes& ax = fig.add_subplot();
    const std::vector<double> x{1.0, 10.0, 100.0, 1000.0};
    ax.plot(x, x);
    ax.set_xscale("log");
    const auto [x0, x1] = ax.get_xlim();
    // mpl: margins in log space -> factor 10^(3*0.05) ≈ 1.4125 on each side
    CHECK(close(x0, std::pow(10.0, 0.0 - 0.15)));
    CHECK(close(x1, std::pow(10.0, 3.0 + 0.15)));

    Axes& ax2 = fig.add_axes(Bbox::from_extents(0.1, 0.1, 0.9, 0.9));
    const std::vector<double> mixed_x{-5.0, 0.5, 8.0}; // nonpositive data present
    ax2.plot(mixed_x, mixed_x);
    ax2.set_yscale("log");
    const auto [y0, y1] = ax2.get_ylim();
    CHECK(y0 > 0.0); // clipped to minpos
    CHECK(y0 < 0.5);
    CHECK(y1 > 8.0);
}
