"""Median per-operation times from results/ops_bench.csv, printed as markdown tables.
Usage: python scripts/ops_table.py results/ops_bench.csv
"""
import csv, statistics, sys
from collections import defaultdict

rows = list(csv.DictReader(open(sys.argv[1] if len(sys.argv) > 1 else "results/ops_bench.csv")))
GRAPHS = [g for g in dict.fromkeys(r["graph"] for r in rows)]
ALGOS = [("naive", "naive", "0"), ("G1", "g1", "0"), ("BCHN b=25", "bchn", "25"), ("BCHN b=2", "bchn", "2")]

def pick(g, algo, beta):
    return [r for r in rows if r["graph"] == g and r["algo"] == algo and r["beta"] == beta]

def med(rs, col, scale=1.0):
    v = [float(r[col]) * scale for r in rs if r[col] != ""]
    return (statistics.median(v), min(v), max(v)) if v else None

def fmt(x, d=2):
    return "-" if x is None else f"{x[0]:,.{d}f}"

def spread(x, d=2):
    return "-" if x is None else f"{x[1]:,.{d}f}-{x[2]:,.{d}f}"

bad = [r for r in rows if r["check"] not in ("full_ok", "proper_ok")]
print(f"runs: {len(rows)}, failed checks: {len(bad)}")
fb = sum(int(r["fallbacks"]) for r in rows if r["fallbacks"])
print(f"sampling fallbacks: {fb}\n")

for title, col, scale, d in [("Insert one edge (us)", "ins_us", 1, 2), ("Delete one edge (us)", "del_us", 1, 2),
                            ("Mixed update (us)", "upd_us", 1, 2), ("Create empty structure (ms)", "setup_ms", 1, 1),
                            ("Load whole graph edge by edge (s)", "load_s", 1, 2),
                            ("Load, per edge (us)", "load_us_per_edge", 1, 2), ("Peak memory (MB)", "peak_mb", 1, 0)]:
    print(f"### {title}\n")
    print("| graph | " + " | ".join(a[0] for a in ALGOS) + " |")
    print("|---" * (len(ALGOS) + 1) + "|")
    for g in GRAPHS:
        print(f"| {g} | " + " | ".join(fmt(med(pick(g, a, b), col, scale), d) for _, a, b in ALGOS) + " |")
    print()
    print("spread (min-max over seeds):")
    for g in GRAPHS:
        print(f"  {g}: " + "; ".join(f"{n} {spread(med(pick(g, a, b), col, scale), d)}" for n, a, b in ALGOS))
    print()

print("### Static greedy from scratch\n")
print("| graph | n | m0 | Delta | CSR build (ms) | greedy (ms) | total (ms) | colours |")
print("|---|---|---|---|---|---|---|---|")
for g in GRAPHS:
    rs = pick(g, "static", "0")
    c = med(rs, "static_csr_s", 1e3); gr = med(rs, "static_greedy_s", 1e3)
    tot = [(float(r["static_csr_s"]) + float(r["static_greedy_s"])) * 1e3 for r in rs]
    r0 = rs[0]
    print(f"| {g} | {int(r0['n']):,} | {int(r0['m0']):,} | {int(r0['Delta']):,} | {fmt(c,1)} | {fmt(gr,1)} | "
          f"{statistics.median(tot):,.1f} | {r0['static_colours']} |")
print()
print("### Colours, levels, recolours per update\n")
for g in GRAPHS:
    for n, a, b in ALGOS:
        rs = pick(g, a, b)
        print(f"  {g} {n}: colours {rs[0]['colours_after_updates']}, levels {rs[0]['levels']}, "
              f"recolours/upd {fmt(med(rs, 'recolours_per_upd'), 4)}, load recolours/edge {fmt(med(rs, 'load_recolours_per_edge'), 4)}")
