#pragma once
// The C++ half of tests/fixtures/figure_cases.py: every scenario there is built
// here under the same name.
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "graphlib/dates.hpp"
#include "graphlib/figure.hpp"

namespace scenarios {

using graphlib::Axes;
using graphlib::Figure;
using Build = std::function<void(Figure&)>;
using V = std::vector<double>;

inline constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
inline constexpr double kInf = std::numeric_limits<double>::infinity();

inline Build single(std::function<void(Axes&)> fn) {
    return [fn = std::move(fn)](Figure& fig) { fn(fig.add_subplot()); };
}

inline const std::map<std::string, Build>& view_limits() {
    static const V grid{0, 1, 2};
    static const V z{0, 1, 2, 1, 3, 2, 2, 1, 0};
    static const V unit{0, 1};
    static const V image{0, 1, 2, 3};
    static const std::map<std::string, Build> cases = {
        {"plot", single([](Axes& ax) { ax.plot(V{0, 1, 2}, V{3, -1, 4}); })},
        {"plot_empty", single([](Axes& ax) { ax.plot(V{}, V{}); })},
        {"plot_single_point", single([](Axes& ax) { ax.plot(V{5}, V{5}); })},
        {"plot_nan", single([](Axes& ax) { ax.plot(V{0, 1, 2}, V{kNan, 1, 2}); })},
        {"plot_inf", single([](Axes& ax) { ax.plot(V{0, 1, 2}, V{0, kInf, 3}); })},
        {"scatter_inf", single([](Axes& ax) { ax.scatter(V{0, 1, 2}, V{0, kInf, 3}); })},
        {"bar_inf", single([](Axes& ax) { ax.bar(V{0, 1, 2}, V{1, kInf, 3}); })},
        {"bar_nan", single([](Axes& ax) { ax.bar(V{0, 1, 2}, V{1, kNan, 3}); })},
        {"bar", single([](Axes& ax) { ax.bar(V{0, 1, 2}, V{1, 5, 3}); })},
        {"bar_negative_bottom",
         single([](Axes& ax) { ax.bar(V{0, 1}, V{-1, 2}, {.bottom = 1.0}); })},
        {"barh", single([](Axes& ax) { ax.barh(V{0, 1}, V{3, 4}); })},
        {"hist", single([](Axes& ax) { ax.hist(V{kNan, 1, 2, 2, 3, 3, 3}); })},
        {"hist_empty", single([](Axes& ax) { ax.hist(V{}); })},
        {"fill_between_nan",
         single([](Axes& ax) { ax.fill_between(V{0, 1, 2, 3, 4}, V{1, 2, kNan, 3, 4}); })},
        {"axhline_only_inside", single([](Axes& ax) { ax.axhline(0.5); })},
        {"axhline_inside_then_plot", single([](Axes& ax) {
             ax.axhline(0.5);
             ax.plot(unit, V{0.6, 0.7});
         })},
        {"axhline_only", single([](Axes& ax) { ax.axhline(5); })},
        {"axhline_then_plot", single([](Axes& ax) {
             ax.axhline(5);
             ax.plot(V{10, 11}, unit);
         })},
        {"axhline_twice", single([](Axes& ax) {
             ax.plot(unit, unit);
             ax.axhline(5);
             ax.axhline(-5);
         })},
        {"axhline_axvline", single([](Axes& ax) {
             ax.plot(unit, unit);
             ax.axhline(5);
             ax.axvline(7);
         })},
        {"axhspan_only", single([](Axes& ax) { ax.axhspan(2, 5); })},
        {"axhspan_then_plot", single([](Axes& ax) {
             ax.axhspan(2, 5);
             ax.plot(unit, unit);
         })},
        {"axvspan_then_plot", single([](Axes& ax) {
             ax.axvspan(2, 5);
             ax.plot(unit, unit);
         })},
        {"axhspan_then_axhline", single([](Axes& ax) {
             ax.plot(unit, unit);
             ax.axhspan(4, 8);
             ax.axhline(0.5);
         })},
        {"contour", single([](Axes& ax) { ax.contour(grid, grid, z); })},
        {"contour_then_plot", single([](Axes& ax) {
             ax.contour(grid, grid, z);
             ax.plot(unit, unit);
         })},
        {"contour_then_axhline", single([](Axes& ax) {
             ax.contour(grid, grid, z);
             ax.axhline(1);
         })},
        {"contourf", single([](Axes& ax) { ax.contourf(grid, grid, z); })},
        {"errorbar", single([](Axes& ax) {
             const V yerr{0.5};
             const V xerr{0.1, 0.2};
             ax.errorbar(unit, V{1, 2}, {.yerr = yerr, .xerr = xerr, .capsize = 3.0});
         })},
        {"errorbar_none", single([](Axes& ax) {
             const V yerr{0.5};
             ax.errorbar(unit, V{1, 2}, {.yerr = yerr, .fmt = "none"});
         })},
        {"pie_radius", single([](Axes& ax) { ax.pie(V{1, 2, 3}, {.radius = 2.0}); })},
        {"imshow", single([](Axes& ax) { ax.imshow(image, 2, 2); })},
        {"imshow_then_plot", single([](Axes& ax) {
             ax.imshow(image, 2, 2);
             ax.plot(V{0, 5}, V{0, 7});
         })},
        {"imshow_keeps_xlim", single([](Axes& ax) {
             ax.set_xlim(0, 1);
             ax.imshow(image, 2, 2);
         })},
        {"plot_then_imshow", single([](Axes& ax) {
             ax.plot(V{0, 9}, V{0, 9});
             ax.imshow(image, 2, 2);
         })},
        {"set_xlim_identical", single([](Axes& ax) { ax.set_xlim(5, 5 + 1e-15); })},
        {"set_xlim_inverted", single([](Axes& ax) {
             ax.set_xlim(3, 1);
             ax.plot(V{0, 9}, unit);
         })},
        {"log_empty", single([](Axes& ax) { ax.set_yscale("log"); })},
        {"plot_empty_then_log", single([](Axes& ax) {
             ax.plot(V{}, V{});
             ax.set_yscale("log");
         })},
        {"plot_nan_then_log", single([](Axes& ax) {
             ax.plot(V{1, 2}, V{kNan, kNan});
             ax.set_yscale("log");
         })},
        {"log_then_empty_then_linear", single([](Axes& ax) {
             ax.set_yscale("log");
             ax.plot(V{}, V{});
             ax.set_yscale("linear");
         })},
        {"log_single_value", single([](Axes& ax) {
             ax.plot(unit, V{5, 5});
             ax.set_yscale("log");
         })},
        {"log_nonpositive_data", single([](Axes& ax) {
             ax.plot(V{0, 1, 2}, V{-1, 0.5, 20});
             ax.set_yscale("log");
         })},
        {"log_all_negative", single([](Axes& ax) {
             ax.plot(unit, V{-1, -2});
             ax.set_yscale("log");
         })},
        {"log_ylim_zero", single([](Axes& ax) {
             ax.plot(V{0, 1, 2}, V{1, 2, 30});
             ax.set_yscale("log");
             ax.set_ylim(0, 100);
         })},
        {"log_ylim_negative", single([](Axes& ax) {
             ax.plot(V{0, 1, 2}, V{1, 2, 30});
             ax.set_yscale("log");
             ax.set_ylim(-5, 100);
         })},
        {"log_bar", single([](Axes& ax) {
             ax.bar(unit, V{1, 20});
             ax.set_yscale("log");
         })},
        {"log_and_back", single([](Axes& ax) {
             ax.plot(unit, V{1, 100});
             ax.set_yscale("log");
             ax.set_yscale("linear");
         })},
        {"xticks_widen", single([](Axes& ax) {
             ax.plot(unit, unit);
             ax.set_xticks({0, 1, 2, 3});
         })},
        {"xticks_widen_inverted", single([](Axes& ax) {
             ax.set_xlim(10, 0);
             ax.set_xticks({-2, 15});
         })},
        {"xticks_then_plot", single([](Axes& ax) {
             ax.set_xticks({0, 5});
             ax.plot(unit, unit);
         })},
        {"categorical_bars", single([](Axes& ax) {
             ax.bar({"a", "b", "c"}, V{1, 2, 3});
             ax.bar({"b", "d"}, V{5, 6});
         })},
        {"date_single", single([](Axes& ax) {
             ax.xaxis_date();
             ax.plot(V{18628}, V{1}); // 2021-01-01
         })},
        {"xaxis_date_after_plot", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.xaxis_date();
         })},
        {"xaxis_date_twice", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.xaxis_date();
             ax.xaxis_date();
         })},
        {"xaxis_date_range", single([](Axes& ax) {
             ax.plot(V{18628, 18638}, V{1, 2});
             ax.xaxis_date();
         })},
        {"xaxis_date_empty", single([](Axes& ax) { ax.xaxis_date(); })},
        {"xaxis_date_empty_plot", single([](Axes& ax) {
             ax.plot(V{}, V{});
             ax.xaxis_date();
         })},
        {"xaxis_date_keeps_xlim", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.set_xlim(1, 2);
             ax.xaxis_date();
         })},
        {"xaxis_date_keeps_xticks", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.set_xticks({18000, 20500});
             ax.xaxis_date();
         })},
        {"xaxis_date_log_after_plot", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.set_xscale("log");
             ax.xaxis_date();
         })},
        {"xaxis_date_log_before_plot", single([](Axes& ax) {
             ax.set_xscale("log");
             ax.plot(V{18628}, V{1});
             ax.xaxis_date();
         })},
        {"xaxis_date_scatter", single([](Axes& ax) {
             ax.scatter(V{18628}, V{1});
             ax.xaxis_date();
         })},
        {"xaxis_date_bar", single([](Axes& ax) {
             ax.bar(V{18628}, V{3});
             ax.xaxis_date();
         })},
        {"xaxis_date_after_ylim", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.set_ylim(0, 5);
             ax.xaxis_date();
         })},
        {"xaxis_date_after_yticks", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.set_yticks({0, 1, 2});
             ax.xaxis_date();
         })},
        {"xaxis_date_after_yscale", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.set_yscale("log");
             ax.xaxis_date();
         })},
        {"xaxis_date_after_axhline", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.axhline(1);
             ax.xaxis_date();
         })},
        {"xaxis_date_after_axvline", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.axvline(20000);
             ax.xaxis_date();
         })},
        {"xaxis_date_after_twinx", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.twinx();
             ax.xaxis_date();
         })},
        {"xaxis_date_after_twiny", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.twiny();
             ax.xaxis_date();
         })},
        {"xaxis_date_after_axhspan", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.axhspan(0, 1);
             ax.xaxis_date();
         })},
        {"xaxis_date_ylim_then_plot", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.set_ylim(0, 5);
             ax.plot(V{18628}, V{2});
             ax.xaxis_date();
         })},
        {"xaxis_date_then_linear", single([](Axes& ax) {
             ax.plot(V{18628}, V{1});
             ax.xaxis_date();
             ax.set_xscale("linear");
         })},
        {"xaxis_date_then_log_again", single([](Axes& ax) {
             ax.set_xscale("log");
             ax.plot(V{18628}, V{1});
             ax.xaxis_date();
             ax.set_xscale("log");
         })},
        {"xaxis_date_empty_then_linear", single([](Axes& ax) {
             ax.xaxis_date();
             ax.set_xscale("linear");
         })},
        {"xaxis_date_clear", single([](Axes& ax) {
             ax.plot(V{18000}, V{1});
             ax.clear();
             ax.plot(V{18628}, V{1});
             ax.xaxis_date();
         })},
        {"xaxis_date_sharex_cleared",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 1, {.sharex = true});
             axs[0][0]->plot(V{18628}, V{1});
             axs[1][0]->plot(V{18638}, V{1});
             axs[1][0]->clear();
             axs[0][0]->xaxis_date();
         }},
        {"xaxis_date_drawn",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.plot(V{18628}, V{1});
             fig.tight_layout();
             ax.xaxis_date();
         }},
        {"xaxis_date_sharex",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 1, {.sharex = true});
             axs[0][0]->plot(V{18628}, V{1});
             axs[1][0]->xaxis_date();
         }},
        {"xaxis_date_twinx",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.plot(V{18628}, V{1});
             Axes& twin = ax.twinx();
             twin.plot(V{18628}, V{5});
             twin.xaxis_date();
         }},
        {"twinx_log",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.set_xscale("log");
             ax.plot(V{1, 10, 100}, V{1, 2, 3});
             ax.twinx().plot(V{1, 10, 100}, V{30, 20, 10});
         }},
        {"twinx_linear",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.plot(V{0, 4}, V{1, 2});
             ax.twinx().plot(V{1, 10}, V{30, 20});
         }},
        {"twiny",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.set_yscale("log");
             ax.plot(V{0, 4}, V{1, 200});
             ax.twiny().plot(V{1, 10}, V{3, 2000});
         }},
        {"sharex_log",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 1, {.sharex = true});
             axs[0][0]->set_xscale("log");
             axs[0][0]->plot(V{0.01, 10}, V{1, 2});
             axs[1][0]->plot(V{1, 1000}, V{1, 2});
         }},
        {"sharey_minpos",
         [](Figure& fig) {
             auto axs = fig.subplots(1, 2, {.sharey = true});
             axs[0][0]->plot(unit, V{0, 10});
             axs[0][1]->plot(unit, V{1e-3, 1});
             axs[0][0]->set_yscale("log");
         }},
        {"sharey_sticky",
         [](Figure& fig) {
             auto axs = fig.subplots(1, 2, {.sharey = true});
             axs[0][0]->bar(unit, V{1, 2});
             axs[0][1]->plot(unit, V{1, 2});
         }},
        {"sharex_set_lim",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 1, {.sharex = true});
             axs[0][0]->set_xlim(2, 5);
             axs[1][0]->plot(V{0, 10}, unit);
         }},
        {"sharex_xticks",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 1, {.sharex = true});
             axs[0][0]->plot(unit, unit);
             axs[0][0]->set_xticks({0, 1, 2, 3});
         }},
        {"mesh_twin",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.pcolormesh(grid, grid, V{1, 2, 3, 4});
             ax.twinx().plot(V{0, 2}, V{5, 6});
         }},
        {"sharex_categories",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 1, {.sharex = true});
             axs[0][0]->bar({"a", "b"}, V{1, 2});
             axs[1][0]->bar({"b", "c"}, V{3, 4});
         }},
        {"twinx_categories",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.bar({"a", "b"}, V{1, 2});
             ax.twinx().bar({std::string("c")}, V{3});
         }},
        {"log_overflow", single([](Axes& ax) {
             ax.plot(unit, V{1e-300, 1e300});
             ax.set_yscale("log");
         })},
        {"log_underflow", single([](Axes& ax) {
             ax.set_yscale("log");
             ax.plot(unit, V{1e-307, 1e200});
         })},
        {"log_one_side", single([](Axes& ax) {
             ax.set_yscale("log");
             ax.plot(unit, V{1, 1e300});
         })},
        {"vlines_then_log", single([](Axes& ax) {
             ax.vlines(V{5000, 6e7}, 1, 2);
             ax.set_xscale("log");
         })},
    };
    return cases;
}

inline void set_labels(Axes& ax) {
    ax.set_title("Title");
    ax.set_xlabel("x label");
    ax.set_ylabel("y label");
}

inline void suptitle_grid(Figure& fig) {
    double top = 1.0;
    for (auto& row : fig.subplots(2, 2)) {
        for (Axes* ax : row) {
            ax->plot(V{0, 1}, V{0, top});
            set_labels(*ax);
            top *= 10.0;
        }
    }
    fig.suptitle("Suptitle");
}

inline void tick_owner_after_scale(Figure& fig, int cols) {
    auto axs = fig.subplots(1, cols, {.sharey = true})[0];
    axs.back()->imshow(V(200, 0.0), 10, 20);
    axs.front()->set_yscale("log");
    axs.front()->set_yscale("linear");
}

inline const std::map<std::string, Build>& figure_texts() {
    static const V unit{0, 1};
    static const V image{0, 1, 2, 3};
    static const std::map<std::string, Build> cases = {
        {"titles", single([](Axes& ax) {
             ax.plot(unit, unit);
             set_labels(ax);
         })},
        {"title_descender_multiline", single([](Axes& ax) {
             ax.plot(V{0, 1000}, V{-0.001, 0.001});
             ax.set_title("two lines\nof gypsy type");
             ax.set_xlabel("units $m^2$");
             ax.set_ylabel("speed\n(m/s)");
         })},
        {"offset_texts", single([](Axes& ax) {
             ax.plot(V{1e7, 2e7}, V{1e-7, 2e-7});
             set_labels(ax);
         })},
        {"twins", single([](Axes& ax) {
             ax.plot(unit, unit);
             set_labels(ax);
             ax.twinx().set_ylabel("right");
             ax.twiny().set_xlabel("top");
         })},
        {"aspect_equal", single([](Axes& ax) {
             ax.imshow(V{0, 1, 2, 3, 4, 5, 6, 7}, 2, 4);
             set_labels(ax);
         })},
        {"aspect_log", single([](Axes& ax) {
             ax.plot(V{1, 100}, V{1, 10});
             ax.set_xscale("log");
             ax.set_yscale("log");
             ax.set_aspect("equal");
             ax.set_title("log aspect");
         })},
        {"colorbar",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             fig.colorbar(ax.imshow(image, 2, 2), {.label = "level"});
             ax.set_title("colorbar");
         }},
        {"suptitle_grid", suptitle_grid},
        {"tight_grid",
         [](Figure& fig) {
             suptitle_grid(fig);
             fig.tight_layout();
         }},
        {"tight_colorbar_twin",
         [](Figure& fig) {
             auto axs = fig.subplots(1, 2);
             fig.colorbar(axs[0][0]->imshow(image, 2, 2), {.label = "level"});
             axs[0][1]->plot(unit, unit);
             axs[0][1]->twinx().set_ylabel("right");
             axs[0][1]->set_ylabel("left");
             fig.tight_layout();
         }},
        {"tight_shared",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 2, {.sharex = true, .sharey = true});
             axs[0][0]->plot(unit, V{0, 1000});
             axs[1][0]->set_xlabel("shared x");
             axs[0][0]->set_ylabel("shared y");
             fig.tight_layout();
         }},
        {"legends",
         [](Figure& fig) {
             const char* locs[] = {"upper left", "lower right", "center", "center right"};
             size_t i = 0;
             for (auto& row : fig.subplots(2, 2)) {
                 for (Axes* ax : row) {
                     ax->plot(unit, unit, {.label = "line"});
                     ax->scatter(V{0.5}, V{0.2}, {.label = "points gy"});
                     ax->bar(V{0.2}, V{0.4}, {.label = "two\nlines"});
                     ax->legend({.loc = locs[i++]});
                 }
             }
         }},
        {"legend_best",
         [](Figure& fig) {
             auto axs = fig.subplots(1, 3);
             axs[0][0]->plot(V{0, 1, 2}, V{0, 1, 0}, {.label = "peak"});
             axs[0][1]->plot(unit, unit, {.label = "rising"});
             axs[0][2]->bar(V{0, 1, 2}, V{1, 2, 3}, {.label = "bars"});
             for (Axes* ax : axs[0]) {
                 ax->legend();
             }
         }},
        {"texts", single([](Axes& ax) {
             using graphlib::HAlign;
             using graphlib::VAlign;
             const std::pair<HAlign, VAlign> aligns[] = {{HAlign::left, VAlign::baseline},
                                                         {HAlign::center, VAlign::center},
                                                         {HAlign::right, VAlign::top},
                                                         {HAlign::left, VAlign::bottom}};
             for (int i = 0; i < 4; ++i) {
                 const auto [ha, va] = aligns[i];
                 const std::string n = std::to_string(i);
                 ax.text(0.2 + 0.2 * i, 0.3, "gy" + n + "\nlonger",
                         {.ha = ha, .va = va, .rotation = 30.0 * i});
                 ax.text(0.2 + 0.2 * i, 0.7, "an" + n,
                         {.ha = ha, .va = va, .rotation = 30.0 * i, .rotation_mode = "anchor"});
             }
         })},
        {"relabelled_ticks",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 2);
             axs[0][0]->bar({"a", "b", "c"}, V{1, 2, 3});
             axs[0][0]->set_xticks({0.6, 2, 5});
             axs[0][1]->plot(V{0, 3}, V{0, 3});
             axs[0][1]->set_xticks({0, 1, 2, 3}, {"p", "q", "r", "s"});
             axs[0][1]->set_xticks({1, 1.5, 3});
             axs[1][0]->set_xticks({0, 1}, {"user 0", "user 1"});
             axs[1][0]->bar({"d", "e"}, V{1, 2});
             axs[1][1]->bar({"f", "g"}, V{1, 2});
             axs[1][1]->set_xticks({1});
             axs[1][1]->bar({std::string("h")}, V{3});
         }},
        {"twin_aspects",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 2);
             axs[0][0]->imshow(V{1, 2, 3, 4}, 2, 2);
             axs[0][0]->twinx().plot(unit, V{5, 6});
             axs[0][1]->plot(unit, unit);
             axs[0][1]->set_aspect("equal");
             axs[0][1]->twiny();
             axs[1][0]->plot(V{1, 100}, V{1, 10});
             axs[1][0]->set_xscale("log");
             axs[1][0]->set_yscale("log");
             axs[1][0]->set_aspect(2.0);
             axs[1][0]->twinx();
         }},
        {"shared_tick_density",
         [](Figure& fig) {
             auto axs = fig.subplots(2, 3, {.sharex = true});
             fig.colorbar(axs[0][0]->pcolormesh(V{0, 30, 60}, V{0, 1, 2}, V{0, 1, 2, 3}));
             axs[1][0]->plot(V{0, 60}, unit);
         }},
        {"tick_owner_of_two", [](Figure& fig) { tick_owner_after_scale(fig, 2); }},
        {"tick_owner_of_three", [](Figure& fig) { tick_owner_after_scale(fig, 3); }},
        {"cleared_aspect", single([](Axes& ax) {
             ax.imshow(V{1, 2, 3, 4}, 2, 2);
             ax.clear();
             ax.plot(unit, unit);
         })},
        {"label_sides",
         [](Figure& fig) {
             auto axs = fig.subplots(1, 2);
             for (Axes* ax : axs[0]) {
                 ax->plot(unit, unit);
                 set_labels(*ax);
                 ax->xaxis().tick_top();
                 ax->yaxis().tick_right();
             }
             axs[0][1]->xaxis().set_label_position("top");
             axs[0][1]->yaxis().set_label_position("right");
         }},
        {"pie_labels",
         [](Figure& fig) {
             Axes& ax = fig.add_subplot();
             ax.pie(V{1, 2, 3});
             set_labels(ax);
             fig.tight_layout();
         }},
        {"hist_legend", single([](Axes& ax) {
             ax.bar(V{5}, V{1}, {.label = "bar"});
             ax.hist(V{1, 1, 2, 3}, {.label = "data"});
             ax.plot(V{1, 3}, V{1, 2}, {.label = "fit"});
             ax.legend({.loc = "upper left"});
         })},
    };
    return cases;
}

} // namespace scenarios
