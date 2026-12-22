#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <variant>
#include <vector>

#include "fixtures/figures.inc"
#include "graphlib/backend/svg.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"
#include "graphlib/rc.hpp"
#include "graphlib/style.hpp"

using namespace graphlib;

namespace {
// Every test that touches rc restores the defaults on exit.
struct StyleGuard {
    ~StyleGuard() { style::use("default"); }
};
} // namespace

TEST_CASE("rc defaults mirror matplotlib", "[rc]") {
    StyleGuard guard;
    CHECK(rc().number("lines.linewidth") == 1.5);
    CHECK(rc().flag("axes.grid") == false);
    CHECK(rc().str("legend.loc") == "best");
    CHECK(rc().color("grid.color") == to_color("#b0b0b0"));
    CHECK(rc().color_cycle().front() == to_color("#1f77b4"));
    CHECK(rc().fontsize("axes.titlesize") == 12.0); // 'large' = 1.2 x 10
    CHECK(rc().fontsize("font.size") == 10.0);
}

TEST_CASE("rc set/get, unknown keys, type mismatches", "[rc]") {
    StyleGuard guard;
    rc().set("lines.linewidth", 3.0);
    CHECK(rc().number("lines.linewidth") == 3.0);
    rc().set("axes.titlesize", 20.0); // numeric override of a named size
    CHECK(rc().fontsize("axes.titlesize") == 20.0);
    CHECK_THROWS_AS(rc().set("lines.linewdith", 1.0), KeyError); // typo fails loudly
    CHECK_THROWS_AS(rc().at("nope.nope"), KeyError);
    CHECK_THROWS_AS(rc().set("lines.linewidth", std::string("thick")), ValueError);
    rc().reset();
    CHECK(rc().number("lines.linewidth") == 1.5);
}

TEST_CASE("style::use applies sheets and artists capture rc at creation", "[rc][style]") {
    StyleGuard guard;

    style::use("ggplot");
    CHECK(rc().flag("axes.grid") == true);
    CHECK(rc().color("axes.facecolor") == to_color("#E5E5E5"));
    {
        Figure fig;
        Axes& ax = fig.add_subplot();
        const std::vector<double> v{0.0, 1.0};
        Line2D& l = ax.plot(v, v);
        CHECK(l.color == to_color("#E24A33")); // ggplot cycle
    }

    style::use("default"); // sheets overlay: start over
    style::use("dark_background");
    CHECK(rc().color("figure.facecolor") == to_color("black"));
    {
        Figure fig; // captures rc at creation
        CHECK(fig.facecolor == to_color("black"));
        Line2D& l =
            fig.add_subplot().plot(std::vector<double>{0.0, 1.0}, std::vector<double>{0.0, 1.0});
        CHECK(l.color == to_color("#8dd3c7"));
    }

    style::use("default");
    Figure fig;
    CHECK(fig.facecolor == to_color("white"));

    CHECK_THROWS_AS(style::use("solarized"), KeyError);
}

TEST_CASE("every rc key matches matplotlib under every style sheet", "[rc][style][oracle]") {
    StyleGuard guard;
    std::string active;
    for (const auto& c : fixtures::rc_values) {
        if (c.style != active) {
            active = c.style;
            style::use("default");
            style::use(active);
        }
        CAPTURE(c.style, c.key);
        const RcValue& value = rc().at(c.key);
        switch (c.kind) {
        case 'b':
            REQUIRE(std::holds_alternative<bool>(value));
            CHECK(std::get<bool>(value) == (c.number != 0.0));
            break;
        case 'n':
            REQUIRE(std::holds_alternative<double>(value));
            CHECK(std::abs(std::get<double>(value) - c.number) < 1e-9);
            break;
        case 's': {
            REQUIRE(std::holds_alternative<std::string>(value));
            const std::string& text = std::get<std::string>(value);
            CHECK((text == c.text || to_hex(to_color(text)) == c.text));
            break;
        }
        case 'v': {
            const auto& list = std::get<std::vector<double>>(value);
            REQUIRE(list.size() == c.list.size());
            for (size_t i = 0; i < list.size(); ++i) {
                CHECK(list[i] == std::stod(c.list[i]));
            }
            break;
        }
        default: {
            const auto cycle = rc().color_cycle();
            REQUIRE(cycle.size() == c.list.size());
            for (size_t i = 0; i < cycle.size(); ++i) {
                CHECK(to_hex(cycle[i]) == c.list[i]);
            }
        }
        }
    }
    CHECK(style::available().size() == 3);
}

TEST_CASE("style::use overlays the current settings", "[rc][style]") {
    StyleGuard guard;
    rc().set("lines.linewidth", 3.0);
    CHECK_THROWS_AS(style::use("bogus"), KeyError);
    CHECK(rc().number("lines.linewidth") == 3.0); // a failed call changes nothing
    style::use("ggplot");
    CHECK(rc().number("lines.linewidth") == 3.0); // not in the sheet
    style::use("default");
    CHECK(rc().number("lines.linewidth") == 1.5);
}

TEST_CASE("RcParams::set validates values, not only types", "[rc]") {
    StyleGuard guard;
    using Strings = std::vector<std::string>;
    CHECK_THROWS_AS(rc().set("axes.prop_cycle", Strings{}), ValueError);
    CHECK_THROWS_AS(rc().set("axes.prop_cycle", Strings{"red", "bogus"}), ValueError);
    CHECK_THROWS_AS(rc().set("axes.prop_cycle", Strings{"C1"}), ValueError); // self-reference
    CHECK_THROWS_AS(rc().set("figure.figsize", std::vector<double>{6.0}), ValueError);
    CHECK_THROWS_AS(rc().set("axes.facecolor", std::string("bogus")), ValueError);
    CHECK_THROWS_AS(rc().set("axes.titlesize", std::string("huge")), ValueError);
    CHECK(rc().color_cycle().size() == 10); // rejected values are not stored
    CHECK(rc().number("axes.linewidth") == 0.8);

    rc().set("axes.titlesize", 20.0); // a number and back to a name
    rc().set("axes.titlesize", std::string("small"));
    CHECK(std::abs(rc().fontsize("axes.titlesize") - 8.33) < 1e-12);
    CHECK_NOTHROW(rc().set("scatter.edgecolors", std::string("face")));
    CHECK_NOTHROW(rc().set("axes.axisbelow", false));
    CHECK_NOTHROW(rc().set("axes.axisbelow", std::string("line")));
    CHECK_THROWS_AS(rc().flag("lines.linewidth"), ValueError); // typed accessors
    CHECK_THROWS_AS(rc().number("axes.grid"), ValueError);
    CHECK_THROWS_AS(rc().str("axes.grid"), ValueError);
}

TEST_CASE("an axes keeps the style it was created under", "[rc][style]") {
    StyleGuard guard;
    style::use("dark_background");
    Figure fig;
    fig.add_subplot().plot(std::vector<double>{0.0, 1.0}, std::vector<double>{0.0, 1.0},
                           {.label = "a"});
    fig.axes()[0]->legend();
    fig.axes()[0]->grid();
    const auto render = [&] {
        SvgRenderer svg(460.8, 345.6);
        fig.draw(svg);
        return svg.finalize();
    };
    const std::string dark = render();
    style::use("default");
    CHECK(render() == dark);
}

TEST_CASE("every layout rc key reaches the axes that uses it", "[rc][layout]") {
    StyleGuard guard;
    const auto render = [] {
        Figure fig;
        Axes& ax = fig.add_subplot();
        ax.plot(std::vector<double>{0.0, 1.0}, std::vector<double>{0.0, 1e7}, {.label = "a"});
        ax.set_ylabel("y");
        ax.set_title("t");
        ax.legend({.loc = "upper left"});
        SvgRenderer svg(460.8, 345.6);
        fig.draw(svg);
        return svg.finalize();
    };
    const std::string base = render();
    for (const char* key : {"legend.borderpad", "legend.borderaxespad", "axes.titlepad",
                            "axes.labelpad", "xtick.major.pad", "ytick.major.size",
                            "ytick.major.width", "xtick.major.size", "axes.linewidth"}) {
        CAPTURE(key);
        const double old = rc().number(key);
        rc().set(key, old + 5.0);
        CHECK(render() != base);
        rc().set(key, old);
    }
    CHECK(render() == base);
}
