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

# Only the sequential CPU branch of the CUDA comparison harness.
for graph in small:
    for seed in seeds:
        for algo in ("naive","g1"):
            cmd=[str(out/"bin"/"gpu_cpu.exe"),"--graph",graphfile(graph),"--seed",str(seed),"--algos",algo,
                 "--batches","","--cpu","1","--check","1","--header"]
            proc=subprocess.Popen(cmd,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
            k=C.windll.kernel32
            h=C.c_void_p(int(proc._handle))
            assert k.SetProcessAffinityMask(h,4)
            m,s=C.c_size_t(),C.c_size_t()
            assert k.GetProcessAffinityMask(h,C.byref(m),C.byref(s)) and m.value==4
            stdout,stderr=proc.communicate()
            assert proc.returncode==0,(cmd,stderr)
            head,row=stdout.strip().splitlines()
            assert row.endswith(",ok") and ",cpu," in row,row
            if not (out/"gpu_cpu.csv").exists(): append("gpu_cpu.csv",head)
            append("gpu_cpu.csv",row)
