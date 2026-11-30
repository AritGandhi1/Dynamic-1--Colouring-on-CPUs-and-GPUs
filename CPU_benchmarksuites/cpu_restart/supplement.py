"""Run serially after run.py, using the same verified processor affinity."""
import csv
import ctypes as C
import random
import subprocess
import time
from pathlib import Path
from run import run, normal, seeds, out, graphfile, small, large, pairs, classic, append

for graph in large:
    for seed in (2,3):
        cases=pairs.copy()
        random.Random(seed+3).shuffle(cases)
        for algo,beta in cases:
            run("bench",["--graph",graphfile(graph),"--algo",algo,"--beta",beta,"--check",2],seed,"extra_large")
    for algo,beta in [("naive",0),*pairs]:
        run("clash",["--graph",graphfile(graph),"--algo",algo,"--beta",beta,"--check",2],1,"large_clash")

for graph in small:
    for seed in seeds:
        for a,b in classic:
            run("clash",["--graph",graphfile(graph),"--algo",a,"--beta",b,"--check",2],seed,"instrumented_repeat")

for graph in sorted(Path("../data/temporal").glob("*.txt")):
    for window in (30,365):
        for seed in seeds:
            for a,b in classic:
                run("stream_clash",["--file",graph,"--window-days",window,"--algo",a,"--beta",b],seed,"temporal_instrumented_repeat")

for graph in small+large:
    # Same stream, seed and binary as the first campaign, reversed pair ordering.
    for algo,beta in reversed(pairs):
        run("bench",["--graph",graphfile(graph),"--algo",algo,"--beta",beta,"--check",2],1,"fixed_seed_repeat")



# Repeat both sides of the three matched pairs with the largest measured
# sibling activity. Keep all observations separate from primary speedups.
import json
from statistics import median
audit=[json.loads(line) for line in (out/"runs.jsonl").read_text().splitlines()]
suspect={}
for trial in audit:
    if trial["suite"] not in ["normal","extra_large"]:
        continue
    ar=trial["args"]
    def arg(name,default):
        return ar[ar.index(name)+1] if name in ar else default
    a=arg("--algo","")
    b=int(arg("--beta","0"))
    if (a,b) not in pairs or arg("--init","random")!="random":
        continue
    key=(arg("--graph",""),a.removesuffix("fast"),b,trial["seed"])
    suspect[key]=max(suspect.get(key,0),trial["cpu3_busy_pct"])
for (path,algo,beta,seed),sibling in sorted(suspect.items(),key=lambda entry:-entry[1])[:3]:
    for binary_algo in [algo+"fast",algo]:
        run("bench",["--graph",path,"--algo",binary_algo,"--beta",beta,"--check",2],seed,"interference_repeat")
