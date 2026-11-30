"""Median times from results/stream_bench.csv (real timestamped streams), as markdown.
Usage: python scripts/stream_table.py results/stream_bench.csv
"""
import csv, statistics, sys
from collections import OrderedDict

rows = list(csv.DictReader(open(sys.argv[1] if len(sys.argv) > 1 else "results/stream_bench.csv")))
ALGOS = [("naive", "naive", "0"), ("G1", "g1", "0"), ("BCHN b=25", "bchn", "25"), ("BCHN b=2", "bchn", "2")]
keys = list(OrderedDict.fromkeys((r["graph"], r["window_days"]) for r in rows))

def pick(g, w, a, b):
    return [r for r in rows if r["graph"] == g and r["window_days"] == w and r["algo"] == a and r["beta"] == b]

def med(rs, col):
    v = [float(r[col]) for r in rs if r[col] != ""]
    return statistics.median(v) if v else None

def f(x, d=3):
    return "-" if x is None else f"{x:,.{d}f}"

bad = [r for r in rows if r["check"] != "full_ok"]
print(f"runs: {len(rows)}, failed checks: {len(bad)}\n")
print("| graph | window | n | max edges | Delta | inserts | deletes |")
print("|---|---|---|---|---|---|---|")
for g, w in keys:
    r = rows[[i for i, x in enumerate(rows) if x["graph"] == g and x["window_days"] == w][0]]
    print(f"| {g} | {w} d | {int(r['n']):,} | {int(r['max_edges']):,} | {int(r['Delta']):,} | {int(r['n_ins']):,} | {int(r['n_del']):,} |")
for title, col, d in [("Insert (us)", "ins_us", 3), ("Delete (us)", "del_us", 3), ("Total stream time (s)", "total_s", 3),
                      ("Recolours per insert", "recolours_per_ins", 4), ("Colours used", "colours", 0),
                      ("Peak MB", "peak_mb", 0)]:
    print(f"\n### {title}\n")
    print("| graph | window | " + " | ".join(a[0] for a in ALGOS) + " | seeds |")
    print("|---" * (len(ALGOS) + 3) + "|")
    for g, w in keys:
        cells = [f(med(pick(g, w, a, b), col), d) for _, a, b in ALGOS]
        n = min(len(pick(g, w, a, b)) for _, a, b in ALGOS)
        print(f"| {g} | {w} d | " + " | ".join(cells) + f" | {n} |")
print("\n### naive: neighbours scanned per insert (avg) and largest single scan\n")
for g, w in keys:
    rs = pick(g, w, "naive", "0")
    print(f"  {g} {w}d: avg {f(med(rs, 'naive_scan_per_ins'), 3)}, max {f(med(rs, 'naive_max_scan'), 0)}")
print("\n### spread (min-max) of ins_us / del_us\n")
for g, w in keys:
    parts = []
    for n, a, b in ALGOS:
        rs = pick(g, w, a, b)
        i = [float(r["ins_us"]) for r in rs]; dd = [float(r["del_us"]) for r in rs]
        if i: parts.append(f"{n} ins {min(i):.3f}-{max(i):.3f} del {min(dd):.3f}-{max(dd):.3f}")
    print(f"  {g} {w}d: " + "; ".join(parts))
