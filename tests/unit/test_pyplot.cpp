// The pyplot state machine: every wrapper must act on the current axes.
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "graphlib/errors.hpp"
#include "graphlib/pyplot.hpp"
#include "unit/svg_probe.hpp"

namespace plt = graphlib::pyplot;
using graphlib::Axes;
using graphlib::Figure;
using V = std::vector<double>;

namespace {
struct Session { // figures are process-global
    Session() { plt::close_all(); }
    ~Session() { plt::close_all(); }
};
const V kUnit{0.0, 1.0};
} // namespace

TEST_CASE("pyplot creates figures on demand and tracks the current one", "[pyplot]") {
    Session session;
    Figure& f1 = plt::gcf();
    CHECK(&plt::gcf() == &f1);
    Figure& f2 = plt::figure();
    CHECK(&plt::gcf() == &f2);
    CHECK(&plt::figure(1) == &f1); // by number: reactivates
    CHECK(&plt::gcf() == &f1);
}

TEST_CASE("close reactivates the most recently used figure", "[pyplot]") {
    Session session;
    Figure& f1 = plt::figure(1);
    plt::figure(2);
    plt::figure(3);
    plt::figure(1);
    plt::figure(3);
    plt::close(3);
    CHECK(&plt::gcf() == &f1); // not figure 2
    plt::close();
    CHECK(&plt::gcf() == &plt::figure(2));
    CHECK_NOTHROW(plt::close(42)); // unknown numbers are ignored
}

TEST_CASE("sca activates the figure as well", "[pyplot]") {
    Session session;
    Axes& a = plt::figure(1).add_subplot(1, 2, 1);
    plt::subplot(1, 2, 2);
    plt::figure(2);
    plt::sca(a);
    CHECK(&plt::gca() == &a);
    CHECK(&plt::gcf() == &a.figure());
}

TEST_CASE("subplots and subplot", "[pyplot]") {
    Session session;
    auto [fig, axs] = plt::subplots(2, 3, {.sharex = true}, {.figsize = {{8.0, 4.0}}});
    CHECK(fig.figsize[0] == 8.0);
    REQUIRE(axs.size() == 2);
    REQUIRE(axs[0].size() == 3);
    CHECK(&plt::gca() == axs[1][2]);
    CHECK(&plt::subplot(2, 3, 2) == axs[0][1]); // an existing cell is reused
    CHECK(&plt::gca() == axs[0][1]);
    plt::subplot(2, 1, 1); // another grid: a new axes
    CHECK(fig.axes().size() == 7);

    plt::close_all();
    CHECK_THROWS_AS(plt::subplots(0, 1), graphlib::ValueError);
    plt::figure();
    CHECK_THROWS_AS(plt::subplot(1, 1, 2), graphlib::ValueError);
}

TEST_CASE("every wrapper draws on the current axes", "[pyplot]") {
    Session session;
    Axes& ax = plt::gca();
    plt::plot(kUnit, kUnit);
    plt::plot(kUnit, kUnit, {.label = "l"});
    plt::plot(kUnit, "o");
    plt::scatter(kUnit, kUnit);
    plt::bar(kUnit, kUnit);
    plt::bar({"a", "b"}, kUnit);
    plt::barh(kUnit, kUnit);
    plt::hist(kUnit);
    plt::fill_between(kUnit, kUnit);
    plt::fill_between(kUnit, kUnit, kUnit);
    plt::step(kUnit, kUnit);
    plt::axhline(0.5);
    plt::axvline(0.5);
    plt::axhspan(0, 1);
    plt::axvspan(0, 1);
    plt::hlines(kUnit, 0, 1);
    plt::vlines(kUnit, 0, 1);
    plt::errorbar(kUnit, kUnit);
    plt::pcolormesh(kUnit, kUnit, V{1.0});
    plt::contour(kUnit, kUnit, V{0, 1, 2, 3});
    plt::contourf(kUnit, kUnit, V{0, 1, 2, 3});
    plt::imshow(V{0, 1, 2, 3}, 2, 2);
    plt::text(0, 0, "t");
    plt::annotate("a", {0, 0});
    CHECK(plt::legend().axes == &ax);
    plt::xlim(1, 2);
    plt::ylim(3, 4);
    CHECK(ax.get_xlim() == std::pair{1.0, 2.0});
    CHECK(ax.get_ylim() == std::pair{3.0, 4.0});
    plt::xscale("log");
    plt::yscale("log");
    CHECK(ax.xscale() == Axes::Scale::log);
    CHECK(ax.yscale() == Axes::Scale::log);
    plt::cla();
    CHECK(ax.xscale() == Axes::Scale::linear);
    CHECK(plt::gcf().axes().size() == 1);
    const auto pie = plt::pie(kUnit);
    CHECK(pie.wedges.size() == 2);
}

TEST_CASE("text, tick and layout wrappers change the drawing", "[pyplot]") {
    Session session;
    plt::plot(kUnit, kUnit);
    std::string last = svg_probe::render(plt::gcf());
    const auto changes = [&](auto&& call) {
        call();
        std::string now = svg_probe::render(plt::gcf());
        const bool changed = now != last;
        last = std::move(now);
        return changed;
    };
    CHECK(changes([] { plt::title("t"); }));
    CHECK(changes([] { plt::xlabel("x"); }));
    CHECK(changes([] { plt::ylabel("y"); }));
    CHECK(changes([] { plt::suptitle("s"); }));
    CHECK(changes([] { plt::xticks({0.0, 1.0}, {"lo", "hi"}); }));
    CHECK(changes([] { plt::yticks({0.0, 1.0}); }));
    CHECK(changes([] { plt::minorticks_on(); }));
    CHECK(changes([] { plt::grid(); }));
    CHECK(changes([] { plt::tight_layout(); }));
    Axes& host = plt::gca();
    CHECK(changes([] { plt::twinx(); }));
    CHECK(&plt::gca() != &host); // twins become current
    CHECK(changes([] { plt::twiny(); }));
    CHECK(changes([] { plt::colorbar(plt::pcolormesh(kUnit, kUnit, V{1.0})); }));
    CHECK(changes([] { plt::clf(); }));
    CHECK(plt::gcf().axes().empty());
}
