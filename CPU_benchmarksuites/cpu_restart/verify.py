"""Verify final campaign completeness and repeated deterministic outputs."""
import csv
import json
from collections import Counter
from pathlib import Path

out=Path("results/cpu_restart")
def read(name):
    with (out/(name+".csv")).open() as f: return list(csv.DictReader(f))
counts={"normal":121,"extra_large":24,"large_clash":14,"temporal":132,"targeted":36,
        "instrumented":117,"ablation":81,"temporal_instrumented":120,"instrumented_repeat":36,
        "temporal_instrumented_repeat":120,"fixed_seed_repeat":30,"interference_repeat":6}
for name,n in counts.items():
    rows=read(name)
    assert len(rows)==n,(name,len(rows),n)
    assert all(r['check'] in ('ok','proper_ok','full_ok') for r in rows),name
    assert all(None not in r and None not in r.values() for r in rows),name
    keys=[tuple(r[k] for k in ["graph","algo","build","seed","run_seed","beta","init","window_days","toggles"] if k in r) for r in rows]
    assert len(set(keys))==len(keys),name
for name,n in [("prof",54),("clash",274),("clash_repeat",192)]:
    assert len(read(name))==n,(name,len(read(name)),n)
logs=[json.loads(row) for row in (out/"runs.jsonl").read_text().splitlines()]
assert all(r["exit"]==0 and r["affinity"]==4 for r in logs)
assert Counter(r["suite"] for r in logs)=={k:v for k,v in counts.items() if k!="gpu_cpu"}
def key(r):return tuple(r.get(k) for k in ['graph','algo','init','beta','run_seed'])
original={key(r):r for r in read("normal")}
det=["n","m","Delta","m0","levels","load_recolours_per_edge","updates","n_ins","n_del","recolours_per_upd","a_per_upd","b_per_upd","c_per_upd","colours_after_load","colours_after_updates","fallbacks"]
for r in read("fixed_seed_repeat"):
    assert all(original[key(r)][k]==r[k] for k in det),(key(r),"repeat counters")
for r in read("instrumented")+read("instrumented_repeat")+read("large_clash"):
    assert all(original[key(r)][k]==r[k] for k in det),(key(r),"instrumented counters")
for data in [read("normal"),read("extra_large")]:
    for r in data:
        if r["algo"]!="static":
            assert r["n_ins"]==r["n_del"]=="100000" and r["updates"]=="200000"
print(f"{sum(counts.values())} benchmark trials verified. Affinity, row counts, final checks and same-seed random-stream counters agree.")

