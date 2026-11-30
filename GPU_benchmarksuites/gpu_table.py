"""Tables from gpu_bench output (median over seeds), as markdown.
Usage: python GPU_benchmarksuites/gpu_table.py results/gpu_bench.csv
"""
import csv, statistics, sys
from collections import defaultdict

rows = list(csv.DictReader(open(sys.argv[1] if len(sys.argv) > 1 else "results/gpu_bench.csv")))
bad = [r for r in rows if r["check"] != "ok"]
print(f"runs: {len(rows)}, failed checks: {len(bad)}")
for r in bad:
    print("  FAILED:", r["graph"], r["algo"], r["device"], r["batch"], r["seed"], r["check"])

G = defaultdict(list)
for r in rows:
    G[(r["graph"], r["algo"], r["device"], int(r["batch"]))].append(r)

def med(g, a, d, b, col):
    v = [float(r[col]) for r in G.get((g, a, d, b), [])]
    return statistics.median(v) if v else None

def f(x, d=3):
    return "-" if x is None else f"{x:,.{d}f}"

def ratio(a, b):
    return "-" if a is None or b is None or b == 0 else f"{a / b:,.1f}x"

graphs = list(dict.fromkeys(r["graph"] for r in rows))
batches = sorted({int(r["batch"]) for r in rows if r["device"] == "gpu"})

print("\n### Time per update (us), and speed-up over the CPU version\n")
print("| graph | batch size | naive GPU | G1 GPU | naive: GPU vs CPU | G1: GPU vs CPU | faster on GPU |")
print("|---|---|---|---|---|---|---|")
for g in graphs:
    cn, cg = med(g, "naive", "cpu", 1, "upd_us"), med(g, "g1", "cpu", 1, "upd_us")
    print(f"| {g} | CPU, 1 at a time | {f(cn)} | {f(cg)} | | | {'naive' if cn < cg else 'G1'} |")
    for b in batches:
        n, q = med(g, "naive", "gpu", b, "upd_us"), med(g, "g1", "gpu", b, "upd_us")
        win = "-" if n is None or q is None else ("naive" if n < q else "G1") + f" ({ratio(max(n, q), min(n, q))})"
        print(f"| | {b:,} | {f(n)} | {f(q)} | {ratio(cn, n)} | {ratio(cg, q)} | {win} |")

print("\n### Insert vs delete on the GPU (us per update)\n")
print("| graph | batch size | naive insert | naive delete | G1 insert | G1 delete |")
print("|---|---|---|---|---|---|")
for g in graphs:
    for b in batches:
        print(f"| {g} | {b:,} | " + " | ".join(f(med(g, a, "gpu", b, c)) for a in ("naive", "g1") for c in ("ins_us", "del_us")) + " |")

print("\n### Fixing rounds, slowest thread, colours\n")
print("'rounds' = fix-up rounds per batch (average / most). 'slowest' = most neighbours one thread looked at in one recolour.\n")
print("| graph | batch size | naive rounds | G1 rounds | naive slowest | G1 slowest | naive recolours | G1 recolours | colours naive | colours G1 |")
print("|---|---|---|---|---|---|---|---|---|---|")
for g in graphs:
    for b in batches:
        def rr(a):
            x, y = med(g, a, "gpu", b, "rounds_per_batch"), med(g, a, "gpu", b, "max_rounds")
            return "-" if x is None else f"{x:.2f} / {y:.0f}"
        print(f"| {g} | {b:,} | {rr('naive')} | {rr('g1')} | " +
              " | ".join(f(med(g, a, "gpu", b, c), 0) for c in ("max_scan", "recolours", "colours") for a in ("naive", "g1")) + " |")
    print(f"| | CPU | | | | | {f(med(g, 'naive', 'cpu', 1, 'recolours'), 0)} | {f(med(g, 'g1', 'cpu', 1, 'recolours'), 0)} | "
          f"{f(med(g, 'naive', 'cpu', 1, 'colours'), 0)} | {f(med(g, 'g1', 'cpu', 1, 'colours'), 0)} |")

print("\n### Load: add 90% of the edges to an empty graph (s)\n")
print("| graph | CPU naive | CPU G1 | " + " | ".join(f"GPU naive B={b:,} | GPU G1 B={b:,}" for b in batches) + " |")
print("|---" * (3 + 2 * len(batches)) + "|")
for g in graphs:
    print(f"| {g} | {f(med(g, 'naive', 'cpu', 1, 'load_s'))} | {f(med(g, 'g1', 'cpu', 1, 'load_s'))} | " +
          " | ".join(f(med(g, a, "gpu", b, "load_s")) for b in batches for a in ("naive", "g1")) + " |")
