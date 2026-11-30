"""Tables for the clash-only timing (results/clash_bench.csv), median over seeds.
Usage: python scripts/clash_table.py results/clash_bench.csv
"""
import csv, statistics, sys
from collections import defaultdict

rows = list(csv.DictReader(open(sys.argv[1] if len(sys.argv) > 1 else "results/clash_bench.csv")))
G = defaultdict(list)
for r in rows:
    G[(r["graph"], r["algo"], r["beta"], r["phase"])].append(r)
ALGOS = [("naive", "naive", "0"), ("G1", "g1", "0"), ("BCHN b=25", "bchn", "25"), ("BCHN b=2", "bchn", "2")]

def med(g, a, b, ph, col):
    v = [float(r[col]) for r in G.get((g, a, b, ph), [])]
    return statistics.median(v) if v else None

def f(x, d):
    return "-" if x is None else f"{x:,.{d}f}"

for ph, title in [("updates", "3 graphs, 200,000 random updates"), ("load", "3 graphs, building the graph (90% of edges)"),
                  ("stream", "real timestamped streams")]:
    graphs = list(dict.fromkeys(r["graph"] for r in rows if r["phase"] == ph))
    if not graphs:
        continue
    for col, name, scale, d in [("avg_ns", "average time to fix one clash (us)", 1e-3, 3),
                                ("p99_ns", "99% of clash fixes take less than (us)", 1e-3, 3),
                                ("max_ns", "slowest single clash fix (us)", 1e-3, 1),
                                ("clashes", "number of clashes", 1, 0),
                                ("total_ms", "total time spent fixing clashes (ms)", 1, 2)]:
        print(f"\n### {title}: {name}\n")
        print("| graph | " + " | ".join(a[0] for a in ALGOS) + " |")
        print("|---" * (len(ALGOS) + 1) + "|")
        for g in graphs:
            print(f"| {g} | " + " | ".join(f(None if (x := med(g, a, b, ph, col)) is None else x * scale, d) for _, a, b in ALGOS) + " |")
