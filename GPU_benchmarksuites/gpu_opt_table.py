"""Old (--opt 0) vs optimized (--opt 1) GPU code, median over seeds, as markdown.
Usage: python GPU_benchmarksuites/gpu_opt_table.py results/gpu_opt_bench.csv
"""
import csv, statistics, sys
from collections import defaultdict

rows = list(csv.DictReader(open(sys.argv[1] if len(sys.argv) > 1 else "results/gpu_opt_bench.csv")))
bad = [r for r in rows if r["check"] != "ok"]
print(f"runs: {len(rows)}, failed checks: {len(bad)}")
for r in bad:
    print("  FAILED:", r["graph"], r["algo"], r["device"], r["batch"], r["seed"], r["opt"], r["check"])
med = lambda xs: statistics.median(xs) if xs else float("nan")
G = defaultdict(list)
for r in rows:
    G[(r["graph"], r["algo"], r["device"], int(r["batch"]), r["opt"])].append(r)
graphs = sorted({k[0] for k in G})
for g in graphs:
    print(f"\n### {g}\n")
    cpu = {a: med([float(r["upd_us"]) for r in G.get((g, a, "cpu", 1, "0"), [])]) for a in ("naive", "g1")}
    print(f"CPU, one update at a time: naive {cpu['naive']:.3f} us, G1 {cpu['g1']:.3f} us per update\n")
    print("| algo | batch | old us/update | new us/update | speed-up | old us/batch | new us/batch | rounds/batch | new vs CPU |")
    print("|---|---|---|---|---|---|---|---|---|")
    for a in ("naive", "g1"):
        for B in sorted({k[3] for k in G if k[0] == g and k[2] == "gpu"}):
            o, n = G.get((g, a, "gpu", B, "0"), []), G.get((g, a, "gpu", B, "1"), [])
            if not o or not n:
                continue
            uo, un = med([float(r["upd_us"]) for r in o]), med([float(r["upd_us"]) for r in n])
            bo, bn = med([float(r["batch_us"]) for r in o]), med([float(r["batch_us"]) for r in n])
            rb = med([float(r["rounds_per_batch"]) for r in n])
            vs = cpu[a] / un if un > 0 else float("nan")
            print(f"| {a} | {B:,} | {uo:.4f} | {un:.4f} | {uo/un:.2f}x | {bo:.1f} | {bn:.1f} | {rb:.2f} | {vs:.2f}x |")
