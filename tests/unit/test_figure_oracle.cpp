// Whole figures against matplotlib: view limits after every kind of plotting
// call, and where every drawn text lands. The scenarios are twins of
// tests/fixtures/figure_cases.py.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "core/warn.hpp"
#include "fixtures/figures.inc"
#include "graphlib/backend/renderer.hpp"
#include "text/text_layout.hpp"
#include "unit/figure_scenarios.hpp"

using namespace graphlib;
using Catch::Matchers::WithinAbs;

namespace {

// Records the window extent of every text; draws nothing.
class TextRecorder : public Renderer {
public:
    TextRecorder(double width, double height) : Renderer(72.0), size_{width, height} {}

    void draw_path(const GraphicsContext&, const Path&, const Affine2D&,
                   const std::optional<Color>&) override {}
    void draw_image(const GraphicsContext&, const Bbox&, const ImageBuffer&, Interp,
                    const std::optional<Affine2D>&) override {}
    void draw_text(const GraphicsContext&, Point pos, std::string_view text,
                   const FontProperties& font, double angle_deg, HAlign ha, VAlign va) override {
        const auto layout =
            detail::layout_text(text, points_to_pixels(font.size_pt), font.bold, ha, va, angle_deg);
        const Bbox b = layout.bbox_at(pos);
        texts.push_back({std::string(text), {b.x0(), b.y0(), b.x1(), b.y1()}});
    }
    [[nodiscard]] Size canvas_size() const override { return size_; }

    std::vector<fixtures::DrawnText> texts;

private:
    Size size_;
};

double distance(const std::array<double, 4>& a, const std::array<double, 4>& b) {
    double worst = 0.0;
    for (size_t i = 0; i < 4; ++i) {
        worst = std::max(worst, std::abs(a[i] - b[i]));
    }
    return worst;
}

} // namespace

TEST_CASE("view limits match matplotlib after every plotting call", "[axes][oracle]") {
    REQUIRE(scenarios::view_limits().size() == fixtures::view_limits.size());
    for (const auto& expected : fixtures::view_limits) {
        DYNAMIC_SECTION(expected.name) {
            Figure fig;
            scenarios::view_limits().at(expected.name)(fig);
            REQUIRE(fig.axes().size() == expected.axes.size());
            for (size_t i = 0; i < expected.axes.size(); ++i) {
                CAPTURE(i);
                const fixtures::AxesView& want = expected.axes[i];
                const Axes& ax = *fig.axes()[i];
                const auto [x0, x1] = ax.get_xlim();
                const auto [y0, y1] = ax.get_ylim();
                const auto near = [](double v) { return WithinAbs(v, 1e-8 * (1 + std::abs(v))); };
                CHECK_THAT(x0, near(want.xlim[0]));
                CHECK_THAT(x1, near(want.xlim[1]));
                CHECK_THAT(y0, near(want.ylim[0]));
                CHECK_THAT(y1, near(want.ylim[1]));
                CHECK((y0 > 0.0) == (want.ylim[0] > 0.0)); // 1e-307 is near 0, but not 0
                CHECK((ax.xscale() == Axes::Scale::log) == want.xlog);
                CHECK((ax.yscale() == Axes::Scale::log) == want.ylog);
            }
        }
    }
}

TEST_CASE("every text and axes box lands where matplotlib puts it", "[layout][oracle]") {
    REQUIRE(scenarios::figure_texts().size() == fixtures::figure_texts.size());
    for (const auto& expected : fixtures::figure_texts) {
        DYNAMIC_SECTION(expected.name) {
            Figure fig;
            scenarios::figure_texts().at(expected.name)(fig);
            TextRecorder rec(fig.figsize[0] * 72.0, fig.figsize[1] * 72.0);
            fig.draw(rec);

            REQUIRE(fig.axes().size() == expected.axes.size());
            for (size_t i = 0; i < expected.axes.size(); ++i) {
                const Bbox b = fig.axes()[i]->bbox_pixels(rec.canvas_size());
                CAPTURE(i, expected.axes[i]);
                CHECK(distance({b.x0(), b.y0(), b.x1(), b.y1()}, expected.axes[i]) < 0.01);
            }

            // Text metrics come from another rasterizer (stb_truetype, unhinted):
            // a quarter pixel covers it, a wrong pad or anchor does not fit in it.
            constexpr double kTol = 0.25;
            for (const auto& want : expected.texts) {
                auto best = rec.texts.end();
                for (auto it = rec.texts.begin(); it != rec.texts.end(); ++it) {
                    if (it->s == want.s &&
                        (best == rec.texts.end() ||
                         distance(it->box, want.box) < distance(best->box, want.box))) {
                        best = it;
                    }
                }
                CAPTURE(want.s, want.box);
                if (best == rec.texts.end()) {
                    FAIL_CHECK("not drawn");
                    continue;
                }
                CAPTURE(best->box);
                CHECK(distance(best->box, want.box) < kTol);
                rec.texts.erase(best);
            }
            for (const auto& extra : rec.texts) {
                CAPTURE(extra.box);
                FAIL_CHECK("matplotlib does not draw '" << extra.s << "'");
            }
        }
    }
}
