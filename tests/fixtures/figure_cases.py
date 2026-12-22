#!/usr/bin/env python3
"""Whole-figure oracle fixtures: the scenarios of tests/unit/figure_scenarios.hpp,
built with matplotlib under the same names.

  view_limits    limits and scales of every axes after the plotting calls
  figure_texts   axes boxes and the extent of every text drawn (72 dpi, y up)

plus three tables that need no scenario:

  contours       line segments of contour/contourf on small grids
  rc_values      every rc key graphlib knows, under each style sheet it ships
  math_boxes     size of mathtext expressions

Run through tests/fixtures/generate.py, which writes figures.json/figures.inc.
"""

import pathlib
import re
import warnings

import matplotlib
import matplotlib.colors as mcolors
import matplotlib.pyplot as plt
import matplotlib.text as mtext
import numpy as np

NAN, INF = float("nan"), float("inf")


# ---- view limits: name -> f(fig) ----

def _simple(fn):
    return lambda fig: fn(fig.add_subplot())


def _seq(*calls):
    """Apply (method, args, kwargs) triples to one axes."""
    def run(ax):
        for name, args, kwargs in calls:
            getattr(ax, name)(*args, **kwargs)
    return _simple(run)


def c(name, *args, **kwargs):
    return name, args, kwargs


def sharex_date(fig):
    axs = fig.subplots(2, 1, sharex=True)
    axs[0].plot([18628], [1])
    axs[1].xaxis_date()


def sharex_date_cleared(fig):
    axs = fig.subplots(2, 1, sharex=True)
    axs[0].plot([18628], [1])
    axs[1].plot([18638], [1])
    axs[1].clear()
    axs[0].xaxis_date()


def drawn_date(fig):
    ax = fig.add_subplot()
    ax.plot([18628], [1])
    fig.tight_layout()
    ax.xaxis_date()


def twinx_date(fig):
    ax = fig.add_subplot()
    ax.plot([18628], [1])
    twin = ax.twinx()
    twin.plot([18628], [5])
    twin.xaxis_date()


def twinx_log(fig):
    ax = fig.add_subplot()
    ax.set_xscale("log")
    ax.plot([1, 10, 100], [1, 2, 3])
    ax.twinx().plot([1, 10, 100], [30, 20, 10])


def twinx_linear(fig):
    ax = fig.add_subplot()
    ax.plot([0, 4], [1, 2])
    ax.twinx().plot([1, 10], [30, 20])


def twiny_plot(fig):
    ax = fig.add_subplot()
    ax.set_yscale("log")
    ax.plot([0, 4], [1, 200])
    ax.twiny().plot([1, 10], [3, 2000])


def sharex_log(fig):
    axs = fig.subplots(2, 1, sharex=True)
    axs[0].set_xscale("log")
    axs[0].plot([0.01, 10], [1, 2])
    axs[1].plot([1, 1000], [1, 2])


def sharey_minpos(fig):
    axs = fig.subplots(1, 2, sharey=True)
    axs[0].plot([0, 1], [0, 10])
    axs[1].plot([0, 1], [1e-3, 1])
    axs[0].set_yscale("log")


def sharey_sticky(fig):
    axs = fig.subplots(1, 2, sharey=True)
    axs[0].bar([0, 1], [1, 2])
    axs[1].plot([0, 1], [1, 2])


def sharex_set_lim(fig):
    axs = fig.subplots(2, 1, sharex=True)
    axs[0].set_xlim(2, 5)
    axs[1].plot([0, 10], [0, 1])


def sharex_xticks(fig):
    axs = fig.subplots(2, 1, sharex=True)
    axs[0].plot([0, 1], [0, 1])
    axs[0].set_xticks([0, 1, 2, 3])


def mesh_twin(fig):
    ax = fig.add_subplot()
    ax.pcolormesh([0, 1, 2], [0, 1, 2], [[1, 2], [3, 4]])
    ax.twinx().plot([0, 2], [5, 6])


def sharex_categories(fig):
    axs = fig.subplots(2, 1, sharex=True)
    axs[0].bar(["a", "b"], [1, 2])
    axs[1].bar(["b", "c"], [3, 4])


def twinx_categories(fig):
    ax = fig.add_subplot()
    ax.bar(["a", "b"], [1, 2])
    ax.twinx().bar(["c"], [3])


GRID3 = ([0, 1, 2], [0, 1, 2], [[0, 1, 2], [1, 3, 2], [2, 1, 0]])

VIEW_LIMITS = {
    "plot": _seq(c("plot", [0, 1, 2], [3, -1, 4])),
    "plot_empty": _seq(c("plot", [], [])),
    "plot_single_point": _seq(c("plot", [5], [5])),
    "plot_nan": _seq(c("plot", [0, 1, 2], [NAN, 1, 2])),
    "plot_inf": _seq(c("plot", [0, 1, 2], [0, INF, 3])),
    "scatter_inf": _seq(c("scatter", [0, 1, 2], [0, INF, 3])),
    "bar_inf": _seq(c("bar", [0, 1, 2], [1, INF, 3])),
    "bar_nan": _seq(c("bar", [0, 1, 2], [1, NAN, 3])),
    "bar": _seq(c("bar", [0, 1, 2], [1, 5, 3])),
    "bar_negative_bottom": _seq(c("bar", [0, 1], [-1, 2], bottom=1)),
    "barh": _seq(c("barh", [0, 1], [3, 4])),
    "hist": _seq(c("hist", [NAN, 1, 2, 2, 3, 3, 3])),
    "hist_empty": _seq(c("hist", [])),
    "fill_between_nan": _seq(c("fill_between", [0, 1, 2, 3, 4], [1, 2, NAN, 3, 4])),
    "axhline_only_inside": _seq(c("axhline", 0.5)),
    "axhline_inside_then_plot": _seq(c("axhline", 0.5), c("plot", [0, 1], [0.6, 0.7])),
    "axhline_only": _seq(c("axhline", 5)),
    "axhline_then_plot": _seq(c("axhline", 5), c("plot", [10, 11], [0, 1])),
    "axhline_twice": _seq(c("plot", [0, 1], [0, 1]), c("axhline", 5), c("axhline", -5)),
    "axhline_axvline": _seq(c("plot", [0, 1], [0, 1]), c("axhline", 5), c("axvline", 7)),
    "axhspan_only": _seq(c("axhspan", 2, 5)),
    "axhspan_then_plot": _seq(c("axhspan", 2, 5), c("plot", [0, 1], [0, 1])),
    "axvspan_then_plot": _seq(c("axvspan", 2, 5), c("plot", [0, 1], [0, 1])),
    "axhspan_then_axhline": _seq(c("plot", [0, 1], [0, 1]), c("axhspan", 4, 8),
                                 c("axhline", 0.5)),
    "contour": _seq(c("contour", *GRID3)),
    "contour_then_plot": _seq(c("contour", *GRID3), c("plot", [0, 1], [0, 1])),
    "contour_then_axhline": _seq(c("contour", *GRID3), c("axhline", 1)),
    "contourf": _seq(c("contourf", *GRID3)),
    "errorbar": _seq(c("errorbar", [0, 1], [1, 2], yerr=0.5, xerr=[0.1, 0.2], capsize=3)),
    "errorbar_none": _seq(c("errorbar", [0, 1], [1, 2], yerr=0.5, fmt="none")),
    "pie_radius": _seq(c("pie", [1, 2, 3], radius=2)),
    "imshow": _seq(c("imshow", [[0, 1], [2, 3]])),
    "imshow_then_plot": _seq(c("imshow", [[0, 1], [2, 3]]), c("plot", [0, 5], [0, 7])),
    "imshow_keeps_xlim": _seq(c("set_xlim", 0, 1), c("imshow", [[0, 1], [2, 3]])),
    "plot_then_imshow": _seq(c("plot", [0, 9], [0, 9]), c("imshow", [[0, 1], [2, 3]])),
    "set_xlim_identical": _seq(c("set_xlim", 5, 5 + 1e-15)),
    "set_xlim_inverted": _seq(c("set_xlim", 3, 1), c("plot", [0, 9], [0, 1])),
    "log_empty": _seq(c("set_yscale", "log")),
    "plot_empty_then_log": _seq(c("plot", [], []), c("set_yscale", "log")),
    "plot_nan_then_log": _seq(c("plot", [1, 2], [NAN, NAN]), c("set_yscale", "log")),
    "log_then_empty_then_linear": _seq(c("set_yscale", "log"), c("plot", [], []),
                                       c("set_yscale", "linear")),
    "log_single_value": _seq(c("plot", [0, 1], [5, 5]), c("set_yscale", "log")),
    "log_nonpositive_data": _seq(c("plot", [0, 1, 2], [-1, 0.5, 20]), c("set_yscale", "log")),
    "log_all_negative": _seq(c("plot", [0, 1], [-1, -2]), c("set_yscale", "log")),
    "log_ylim_zero": _seq(c("plot", [0, 1, 2], [1, 2, 30]), c("set_yscale", "log"),
                          c("set_ylim", 0, 100)),
    "log_ylim_negative": _seq(c("plot", [0, 1, 2], [1, 2, 30]), c("set_yscale", "log"),
                              c("set_ylim", -5, 100)),
    "log_bar": _seq(c("bar", [0, 1], [1, 20]), c("set_yscale", "log")),
    "log_and_back": _seq(c("plot", [0, 1], [1, 100]), c("set_yscale", "log"),
                         c("set_yscale", "linear")),
    "xticks_widen": _seq(c("plot", [0, 1], [0, 1]), c("set_xticks", [0, 1, 2, 3])),
    "xticks_widen_inverted": _seq(c("set_xlim", 10, 0), c("set_xticks", [-2, 15])),
    "xticks_then_plot": _seq(c("set_xticks", [0, 5]), c("plot", [0, 1], [0, 1])),
    "categorical_bars": _seq(c("bar", ["a", "b", "c"], [1, 2, 3]), c("bar", ["b", "d"], [5, 6])),
    "date_single": _seq(c("plot", np.array(["2021-01-01"], dtype="M8[D]"), [1])),
    "xaxis_date_after_plot": _seq(c("plot", [18628], [1]), c("xaxis_date")),
    "xaxis_date_twice": _seq(c("plot", [18628], [1]), c("xaxis_date"), c("xaxis_date")),
    "xaxis_date_range": _seq(c("plot", [18628, 18638], [1, 2]), c("xaxis_date")),
    "xaxis_date_empty": _seq(c("xaxis_date")),
    "xaxis_date_empty_plot": _seq(c("plot", [], []), c("xaxis_date")),
    "xaxis_date_keeps_xlim": _seq(c("plot", [18628], [1]), c("set_xlim", 1, 2), c("xaxis_date")),
    "xaxis_date_keeps_xticks": _seq(c("plot", [18628], [1]), c("set_xticks", [18000, 20500]),
                                    c("xaxis_date")),
    "xaxis_date_log_after_plot": _seq(c("plot", [18628], [1]), c("set_xscale", "log"),
                                      c("xaxis_date")),
    "xaxis_date_log_before_plot": _seq(c("set_xscale", "log"), c("plot", [18628], [1]),
                                       c("xaxis_date")),
    "xaxis_date_scatter": _seq(c("scatter", [18628], [1]), c("xaxis_date")),
    "xaxis_date_bar": _seq(c("bar", [18628], [3]), c("xaxis_date")),
    "xaxis_date_after_ylim": _seq(c("plot", [18628], [1]), c("set_ylim", 0, 5), c("xaxis_date")),
    "xaxis_date_after_yticks": _seq(c("plot", [18628], [1]), c("set_yticks", [0, 1, 2]), c("xaxis_date")),
    "xaxis_date_after_yscale": _seq(c("plot", [18628], [1]), c("set_yscale", "log"), c("xaxis_date")),
    "xaxis_date_after_axhline": _seq(c("plot", [18628], [1]), c("axhline", 1), c("xaxis_date")),
    "xaxis_date_after_axvline": _seq(c("plot", [18628], [1]), c("axvline", 20000), c("xaxis_date")),
    "xaxis_date_after_twinx": _seq(c("plot", [18628], [1]), c("twinx"), c("xaxis_date")),
    "xaxis_date_after_twiny": _seq(c("plot", [18628], [1]), c("twiny"), c("xaxis_date")),
    "xaxis_date_after_axhspan": _seq(c("plot", [18628], [1]), c("axhspan", 0, 1), c("xaxis_date")),
    "xaxis_date_ylim_then_plot": _seq(c("plot", [18628], [1]), c("set_ylim", 0, 5),
                                      c("plot", [18628], [2]), c("xaxis_date")),
    "xaxis_date_then_linear": _seq(c("plot", [18628], [1]), c("xaxis_date"), c("set_xscale", "linear")),
    "xaxis_date_then_log_again": _seq(c("set_xscale", "log"), c("plot", [18628], [1]),
                                      c("xaxis_date"), c("set_xscale", "log")),
    "xaxis_date_empty_then_linear": _seq(c("xaxis_date"), c("set_xscale", "linear")),
    "xaxis_date_clear": _seq(c("plot", [18000], [1]), c("clear"), c("plot", [18628], [1]),
                             c("xaxis_date")),
    "xaxis_date_sharex_cleared": sharex_date_cleared,
    "xaxis_date_drawn": drawn_date,
    "xaxis_date_sharex": sharex_date,
    "xaxis_date_twinx": twinx_date,
    "twinx_log": twinx_log,
    "twinx_linear": twinx_linear,
    "twiny": twiny_plot,
    "sharex_log": sharex_log,
    "sharey_minpos": sharey_minpos,
    "sharey_sticky": sharey_sticky,
    "sharex_set_lim": sharex_set_lim,
    "sharex_xticks": sharex_xticks,
    "mesh_twin": mesh_twin,
    "sharex_categories": sharex_categories,
    "twinx_categories": twinx_categories,
    "log_overflow": _seq(c("plot", [0, 1], [1e-300, 1e300]), c("set_yscale", "log")),
    "log_underflow": _seq(c("set_yscale", "log"), c("plot", [0, 1], [1e-307, 1e200])),
    "log_one_side": _seq(c("set_yscale", "log"), c("plot", [0, 1], [1, 1e300])),
    "vlines_then_log": _seq(c("vlines", [5000, 6e7], 1, 2), c("set_xscale", "log")),
}


def view_limits():
    cases = []
    for name, build in VIEW_LIMITS.items():
        fig = plt.figure()
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            build(fig)
            axes = [{"xlim": [float(v) for v in ax.get_xlim()],
                     "ylim": [float(v) for v in ax.get_ylim()],
                     "xlog": ax.get_xscale() == "log", "ylog": ax.get_yscale() == "log"}
                    for ax in fig.axes]
        plt.close(fig)
        cases.append({"name": name, "axes": axes})
    return cases


# ---- drawn texts ----

def _labels(ax):
    ax.set_title("Title")
    ax.set_xlabel("x label")
    ax.set_ylabel("y label")


def titles(fig):
    ax = fig.add_subplot()
    ax.plot([0, 1], [0, 1])
    _labels(ax)


def title_descender_multiline(fig):
    ax = fig.add_subplot()
    ax.plot([0, 1000], [-0.001, 0.001])
    ax.set_title("two lines\nof gypsy type")
    ax.set_xlabel("units $m^2$")
    ax.set_ylabel("speed\n(m/s)")


def offset_texts(fig):
    ax = fig.add_subplot()
    ax.plot([1e7, 2e7], [1e-7, 2e-7])
    _labels(ax)


def twins(fig):
    ax = fig.add_subplot()
    ax.plot([0, 1], [0, 1])
    _labels(ax)
    ax.twinx().set_ylabel("right")
    top = ax.twiny()
    top.set_xlabel("top")


def aspect_equal(fig):
    ax = fig.add_subplot()
    ax.imshow([[0, 1, 2, 3], [4, 5, 6, 7]])
    _labels(ax)


def aspect_log(fig):
    ax = fig.add_subplot()
    ax.plot([1, 100], [1, 10])
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_aspect("equal")
    ax.set_title("log aspect")


def colorbar(fig):
    ax = fig.add_subplot()
    im = ax.imshow([[0, 1], [2, 3]])
    fig.colorbar(im, label="level")
    ax.set_title("colorbar")


def suptitle_grid(fig):
    axs = fig.subplots(2, 2)
    for i, ax in enumerate(axs.flat):
        ax.plot([0, 1], [0, 10 ** i])
        _labels(ax)
    fig.suptitle("Suptitle")


def tight_grid(fig):
    suptitle_grid(fig)
    fig.tight_layout()


def tight_colorbar_twin(fig):
    axs = fig.subplots(1, 2)
    im = axs[0].imshow([[0, 1], [2, 3]])
    fig.colorbar(im, ax=axs[0], label="level")
    axs[1].plot([0, 1], [0, 1])
    axs[1].twinx().set_ylabel("right")
    axs[1].set_ylabel("left")
    fig.tight_layout()


def tight_shared(fig):
    axs = fig.subplots(2, 2, sharex=True, sharey=True)
    axs[0][0].plot([0, 1], [0, 1000])
    axs[1][0].set_xlabel("shared x")
    axs[0][0].set_ylabel("shared y")
    fig.tight_layout()


def legends(fig):
    axs = fig.subplots(2, 2)
    locs = ["upper left", "lower right", "center", "center right"]
    for ax, loc in zip(axs.flat, locs):
        ax.plot([0, 1], [0, 1], label="line")
        ax.scatter([0.5], [0.2], label="points gy")
        ax.bar([0.2], [0.4], label="two\nlines")
        ax.legend(loc=loc)


def legend_best(fig):
    axs = fig.subplots(1, 3)
    axs[0].plot([0, 1, 2], [0, 1, 0], label="peak")
    axs[1].plot([0, 1], [0, 1], label="rising")
    axs[2].bar([0, 1, 2], [1, 2, 3], label="bars")
    for ax in axs:
        ax.legend()


def texts(fig):
    ax = fig.add_subplot()
    for i, (ha, va) in enumerate([("left", "baseline"), ("center", "center"), ("right", "top"),
                                  ("left", "bottom")]):
        ax.text(0.2 + 0.2 * i, 0.3, f"gy{i}\nlonger", ha=ha, va=va, rotation=30 * i)
        ax.text(0.2 + 0.2 * i, 0.7, f"an{i}", ha=ha, va=va, rotation=30 * i,
                rotation_mode="anchor")


def relabelled_ticks(fig):
    """Labels stay with their location when the ticks change afterwards."""
    axs = fig.subplots(2, 2)
    axs[0, 0].bar(["a", "b", "c"], [1, 2, 3])
    axs[0, 0].set_xticks([0.6, 2, 5])
    axs[0, 1].plot([0, 3], [0, 3])
    axs[0, 1].set_xticks([0, 1, 2, 3], ["p", "q", "r", "s"])
    axs[0, 1].set_xticks([1, 1.5, 3])
    axs[1, 0].set_xticks([0, 1], ["user 0", "user 1"])
    axs[1, 0].bar(["d", "e"], [1, 2])
    axs[1, 1].bar(["f", "g"], [1, 2])
    axs[1, 1].set_xticks([1])
    axs[1, 1].bar(["h"], [3])


def twin_aspects(fig):
    """The aspect of twinned axes changes the limits, not the box."""
    axs = fig.subplots(2, 2)
    axs[0, 0].imshow([[1, 2], [3, 4]])
    axs[0, 0].twinx().plot([0, 1], [5, 6])
    axs[0, 1].plot([0, 1], [0, 1])
    axs[0, 1].set_aspect("equal")
    axs[0, 1].twiny()
    axs[1, 0].loglog([1, 100], [1, 10])
    axs[1, 0].set_aspect(2)
    axs[1, 0].twinx()


def shared_tick_density(fig):
    """The axes that owns the shared locator sets the density for the group."""
    axs = fig.subplots(2, 3, sharex=True)
    mesh = axs[0, 0].pcolormesh([0, 30, 60], [0, 1, 2], [[0, 1], [2, 3]])
    fig.colorbar(mesh, ax=axs[0, 0])
    axs[1, 0].plot([0, 60], [0, 1])


def _tick_owner_after_scale(fig, cols):
    axs = fig.subplots(1, cols, sharey=True)
    axs[-1].imshow([[0] * 20] * 10)
    axs[0].set_yscale("log")
    axs[0].set_yscale("linear")


def tick_owner_of_two(fig):
    _tick_owner_after_scale(fig, 2)


def tick_owner_of_three(fig):
    _tick_owner_after_scale(fig, 3)


def cleared_aspect(fig):
    ax = fig.add_subplot()
    ax.imshow([[1, 2], [3, 4]])
    ax.clear()
    ax.plot([0, 1], [0, 1])


def label_sides(fig):
    """tick_right/tick_top leave the axis label where it is."""
    axs = fig.subplots(1, 2)
    for ax in axs:
        ax.plot([0, 1], [0, 1])
        _labels(ax)
        ax.xaxis.tick_top()
        ax.yaxis.tick_right()
    axs[1].xaxis.set_label_position("top")
    axs[1].yaxis.set_label_position("right")


def pie_labels(fig):
    ax = fig.add_subplot()
    ax.pie([1, 2, 3])
    _labels(ax)
    fig.tight_layout()


def hist_legend(fig):
    """hist labels its first patch, bar its container (listed last)."""
    ax = fig.add_subplot()
    ax.bar([5], [1], label="bar")
    ax.hist([1, 1, 2, 3], label="data")
    ax.plot([1, 3], [1, 2], label="fit")
    ax.legend(loc="upper left")


FIGURE_TEXTS = {f.__name__: f for f in (
    titles, title_descender_multiline, offset_texts, twins, aspect_equal, aspect_log, colorbar,
    suptitle_grid, tight_grid, tight_colorbar_twin, tight_shared, legends, legend_best, texts,
    relabelled_ticks, twin_aspects, shared_tick_density, tick_owner_of_two, tick_owner_of_three,
    cleared_aspect, label_sides, pie_labels, hist_legend)}


def _drawn_texts(fig):
    out = []

    original = mtext.Text.draw

    def record(self, renderer, *args, **kwargs):
        if self.get_visible() and self.get_text():
            box = self.get_window_extent(renderer)
            if np.isfinite([box.x0, box.y0]).all():
                out.append((self.get_text(), box))
        return original(self, renderer, *args, **kwargs)

    def draw_figure(renderer):
        out.clear()  # savefig draws twice after tight_layout: keep the real pass
        type(fig).draw(fig, renderer)

    mtext.Text.draw = record
    fig.draw = draw_figure
    try:
        fig.savefig("/dev/null", format="svg")
    finally:
        mtext.Text.draw = original
    return out


def figure_texts():
    cases = []
    for name, build in FIGURE_TEXTS.items():
        fig = plt.figure(dpi=72)
        build(fig)
        drawn = _drawn_texts(fig)
        w, h = fig.bbox.width, fig.bbox.height
        cases.append({
            "name": name,
            "axes": [[float(v) for v in (p.x0 * w, p.y0 * h, p.x1 * w, p.y1 * h)]
                     for p in (ax.get_position() for ax in fig.axes)],
            "texts": sorted(({"s": s, "box": [float(v) for v in box.extents]}
                             for s, box in drawn),
                            key=lambda t: (t["s"], [round(v, 3) for v in t["box"]])),
        })
        plt.close(fig)
    return cases


# ---- contours ----

def _grids():
    ramp = [[0, 1, 2], [1, 2, 3], [2, 3, 4]]
    saddle = [[0, 1], [1, 0]]
    bump = [[0, 0, 0, 0], [0, 4, 4, 0], [0, 4, 4, 0], [0, 0, 0, 0]]
    hole = [[0, 1, 2, 3], [1, 2, NAN, 4], [2, 3, 4, 5], [3, 4, 5, 6]]
    rough = [[round(3 * np.sin(1.7 * i * j + j) + np.cos(2.3 * i), 3) for i in range(6)]
             for j in range(5)]
    islands = [[round(np.sin(1.3 * i + 0.4 * j) * np.cos(1.1 * j - 0.3 * i), 3) for i in range(9)]
               for j in range(8)]
    return {
        "ramp": (ramp, [1, 2, 2.5]),
        "saddle_low": (saddle, [0.25, 0.75]),
        "saddle_center": (saddle, [0.5, 1]),
        "bump": (bump, [1, 3]),
        "above_last_level": ([[0, 1], [3, 4]], [0, 1, 2]),
        "hole": (hole, [1.5, 3.5]),
        "rough": (rough, [-2, -0.5, 0.5, 2]),
        "islands": (islands, [-0.5, 0.25, 0.6]),
    }


def _segments(paths):
    """Unordered, undirected segments: tracing order is an implementation detail."""
    out = []
    for path in paths:
        if len(path.vertices) == 0:
            continue
        for poly in path.to_polygons(closed_only=False):
            for a, b in zip(poly[:-1], poly[1:]):
                a, b = sorted((tuple(np.round(a, 9) + 0.0), tuple(np.round(b, 9) + 0.0)))
                if a != b:
                    out.append([float(v) for v in (*a, *b)])
    return sorted(out)


def _ring_starts(path):
    """Where each closed line begins: that is where its dashes begin."""
    polys = path.to_polygons(closed_only=False) if len(path.vertices) else []
    return sorted([float(v) for v in np.round(p[0], 9) + 0.0] for p in polys
                  if (p[0] == p[-1]).all())


def contours():
    cases = []
    for name, (z, levels) in _grids().items():
        for filled in (False, True):
            fig, ax = plt.subplots()
            draw = ax.contourf if filled else ax.contour
            cs = draw(range(len(z[0])), range(len(z)), z, levels=levels)
            cases.append({"name": name, "filled": filled, "cols": len(z[0]),
                          "z": [None if v != v else float(v) for row in z for v in row],
                          "levels": [float(v) for v in levels],
                          "segments": [_segments([p]) for p in cs.get_paths()],
                          "ring_starts": [] if filled else [_ring_starts(p)
                                                            for p in cs.get_paths()]})
            plt.close(fig)
    return cases


# ---- rc values ----

def rc_values():
    source = pathlib.Path(__file__).resolve().parents[2] / "src/core/rc.cpp"
    keys = re.findall(r'^        \{"([a-z_.]+)",', source.read_text(), re.M)
    cases = []
    for style in ("default", "ggplot", "dark_background"):
        with plt.style.context(["default", style]):
            for key in dict.fromkeys(keys):
                value = matplotlib.rcParams[key]
                if key == "axes.prop_cycle":
                    value = [mcolors.to_hex(c) for c in value.by_key()["color"]]
                elif isinstance(value, (list, tuple)):
                    value = [float(v) for v in value]
                elif isinstance(value, str) and "color" in key and mcolors.is_color_like(value):
                    value = mcolors.to_hex(value)
                cases.append({"style": style, "key": key, "value": value})
    return cases


MATH = [r"x", r"x^2", r"x_i^2", r"\frac{a}{b}", r"\frac{e^{-t}\sin 6t}{1+t}", r"\sqrt{x}",
        r"\sqrt[3]{x}", r"\sqrt{\frac{1}{n}}", r"\sqrt{\frac{1}{n}\sum_{i=1}^{n}(x_i-\mu)^2}",
        r"x_{\sqrt{y}}", r"\sum_{i=0}^{n} i", r"\prod_k a_k", r"\int_0^1 f", r"\oint f",
        r"\lim_{x} f", r"^2", r"^{14}", r"_x", r"^\circ", r"^2_3", r"x_{^2}", r"\frac{^2}{3}",
        r"{}^2"]


def math_boxes():
    """Width, height above and depth below the baseline at a 100 px em."""
    from matplotlib.font_manager import FontProperties
    from matplotlib.mathtext import MathTextParser
    out = []
    for tex in MATH:
        width, total, depth, _, rules = MathTextParser("path").parse(
            f"${tex}$", 72, FontProperties(size=100))
        # rules are x, y, width, height, with y measured up from the baseline
        out.append({"tex": tex, "box": [float(width), float(total - depth), float(depth)],
                    "rules": [[float(x), float(y), float(w), float(h)] for x, y, w, h in rules]})
    return out


def emit(path, data, cxx_str):
    def num(v):
        return repr(round(v, 9)) if abs(v) > 1e-3 else repr(v)

    def vec(vals):
        return "{" + ", ".join(num(v) for v in vals) + "}"

    lines = ["// Generated by tests/fixtures/generate.py (figure_cases.py) - do not edit.",
             "// clang-format off", "#pragma once", "#include <array>", "#include <cmath>",
             "#include <string>",
             "#include <vector>", "", "namespace fixtures {", "",
             "struct AxesView { std::array<double, 2> xlim, ylim; bool xlog, ylog; };",
             "struct ViewLimitsCase { std::string name; std::vector<AxesView> axes; };",
             "inline const std::vector<ViewLimitsCase> view_limits = {"]
    for case in data["view_limits"]:
        axes = ", ".join(f'{{{{{num(a["xlim"][0])}, {num(a["xlim"][1])}}}, '
                         f'{{{num(a["ylim"][0])}, {num(a["ylim"][1])}}}, '
                         f'{str(a["xlog"]).lower()}, {str(a["ylog"]).lower()}}}'
                         for a in case["axes"])
        lines.append(f'    {{{cxx_str(case["name"])}, {{{axes}}}}},')
    lines += ["};", "",
              "struct DrawnText { std::string s; std::array<double, 4> box; };  // x0 y0 x1 y1",
              "struct FigureTextsCase { std::string name; std::vector<std::array<double, 4>> axes;"
              " std::vector<DrawnText> texts; };",
              "inline const std::vector<FigureTextsCase> figure_texts = {"]
    for case in data["figure_texts"]:
        lines.append(f'    {{{cxx_str(case["name"])},')
        lines.append("     {" + ", ".join(vec(a) for a in case["axes"]) + "},")
        lines.append("     {" + ",\n      ".join(
            f'{{{cxx_str(t["s"])}, {vec(t["box"])}}}' for t in case["texts"]) + "}},")
    lines += ["};", "",
              "struct ContourCase { std::string name; bool filled; int cols; std::vector<double> z,"
              " levels; std::vector<std::vector<std::array<double, 4>>> segments;"
              " std::vector<std::vector<std::array<double, 2>>> ring_starts; };",
              "inline const std::vector<ContourCase> contours = {"]
    for case in data["contours"]:
        lines.append(f'    {{{cxx_str(case["name"])}, {str(case["filled"]).lower()}, '
                     f'{case["cols"]},')
        z = ", ".join('std::nan("")' if v is None else num(v) for v in case["z"])
        lines.append(f'     {{{z}}},')
        lines.append(f'     {vec(case["levels"])},')
        lines.append("     {" + ",\n      ".join(
            "{" + ", ".join(vec(seg) for seg in level) + "}" for level in case["segments"]) + "},")
        lines.append("     {" + ", ".join(
            "{" + ", ".join(vec(p) for p in level) + "}" for level in case["ring_starts"]) + "}},")
    lines += ["};", "",
              "// Exactly one of the value fields is meaningful, picked by `kind`.",
              "struct RcCase { std::string style, key; char kind; double number; std::string text;"
              " std::vector<std::string> list; };",
              "inline const std::vector<RcCase> rc_values = {"]
    for case in data["rc_values"]:
        value, fields = case["value"], ["'n'", "0.0", '""', "{}"]
        if isinstance(value, str):
            fields[0], fields[2] = "'s'", cxx_str(value)
        elif isinstance(value, bool):
            fields[0], fields[1] = "'b'", str(float(value))
        elif isinstance(value, list) and isinstance(value[0], float):
            fields[0], fields[3] = "'v'", "{" + ", ".join(cxx_str(repr(v)) for v in value) + "}"
        elif isinstance(value, list):
            fields[0], fields[3] = "'l'", "{" + ", ".join(cxx_str(v) for v in value) + "}"
        else:
            fields[1] = repr(float(value))
        lines.append(f'    {{{cxx_str(case["style"])}, {cxx_str(case["key"])}, '
                     f'{", ".join(fields)}}},')
    lines += ["};", "",
              "struct MathCase { std::string tex; std::array<double, 3> box;  // w, up, down",
              "                  std::vector<std::array<double, 4>> rules; };  // x y w h",
              "inline const std::vector<MathCase> math_boxes = {"]
    for case in data["math_boxes"]:
        lines.append(f'    {{{cxx_str(case["tex"])}, {vec(case["box"])}, '
                     f'{{{", ".join(vec(r) for r in case["rules"])}}}}},')
    lines += ["};", "", "} // namespace fixtures", "// clang-format on", ""]
    path.write_text("\n".join(lines), encoding="utf-8")
