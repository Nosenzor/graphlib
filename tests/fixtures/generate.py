#!/usr/bin/env python3
"""Generate oracle fixtures from the local matplotlib installation (mpl-parity skill §4).

Run from the repo root:  python3 tests/fixtures/generate.py
with the versions pinned in tools/requirements-oracle.txt.

Outputs, all COMMITTED (CI has no Python):
  *.json        — human-readable/diffable record of the oracle values
  fixtures.inc  — the same data as C++ tables, consumed by the unit tests
  figures.inc   — same, for the whole-figure cases (figure_cases.py)
Each JSON file records the matplotlib and numpy versions it was generated with.
"""

import json
import pathlib

import matplotlib

matplotlib.rcdefaults()  # immune to the user's (or the system's) matplotlibrc
matplotlib.use("svg")
import matplotlib.pyplot as plt
import matplotlib.ticker as mticker
import numpy as np

import figure_cases

HERE = pathlib.Path(__file__).resolve().parent
META = {"matplotlib": matplotlib.__version__, "numpy": np.__version__}


def ticker_raw():
    """MaxNLocator.tick_values for ranges; nbins -1 encodes 'auto' (=> 9 w/o axis)."""
    ranges = [
        (0.0, 1.0), (0.0, 0.9999), (-1.0, 1.0), (0.0, 10.0), (0.0, 6.283185307179586),
        (-2.5, 7.5), (0.001, 0.008), (123456.0, 123789.0), (-1e-9, 1e-9),
        (2.0, 2.0000001), (5.0, 95.0), (-500.0, 12345.0), (0.1, 0.11),
        (1e6, 2e6), (-0.05, 1.05), (3.0, 17.0),
    ]
    cases = []
    for vmin, vmax in ranges:
        for nbins in ("auto", 5, 9):
            loc = mticker.MaxNLocator(nbins=nbins, steps=[1, 2, 2.5, 5, 10])
            cases.append({
                "vmin": vmin, "vmax": vmax,
                "nbins": -1 if nbins == "auto" else nbins,
                "ticks": [float(t) for t in loc.tick_values(vmin, vmax)],
            })
    return cases


def axis_ticks():
    """Default single-axes figure (6.4x4.8 @100dpi): limits -> locator ticks + label text.

    NOTE: get_xticks() returns the locator output BEFORE trimming to the view
    interval — the C++ test compares untrimmed locator output; trimming is a
    separate unit test.
    """
    lims = [
        (0.0, 1.0), (0.0, 6.283185307179586), (-1.05, 1.05), (0.0, 100.0),
        (-2.5, 7.5), (0.001, 0.008), (5.0, 95.0), (0.0, 0.35), (3.0, 17.0),
        (-40.0, 40.0),
    ]
    cases = []
    for vmin, vmax in lims:
        fig, ax = plt.subplots()
        ax.set_xlim(vmin, vmax)
        ax.set_ylim(vmin, vmax)
        fig.canvas.draw()
        cases.append({
            "vmin": vmin, "vmax": vmax,
            "xticks": [float(t) for t in ax.get_xticks()],
            "xlabels": [t.get_text() for t in ax.get_xticklabels()],
            "yticks": [float(t) for t in ax.get_yticks()],
            "ylabels": [t.get_text() for t in ax.get_yticklabels()],
        })
        plt.close(fig)
    return cases


def autoscale():
    """Data extent -> autoscaled view limits (margins 0.05, autolimit_mode='data')."""
    datasets = [
        (0.0, 1.0), (0.0, 10.0), (-3.2, 5.7), (2.0, 2.0),  # incl. degenerate span
        (0.0, 6.283185307179586), (-1.0, -0.2), (100.0, 101.0),
    ]
    cases = []
    for lo, hi in datasets:
        fig, ax = plt.subplots()
        ax.plot([lo, hi], [lo, hi])
        fig.canvas.draw()
        cases.append({
            "dlo": lo, "dhi": hi,
            "xlim": [float(v) for v in ax.get_xlim()],
            "ylim": [float(v) for v in ax.get_ylim()],
        })
        plt.close(fig)
    return cases


def colors():
    """Color spec -> RGBA for every grammar form supported in v0.1."""
    specs = [
        "r", "g", "b", "c", "m", "y", "k", "w",
        "red", "RED", "rebeccapurple", "aliceblue", "tab:blue", "tab:orange", "tab:cyan",
        "#1f77b4", "#1f77b480", "#abc", "#abcd",
        "0.5", "0.8", "0", "1",
        "C0", "C1", "C9", "C11",
        "none", "None",
    ]
    return [{"spec": s, "rgba": [float(v) for v in matplotlib.colors.to_rgba(s)]}
            for s in specs]




def log_ticks():
    """Log-scale axis: major tick locs + labels + minor locs (LogLocator oracle)."""
    lims = [(1.0, 1000.0), (0.001, 100.0), (5.0, 50000.0), (0.5, 80.0),
            (1e-6, 1e-2), (2.0, 9.0), (1.0, 1e7)]
    cases = []
    for vmin, vmax in lims:
        fig, ax = plt.subplots()
        ax.set_xscale("log")
        ax.set_xlim(vmin, vmax)
        fig.canvas.draw()
        cases.append({
            "vmin": vmin, "vmax": vmax,
            "major": [float(v) for v in ax.get_xticks()],
            "labels": [t.get_text() for t in ax.get_xticklabels()],
            "minor": [float(v) for v in ax.get_xticks(minor=True)],
        })
        plt.close(fig)
    return cases


def minor_ticks():
    """AutoMinorLocator on a default linear axis."""
    lims = [(0.0, 1.0), (0.0, 10.0), (-2.5, 7.5), (3.0, 17.0), (0.0, 0.35)]
    cases = []
    for vmin, vmax in lims:
        fig, ax = plt.subplots()
        ax.set_xlim(vmin, vmax)
        ax.minorticks_on()
        fig.canvas.draw()
        cases.append({
            "vmin": vmin, "vmax": vmax,
            "minor": [float(v) for v in ax.get_xticks(minor=True)],
        })
        plt.close(fig)
    return cases


def offset_labels():
    """ScalarFormatter offset/scientific: labels + the axis-end offset text."""
    lims = [(1e6, 2e6), (123456.0, 123789.0), (-1e-9, 1e-9), (99999990.0, 100000010.0),
            (0.0001, 0.0008), (1e10, 5e10), (0.0, 1.0)]
    cases = []
    for vmin, vmax in lims:
        fig, ax = plt.subplots()
        ax.set_xlim(vmin, vmax)
        fig.canvas.draw()
        cases.append({
            "vmin": vmin, "vmax": vmax,
            "ticks": [float(v) for v in ax.get_xticks()],
            "labels": [t.get_text() for t in ax.get_xticklabels()],
            "offset_text": ax.xaxis.get_offset_text().get_text(),
        })
        plt.close(fig)
    return cases


def hist_bins():
    """np.histogram-compatible binning (bins=int over data range)."""
    datasets = [
        [float(v) for v in np.linspace(0, 10, 47) ** 1.3],
        [float(v) for v in np.sin(np.linspace(0, 6.283, 100))],
        [1.0, 1.0, 2.0, 3.5, 3.5, 3.5, 9.0],
    ]
    cases = []
    for data in datasets:
        for bins in (10, 5):
            counts, edges = np.histogram(data, bins=bins)
            cases.append({"data": data, "bins": bins,
                          "counts": [int(c) for c in counts],
                          "edges": [float(e) for e in edges]})
    return cases


def bar_autoscale():
    """bar(): sticky-zero bottom + margined x (autoscale oracle)."""
    cases = []
    for heights in ([1.0, 2.0, 3.0], [3.0, -1.0, 2.0], [0.5, 0.9]):
        fig, ax = plt.subplots()
        ax.bar(range(len(heights)), heights)
        fig.canvas.draw()
        cases.append({"heights": heights,
                      "xlim": [float(v) for v in ax.get_xlim()],
                      "ylim": [float(v) for v in ax.get_ylim()]})
        plt.close(fig)
    return cases




def colormap_samples():
    """Colormap lookups incl. under/over/bad + norm values (v0.4 oracle)."""
    import math
    xs = [-0.5, 0.0, 0.1, 0.25, 0.5, 0.75, 0.99, 1.0, 1.5, float("nan")]
    cases = []
    for name in ["viridis", "plasma", "coolwarm", "gray", "jet", "tab10",
                 "viridis_r", "coolwarm_r", "RdBu_r", "gray_r", "jet_r", "tab10_r"]:
        cmap = matplotlib.colormaps[name]
        for x in xs:
            r, g, b, a = cmap(np.float64(x))
            cases.append({"cmap": name, "x": x if not math.isnan(x) else "nan",
                          "rgba": [float(r), float(g), float(b), float(a)]})
    return cases


def norm_cases():
    from matplotlib.colors import Normalize, LogNorm
    cases = []
    for vmin, vmax, vals in [(0.0, 10.0, [-5.0, 0.0, 2.5, 10.0, 20.0]),
                             (-1.0, 1.0, [-1.0, 0.0, 0.5, 1.0])]:
        n = Normalize(vmin, vmax)
        for v in vals:
            cases.append({"kind": "linear", "vmin": vmin, "vmax": vmax, "v": v,
                          "out": float(n(v))})
    for vmin, vmax, vals in [(1.0, 1000.0, [1.0, 10.0, 100.0, 1000.0, 5000.0]),
                             (0.1, 10.0, [0.1, 1.0, 10.0])]:
        n = LogNorm(vmin, vmax)
        for v in vals:
            cases.append({"kind": "log", "vmin": vmin, "vmax": vmax, "v": v,
                          "out": float(n(v))})
    return cases




def date_ticks():
    """Date axis oracle: xlim (datenums, 1970 epoch days) -> ticks/labels/offset
    via AutoDateLocator + ConciseDateFormatter."""
    import matplotlib.dates as mdates
    from datetime import datetime
    spans = [
        (datetime(2019, 3, 1), datetime(2026, 7, 1)),     # years
        (datetime(2026, 1, 15), datetime(2026, 11, 3)),   # months
        (datetime(2026, 7, 1), datetime(2026, 7, 11)),    # days
        (datetime(2026, 4, 16), datetime(2026, 7, 15)),   # 90 days: 14-day stride {1,15}
        (datetime(2026, 7, 14, 6), datetime(2026, 7, 15, 18)),  # hours
        (datetime(2026, 7, 15, 9, 0), datetime(2026, 7, 15, 10, 30)),  # minutes
        (datetime(2026, 7, 15, 9, 0, 0), datetime(2026, 7, 15, 9, 2, 0)),  # seconds-ish
    ]
    cases = []
    for d0, d1 in spans:
        fig, ax = plt.subplots()
        ax.set_xlim(mdates.date2num(d0), mdates.date2num(d1))
        loc = mdates.AutoDateLocator()
        fmt = mdates.ConciseDateFormatter(loc)
        ax.xaxis.set_major_locator(loc)
        ax.xaxis.set_major_formatter(fmt)
        fig.canvas.draw()
        cases.append({
            "vmin": float(mdates.date2num(d0)), "vmax": float(mdates.date2num(d1)),
            "ticks": [float(t) for t in ax.get_xticks()],
            "labels": [t.get_text() for t in ax.get_xticklabels()],
            "offset": ax.xaxis.get_offset_text().get_text(),
        })
        plt.close(fig)
    return cases


def annotate_arrows():
    """Annotation arrow pipeline oracle: FancyArrowPatch posA->posB with
    optional patchA clip, shrink circles, and '-'/'->'/'-|>' head transmute.
    All inputs/outputs in display px (IdentityTransform, dpi_cor=1)."""
    from matplotlib.patches import FancyArrowPatch, Rectangle
    from matplotlib.transforms import IdentityTransform

    cases_in = [
        # (posA, posB, style, lw, patchA rect or None)
        ((20.0, 30.0), (180.0, 140.0), "-", 1.0, None),
        ((20.0, 30.0), (180.0, 140.0), "->", 1.0, None),
        ((20.0, 30.0), (180.0, 140.0), "-|>", 1.0, None),
        ((70.0, 32.0), (180.0, 140.0), "->", 1.0, (40.0, 20.0, 60.0, 24.0)),
        ((120.0, 88.0), (30.0, 20.0), "-|>", 1.0, (90.0, 76.0, 60.0, 24.0)),
        ((20.0, 30.0), (180.0, 60.0), "->", 2.0, None),
    ]
    cases = []
    for posA, posB, style, lw, rect in cases_in:
        fap = FancyArrowPatch(posA, posB, arrowstyle=style, mutation_scale=10.0,
                              shrinkA=2.0, shrinkB=2.0, transform=IdentityTransform())
        fap.set_linewidth(lw)
        if rect is not None:
            fap.set_patchA(Rectangle(rect[:2], rect[2], rect[3],
                                     transform=IdentityTransform()))
        paths, fillable = fap._get_path_in_displaycoord()
        tail = paths[0].vertices
        head = paths[1].vertices if len(paths) > 1 else []
        cases.append({
            "posA": list(posA), "posB": list(posB), "style": style, "lw": lw,
            "patchA": list(rect) if rect else [],
            "tail": [float(tail[0][0]), float(tail[0][1]),
                     float(tail[-1][0]), float(tail[-1][1])],
            # first three head vertices (the CLOSEPOLY vertex of filled heads
            # is a dummy (0,0) in mpl)
            "head": [float(v) for xy in head[:3] for v in xy],
            "filled": bool(fillable[1]) if len(paths) > 1 else False,
        })
    return cases


def path_simplify():
    """Path simplification oracle: input polyline -> Path.cleaned(simplify=True)
    vertices/codes at the default threshold (rc path.simplify_threshold = 1/9).
    Inputs >= 128 vertices so should_simplify holds."""
    from matplotlib.path import Path as MPath

    def build(name, xs, ys, codes=None):
        p = MPath(np.column_stack([xs, ys]), codes)
        assert p.should_simplify, name
        # remove_nans first, like the real render pipeline (py_converters)
        cleaned = p.cleaned(remove_nans=True, simplify=True)
        out_v, out_c = [], []
        for verts, code in cleaned.iter_segments(simplify=False, remove_nans=False):
            if code == MPath.STOP:
                break
            out_v.append([float(verts[-2]), float(verts[-1])])
            out_c.append(int(code))
        return {"name": name,
                "in_x": [float(v) for v in xs], "in_y": [float(v) for v in ys],
                "in_codes": [int(c) for c in codes] if codes is not None else [],
                "out": [c for xy, c in zip(out_v, out_c) for c in ([xy[0], xy[1]] + [c])]}

    n = 200
    t = np.linspace(0.0, 40.0, n)
    cases = [
        build("collinear", np.arange(300.0), np.full(300, 5.0)),
        build("smallwave", t * 10.0, 0.05 * np.sin(t)),
        build("zigzag", np.arange(256.0) * 0.02,
              np.where(np.arange(256) % 2 == 0, 0.0, 0.04)),
        build("bigwave", t * 3.0, 8.0 * np.sin(t)),
        build("backtrack", np.concatenate([np.linspace(0, 30, 100),
                                           np.linspace(30, 12, 40),
                                           np.linspace(12, 60, 100)]),
              np.full(240, 1.0) + np.linspace(0, 0.02, 240)),
        build("with_gap", np.arange(200.0),
              np.concatenate([np.full(90, 2.0), [np.nan], np.full(109, 4.0)])),
    ]
    return cases


def axis_pipeline():
    """The full tick pipeline of one axis, as drawn: visible major/minor locations
    and labels, offset text. Covers the branches a default 6.4x4.8 figure with a
    round view never reaches (sub-decade logs, skipped decades, edge ticks, uneven
    or user-set majors, inverted axes, short date spans)."""
    import matplotlib.dates as mdates
    from matplotlib.transforms import _interval_contains_close
    default = (6.4, 4.8)
    cases_in = [
        # (scale, axis, figsize, vmin, vmax, set_ticks majors or [])
        # log: labels between decades (minor_thresholds (1, 0.4)) and AutoLocator fallback
        ("log", "y", default, 2.0, 8.0, []),
        ("log", "y", default, 1.0, 10.0, []),
        ("log", "x", default, 3.0, 30.0, []),
        ("log", "x", default, 0.5, 8.0, []),
        ("log", "x", default, 2.0, 5.0, []),
        ("log", "x", default, 1e-3, 2e-3, []),
        ("log", "x", default, 999.0, 1001.0, []),
        ("log", "x", default, 8.0, 2.0, []),
        ("log", "y", default, 0.02, 0.05, [0.02, 0.03, 0.05]),
        # log: stride > 1 (no minors), from the range or from the figure size
        ("log", "x", default, 1.0, 1e9, []),
        ("log", "x", default, 1.0, 1e10, []),
        ("log", "x", (3.0, 2.0), 1.0, 1e6, []),
        # log: decades far below the view must be trimmed in log space
        ("log", "x", default, 1e-6, 1e6, []),
        ("log", "x", default, 1e-14, 1e19, []),
        ("log", "x", default, 1e5, 1e-5, []),
        # linear minors: a tick on the view edge, uneven majors
        ("linear", "x", default, -0.7, 0.3, []),
        ("linear", "x", default, 0.3, -0.7, []),
        ("linear", "x", default, 0.0, 5.0, [0.0, 1.0, 5.0]),
        ("linear", "x", default, 0.0, 1.0, [1.0, 0.0, 0.5]),
        # offset text: unit exponent, ticks straddling a large power of ten
        ("linear", "x", default, 1.9995, 2.0005, []),
        ("linear", "x", default, -2.0005, -1.9995, []),
        ("linear", "x", default, 1.65799, 1.65805, []),
        ("linear", "y", (3.0, 2.0), 4.10815238254275, 4.110909752419563, []),
        ("linear", "y", (6.4, 2.0), 0.3727404930662514, 0.37275455907198735, []),
        # dates: ticks exactly on the limits, spans of whole units, 20 us rounding
        ("date", "x", default, 19000.0, 19000.002, []),
        ("date", "x", default, 19000.0, 19000.25, []),
        ("date", "x", default, 18546.5, 18546.51736111111, []),
        ("date", "x", default, 5543.0, 5543.035416666667, []),
        ("date", "x", default, 36308.73966431501, 36308.742005852306, []),
        ("date", "x", default, 28788.0, 28787.0, []),
        ("date", "x", default, 19000.5, 18999.9, []),
        ("date", "x", default, 18292.0, 18443.0, []),  # Jan 31 .. Jun 30: 5 months
        ("date", "x", default, -719162.0, 2932896.0, []),  # the whole valid range
        ("date", "x", default, -200.0, -150.0, []),
        ("date", "x", default, 19000.0, 19001.0, [19000.0, 19000.5 + 0.25 / 86400]),
        ("date", "x", default, 19000.0, 19000.0001, [19000.0, 19000.0 + 1.5 / 86400,
                                                     19000.0 + 3.0 / 86400]),
    ]
    cases = []
    for scale, name, figsize, vmin, vmax, majors in cases_in:
        fig, ax = plt.subplots(figsize=figsize)
        axis = ax.xaxis if name == "x" else ax.yaxis
        if scale == "log":
            axis._set_axes_scale("log")
        if scale == "linear":
            ax.minorticks_on()
        if scale == "date":
            loc = mdates.AutoDateLocator()
            axis.set_major_locator(loc)
            axis.set_major_formatter(mdates.ConciseDateFormatter(loc))
        if majors:
            axis.set_ticks(majors)
        (ax.set_xlim if name == "x" else ax.set_ylim)(vmin, vmax)
        fig.canvas.draw()
        interval = axis.get_transform().transform(axis.get_view_interval())

        def visible(minor):
            ticks = zip(axis.get_ticklocs(minor=minor), axis.get_ticklabels(minor=minor))
            return [(float(t), lab.get_text()) for t, lab in ticks
                    if _interval_contains_close(interval, axis.get_transform().transform(t))]
        cases.append({
            "scale": scale, "axis": name, "figsize": list(figsize),
            "vmin": vmin, "vmax": vmax, "fixed": majors,
            "major": [t for t, _ in visible(False)],
            "major_labels": [lab for _, lab in visible(False)],
            "offset": axis.get_offset_text().get_text(),
            "minor": [t for t, _ in visible(True)],
            "minor_labels": [lab for _, lab in visible(True)],
        })
        plt.close(fig)
    return cases


def singular_limits():
    """Locator.nonsingular for no data ("inf") and for a single value."""
    import matplotlib.dates as mdates
    inf = float("inf")
    cases = []
    for kind, vmin, vmax in [
            ("log", inf, -inf), ("log", 5.0, 5.0), ("log", 10.0, 10.0), ("log", 1000.0, 1000.0),
            ("log", 0.001, 0.001), ("log", 20.0, 3.0),
            ("date", inf, -inf), ("date", 19000.0, 19000.0), ("date", 19001.0, 19000.0)]:
        fig, ax = plt.subplots()
        if kind == "log":
            ax.set_xscale("log")
            loc = ax.xaxis.get_major_locator()
        else:
            loc = mdates.AutoDateLocator()
            ax.xaxis.set_major_locator(loc)
        lo, hi = loc.nonsingular(vmin, vmax)
        cases.append({"kind": kind, "vmin": vmin, "vmax": vmax, "lo": float(lo), "hi": float(hi)})
        plt.close(fig)
    return cases


# ---------------------------------------------------------------- emission

def stable(value, key=None):
    """Round floats to 15 significant digits: the 16th and 17th depend on the
    numpy/libm build, and regenerating must not churn unrelated tables. View
    limits and fixed ticks are literal inputs and stay exact."""
    if isinstance(value, dict):
        return {k: stable(v, k) for k, v in value.items()}
    if isinstance(value, list):
        return [stable(v, key) for v in value]
    if isinstance(value, float) and key not in ("vmin", "vmax", "fixed"):
        return float(f"{value:.15g}")
    return value


def cxx_str(s: str) -> str:
    out = s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
    return f'"{out}"'


def cxx_num(v: float) -> str:
    r = repr(float(v))
    if "nan" in r:
        return 'std::nan("")'
    if "inf" in r:
        return r.replace("inf", "HUGE_VAL")
    return r if ("." in r or "e" in r) else r + ".0"


def cxx_vec(vals, fn) -> str:
    return "{" + ", ".join(fn(v) for v in vals) + "}"


def emit_inc(data: dict) -> None:
    L = [f"// Generated by tests/fixtures/generate.py from matplotlib {matplotlib.__version__}"
         " — do not edit.",
         "#pragma once", "#include <cmath>", "#include <string>", "#include <vector>", "",
         "// clang-format off", "namespace fixtures {", ""]

    L.append("struct TickerRawCase { double vmin; double vmax; int nbins; "
             "std::vector<double> ticks; };")
    L.append("inline const std::vector<TickerRawCase> ticker_raw = {")
    for c in data["ticker_raw"]:
        L.append(f"    {{{cxx_num(c['vmin'])}, {cxx_num(c['vmax'])}, {c['nbins']}, "
                 f"{cxx_vec(c['ticks'], cxx_num)}}},")
    L.append("};\n")

    L.append("struct AxisTicksCase { double vmin; double vmax; std::vector<double> xticks; "
             "std::vector<std::string> xlabels; std::vector<double> yticks; "
             "std::vector<std::string> ylabels; };")
    L.append("inline const std::vector<AxisTicksCase> axis_ticks = {")
    for c in data["axis_ticks"]:
        L.append(f"    {{{cxx_num(c['vmin'])}, {cxx_num(c['vmax'])}, "
                 f"{cxx_vec(c['xticks'], cxx_num)}, {cxx_vec(c['xlabels'], cxx_str)}, "
                 f"{cxx_vec(c['yticks'], cxx_num)}, {cxx_vec(c['ylabels'], cxx_str)}}},")
    L.append("};\n")

    L.append("struct AutoscaleCase { double dlo; double dhi; double xlo; double xhi; "
             "double ylo; double yhi; };")
    L.append("inline const std::vector<AutoscaleCase> autoscale = {")
    for c in data["autoscale"]:
        L.append(f"    {{{cxx_num(c['dlo'])}, {cxx_num(c['dhi'])}, "
                 f"{cxx_num(c['xlim'][0])}, {cxx_num(c['xlim'][1])}, "
                 f"{cxx_num(c['ylim'][0])}, {cxx_num(c['ylim'][1])}}},")
    L.append("};\n")

    L.append("struct ColorCase { std::string spec; double r; double g; double b; double a; };")
    L.append("inline const std::vector<ColorCase> colors = {")
    for c in data["colors"]:
        r, g, b, a = c["rgba"]
        L.append(f"    {{{cxx_str(c['spec'])}, {cxx_num(r)}, {cxx_num(g)}, {cxx_num(b)}, "
                 f"{cxx_num(a)}}},")
    L.append("};\n")


    L.append("struct LogTicksCase { double vmin; double vmax; std::vector<double> major; "
             "std::vector<std::string> labels; std::vector<double> minor; };")
    L.append("inline const std::vector<LogTicksCase> log_ticks = {")
    for c in data["log_ticks"]:
        L.append(f"    {{{cxx_num(c['vmin'])}, {cxx_num(c['vmax'])}, "
                 f"{cxx_vec(c['major'], cxx_num)}, {cxx_vec(c['labels'], cxx_str)}, "
                 f"{cxx_vec(c['minor'], cxx_num)}}},")
    L.append("};\n")

    L.append("struct MinorTicksCase { double vmin; double vmax; std::vector<double> minor; };")
    L.append("inline const std::vector<MinorTicksCase> minor_ticks = {")
    for c in data["minor_ticks"]:
        L.append(f"    {{{cxx_num(c['vmin'])}, {cxx_num(c['vmax'])}, "
                 f"{cxx_vec(c['minor'], cxx_num)}}},")
    L.append("};\n")

    L.append("struct OffsetLabelsCase { double vmin; double vmax; std::vector<double> ticks; "
             "std::vector<std::string> labels; std::string offset_text; };")
    L.append("inline const std::vector<OffsetLabelsCase> offset_labels = {")
    for c in data["offset_labels"]:
        L.append(f"    {{{cxx_num(c['vmin'])}, {cxx_num(c['vmax'])}, "
                 f"{cxx_vec(c['ticks'], cxx_num)}, {cxx_vec(c['labels'], cxx_str)}, "
                 f"{cxx_str(c['offset_text'])}}},")
    L.append("};\n")

    L.append("struct HistBinsCase { std::vector<double> data; int bins; "
             "std::vector<int> counts; std::vector<double> edges; };")
    L.append("inline const std::vector<HistBinsCase> hist_bins = {")
    for c in data["hist_bins"]:
        L.append(f"    {{{cxx_vec(c['data'], cxx_num)}, {c['bins']}, "
                 f"{{{', '.join(str(v) for v in c['counts'])}}}, "
                 f"{cxx_vec(c['edges'], cxx_num)}}},")
    L.append("};\n")

    L.append("struct BarAutoscaleCase { std::vector<double> heights; double xlo; double xhi; "
             "double ylo; double yhi; };")
    L.append("inline const std::vector<BarAutoscaleCase> bar_autoscale = {")
    for c in data["bar_autoscale"]:
        L.append(f"    {{{cxx_vec(c['heights'], cxx_num)}, "
                 f"{cxx_num(c['xlim'][0])}, {cxx_num(c['xlim'][1])}, "
                 f"{cxx_num(c['ylim'][0])}, {cxx_num(c['ylim'][1])}}},")
    L.append("};\n")


    L.append("struct CmapSampleCase { std::string cmap; double x; "
             "double r; double g; double b; double a; };")
    L.append("inline const std::vector<CmapSampleCase> colormap_samples = {")
    for c in data["colormap_samples"]:
        x = 'std::nan("")' if c["x"] == "nan" else cxx_num(c["x"])
        r, g, b, a = c["rgba"]
        L.append(f'    {{{cxx_str(c["cmap"])}, {x}, {cxx_num(r)}, {cxx_num(g)}, '
                 f'{cxx_num(b)}, {cxx_num(a)}}},')
    L.append("};\n")

    L.append("struct NormCase { std::string kind; double vmin; double vmax; double v; "
             "double out; };")
    L.append("inline const std::vector<NormCase> norm_cases = {")
    for c in data["norm_cases"]:
        L.append(f'    {{{cxx_str(c["kind"])}, {cxx_num(c["vmin"])}, {cxx_num(c["vmax"])}, '
                 f'{cxx_num(c["v"])}, {cxx_num(c["out"])}}},')
    L.append("};\n")


    L.append("struct DateTicksCase { double vmin; double vmax; std::vector<double> ticks; "
             "std::vector<std::string> labels; std::string offset; };")
    L.append("inline const std::vector<DateTicksCase> date_ticks = {")
    for c in data["date_ticks"]:
        L.append(f'    {{{cxx_num(c["vmin"])}, {cxx_num(c["vmax"])}, '
                 f'{cxx_vec(c["ticks"], cxx_num)}, {cxx_vec(c["labels"], cxx_str)}, '
                 f'{cxx_str(c["offset"])}}},')
    L.append("};\n")

    L.append("struct AnnotateArrowCase { double ax; double ay; double bx; double by; "
             "std::string style; double lw; std::vector<double> patchA; "
             "double tail_x0; double tail_y0; double tail_x1; double tail_y1; "
             "std::vector<double> head; bool filled; };")
    L.append("inline const std::vector<AnnotateArrowCase> annotate_arrows = {")
    for c in data["annotate_arrows"]:
        L.append(f'    {{{cxx_num(c["posA"][0])}, {cxx_num(c["posA"][1])}, '
                 f'{cxx_num(c["posB"][0])}, {cxx_num(c["posB"][1])}, '
                 f'{cxx_str(c["style"])}, {cxx_num(c["lw"])}, '
                 f'{cxx_vec(c["patchA"], cxx_num)}, '
                 f'{cxx_num(c["tail"][0])}, {cxx_num(c["tail"][1])}, '
                 f'{cxx_num(c["tail"][2])}, {cxx_num(c["tail"][3])}, '
                 f'{cxx_vec(c["head"], cxx_num)}, {"true" if c["filled"] else "false"}}},')
    L.append("};\n")

    L.append("struct PathSimplifyCase { std::string name; std::vector<double> in_x; "
             "std::vector<double> in_y; std::vector<int> in_codes; "
             "std::vector<double> out; };  // out: x,y,code triples")
    L.append("inline const std::vector<PathSimplifyCase> path_simplify = {")
    for c in data["path_simplify"]:
        L.append(f'    {{{cxx_str(c["name"])}, {cxx_vec(c["in_x"], cxx_num)}, '
                 f'{cxx_vec(c["in_y"], cxx_num)}, '
                 f'{{{", ".join(str(v) for v in c["in_codes"])}}}, '
                 f'{cxx_vec(c["out"], cxx_num)}}},')
    L.append("};\n")

    L.append("struct AxisPipelineCase { std::string scale; std::string axis; double w; double h; "
             "double vmin; double vmax; std::vector<double> fixed; std::vector<double> major; "
             "std::vector<std::string> major_labels; std::string offset; "
             "std::vector<double> minor; std::vector<std::string> minor_labels; };")
    L.append("inline const std::vector<AxisPipelineCase> axis_pipeline = {")
    for c in data["axis_pipeline"]:
        L.append(f'    {{{cxx_str(c["scale"])}, {cxx_str(c["axis"])}, '
                 f'{cxx_num(c["figsize"][0])}, {cxx_num(c["figsize"][1])}, '
                 f'{cxx_num(c["vmin"])}, {cxx_num(c["vmax"])}, {cxx_vec(c["fixed"], cxx_num)}, '
                 f'{cxx_vec(c["major"], cxx_num)}, {cxx_vec(c["major_labels"], cxx_str)}, '
                 f'{cxx_str(c["offset"])}, '
                 f'{cxx_vec(c["minor"], cxx_num)}, {cxx_vec(c["minor_labels"], cxx_str)}}},')
    L.append("};\n")

    L.append("struct SingularLimitsCase { std::string kind; double vmin; double vmax; "
             "double lo; double hi; };")
    L.append("inline const std::vector<SingularLimitsCase> singular_limits = {")
    for c in data["singular_limits"]:
        L.append(f'    {{{cxx_str(c["kind"])}, {cxx_num(c["vmin"])}, {cxx_num(c["vmax"])}, '
                 f'{cxx_num(c["lo"])}, {cxx_num(c["hi"])}}},')
    L.append("};\n")

    L += ["} // namespace fixtures", "// clang-format on", ""]
    (HERE / "fixtures.inc").write_text("\n".join(L), encoding="utf-8")


if __name__ == "__main__":
    data = {
        "ticker_raw": ticker_raw(),
        "axis_ticks": axis_ticks(),
        "autoscale": autoscale(),
        "colors": colors(),
        "log_ticks": log_ticks(),
        "minor_ticks": minor_ticks(),
        "offset_labels": offset_labels(),
        "hist_bins": hist_bins(),
        "bar_autoscale": bar_autoscale(),
        "colormap_samples": colormap_samples(),
        "norm_cases": norm_cases(),
        "date_ticks": date_ticks(),
        "annotate_arrows": annotate_arrows(),
        "path_simplify": path_simplify(),
        "axis_pipeline": axis_pipeline(),
        "singular_limits": singular_limits(),
    }
    data = stable(data)
    for name, cases in data.items():
        (HERE / f"{name}.json").write_text(json.dumps({**META, "cases": cases}, indent=1),
                                           encoding="utf-8")
        print(f"{name}.json: {len(cases)} cases")
    emit_inc(data)
    print("fixtures.inc written")

    figures = {"view_limits": figure_cases.view_limits(),
               "figure_texts": figure_cases.figure_texts(),
               "contours": figure_cases.contours(),
               "rc_values": figure_cases.rc_values(),
               "math_boxes": figure_cases.math_boxes()}
    (HERE / "figures.json").write_text(json.dumps({**META, **figures}, indent=1),
                                       encoding="utf-8")
    figure_cases.emit(HERE / "figures.inc", figures, cxx_str)
    print("figures.json, figures.inc written")
