#!/usr/bin/env python3
"""Median over seeds of results/bench.csv -> results/summary.md (markdown tables)."""
import csv, statistics, sys
from collections import defaultdict

src = sys.argv[1] if len(sys.argv) > 1 else "results/bench.csv"
dst = sys.argv[2] if len(sys.argv) > 2 else "results/summary.md"
rows = list(csv.DictReader(open(src)))
order = ["roadNet-CA", "soc-Slashdot0902", "flickrEdges", "cit-Patents", "graph500-scale21-ef16"]

def key(r):
    a = r["algo"]
    if a == "bchn": a = f"bchn b={r['beta']}"
    if r["init"] == "zero" and r["algo"] in ("g1", "bchn"): a += " (zero init)"
    return r["graph"], a

groups = defaultdict(list)
for r in rows:
    groups[key(r)].append(r)

def med(rs, col):
    v = [float(r[col]) for r in rs if r.get(col) not in (None, "")]
    return statistics.median(v) if v else None

def f(x, nd=2):
    if x is None: return ""
    if abs(x) >= 1000: return f"{x:,.0f}"
    if abs(x) >= 100: return f"{x:.0f}"
    return f"{x:.{nd}f}"

algos = ["naive", "g1", "g1 (zero init)", "bchn b=2", "bchn b=2 (zero init)", "bchn b=4", "bchn b=25"]
out = []
out.append("# Benchmark summary (median of seeds; 1 CPU thread)\n")
out.append(f"Source: `{src}`, {len(rows)} runs.\n")

out.append("## Graphs and the static baseline\n")
out.append("| graph | n | m | Delta | static greedy colours | CSR build (ms) | greedy (ms) |")
out.append("|---|---|---|---|---|---|---|")
static = {}
for g in order:
    rs = groups.get((g, "static"))
    if not rs: continue
    t = med(rs, "static_greedy_s"); c = med(rs, "static_csr_s")
    static[g] = (t, c)
    r0 = rs[0]
    out.append(f"| {g} | {int(r0['n']):,} | {int(r0['m']):,} | {int(r0['Delta']):,} | {f(med(rs,'static_colours'),0)} | {f(1e3*c)} | {f(1e3*t)} |")

out.append("\n## Per-update cost\n")
out.append("`upd us` = mean microseconds per update in the 200k-update phase. `load us` = per inserted edge while building the graph from empty. "
           "`break-even` = the batch size above which recolouring from scratch (CSR build + greedy) becomes cheaper than applying the batch one update at a time.\n")
out.append("| graph | algo | levels | load us | upd us | recolours/upd | load recolours/edge | colours | break-even batch | peak MB | check |")
out.append("|---|---|---|---|---|---|---|---|---|---|---|")
for g in order:
    for a in algos:
        rs = groups.get((g, a))
        if not rs: continue
        u = med(rs, "upd_us")
        be = ""
        if g in static and u:
            t, c = static[g]
            be = f"{(t + c) / (u * 1e-6):,.0f}"
        checks = set(r["check"] for r in rs)
        out.append(f"| {g} | {a} | {rs[0]['levels']} | {f(med(rs,'load_us_per_edge'))} | {f(u)} | {f(med(rs,'recolours_per_upd'),4)} | "
                   f"{f(med(rs,'load_recolours_per_edge'),4)} | {f(med(rs,'colours_after_updates'),0)} | {be} | {f(med(rs,'peak_mb'))} | {'/'.join(sorted(checks))} |")

out.append("\n## BCHN level maintenance (update phase, per update)\n")
out.append("| graph | beta | levels | moves up | moves down | neighbour entries touched by moves |")
out.append("|---|---|---|---|---|---|")
for g in order:
    for b in ("2", "4", "25"):
        rs = groups.get((g, f"bchn b={b}"))
        if not rs: continue
        out.append(f"| {g} | {b} | {rs[0]['levels']} | {f(med(rs,'a_per_upd'),4)} | {f(med(rs,'b_per_upd'),4)} | {f(med(rs,'c_per_upd'),3)} |")

out.append("\n## Seed spread of `upd us` (min-max over seeds)\n")
out.append("| graph | algo | min | max |")
out.append("|---|---|---|---|")
for g in order:
    for a in algos:
        rs = groups.get((g, a))
        if not rs: continue
        v = [float(r["upd_us"]) for r in rs]
        out.append(f"| {g} | {a} | {f(min(v))} | {f(max(v))} |")

open(dst, "w").write("\n".join(out) + "\n")
print("\n".join(out))
