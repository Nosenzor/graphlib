#!/usr/bin/env python3
"""Benchmark regression gate (CI). Thresholds are 9-18x the M-series baselines
in benchmarks/BASELINES.md — generous enough for shared CI runners, tight
enough to catch a lost fast path (the scatter fast path alone is worth ~30x).
A gated benchmark that did not run (renamed, filtered out, errored) fails the gate.

Usage: check_thresholds.py <benchmark_json>
"""
import json
import sys

# benchmark name -> ceiling in ms. Shared CI runners have run 3-6x slower
# than the M-series baselines; ceilings sit 9-18x above the baseline — far
# below the 20-30x regressions the gate exists to catch (lost fast paths).
THRESHOLDS = {
    "BM_line_draw/1000000": 250.0,               # baseline 22 ms
    "BM_line_savefig_png/10000000/min_warmup_time:0.500": 2500.0,  # 268 ms
    "BM_scatter_draw/1000000": 2000.0,           # 187 ms
    "BM_line_svg/100000": 25.0,                  # 1.4 ms
    "BM_text_mathtext": 10.0,                    # 0.75 ms
}

with open(sys.argv[1], encoding="utf-8") as f:
    data = json.load(f)
failures = []
seen = set()
for bench in data["benchmarks"]:
    name = bench["name"]
    if name in THRESHOLDS and not bench.get("error_occurred", False):
        if bench["time_unit"] != "ms":
            sys.exit(f"{name}: expected time_unit ms, got {bench['time_unit']}")
        seen.add(name)
        ms = bench["real_time"]
        limit = THRESHOLDS[name]
        status = "FAIL" if ms > limit else "ok"
        print(f"{status:4} {name}: {ms:.1f} ms (limit {limit:.0f} ms)")
        if ms > limit:
            failures.append(name)

problems = []
if failures:
    problems.append(f"benchmark regression: {', '.join(failures)}")
if missing := sorted(THRESHOLDS.keys() - seen):
    problems.append(f"gated benchmarks not run: {', '.join(missing)}")
if problems:
    sys.exit("\n".join(problems))
print("all gated benchmarks within thresholds")
