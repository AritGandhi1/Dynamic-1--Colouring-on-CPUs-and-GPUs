"""Serial reproduction driver. Run from the project root with native Windows Python."""
import csv
import ctypes as C
import datetime
import json
import os
from pathlib import Path
import random
import subprocess
import time

out = Path("results/cpu_restart")
small = ["soc-Slashdot0902", "flickrEdges", "roadNet-CA"]
large = ["cit-Patents", "graph500-scale21-ef16"]
seeds = [1, 2, 3]
pairs = [("g1",0),("g1fast",0),("bchn",2),("bchnfast",2),("bchn",25),("bchnfast",25)]
classic = [("naive",0),("g1",0),("bchn",2),("bchn",25)]
clock = time.monotonic
k = C.windll.kernel32
def utilization():
    vals = [C.c_uint64() for _ in range(3)]
    assert k.GetSystemTimes(*(C.byref(v) for v in vals))
    return [v.value for v in vals]
class CoreTimes(C.Structure):
    _fields_=[(f,C.c_int64) for f in ["idle","kernel","user","dpc","interrupt"]]+[("count",C.c_uint32)]
def cores():
    n=os.cpu_count()
    data=(CoreTimes*n)()
    length=C.c_ulong()
    assert C.windll.ntdll.NtQuerySystemInformation(8,C.byref(data),C.sizeof(data),C.byref(length))==0
    return [(t.kernel+t.user,t.idle) for t in data]

def append(name, row):
    with (out/name).open("a", encoding="utf-8") as f:
        f.write(row+"\n")

def run(binary,args,seed,suite):
    args = [str(a) for a in args]
    exe=str(out/"bin"/(binary+".exe"))
    cmd = [exe,"--pin","2","--seed",str(seed),*args]
    if binary!="adversary_bench": cmd.append("--header")
    # Check both physical-core threads before launch. Windows remains shared.
    for attempt in range(1,9):
        pre=cores()
        time.sleep(0.6)
        post=cores()
        quiet=[]
        for i in (2,3):
            total,idle=[b-a for a,b in zip(pre[i],post[i])]
            quiet.append(round(100*(1-idle/max(total,1)),2))
        if max(quiet)<15:
            break
    start = clock()
    before = utilization()
    before_core=cores()
    proc = subprocess.Popen(cmd,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    # All benchmark binaries request CPU 2. Verify and enforce this independently.
    handle = C.c_void_p(int(proc._handle))
    assert k.SetProcessAffinityMask(handle,4)
    mask,sysmask=C.c_size_t(),C.c_size_t()
    assert k.GetProcessAffinityMask(handle,C.byref(mask),C.byref(sysmask)) and mask.value==4
    stdout,stderr=proc.communicate()
    elapsed = clock()-start
    after=utilization()
    idle,kernel,user=[y-x for x,y in zip(before,after)]
    times=[C.c_uint64() for _ in range(4)]
    assert k.GetProcessTimes(handle,*(C.byref(t) for t in times))
    audit={"utc":datetime.datetime.now(datetime.timezone.utc).isoformat(),"suite":suite,"binary":binary,"args":args,"seed":seed,"affinity":mask.value,"wall_s":round(elapsed,4),"cpu_s":(times[2].value+times[3].value)/1e7,"host_busy_pct":round(100*(1-idle/max(1,kernel+user)),2),"exit":proc.returncode}
    audit.update(preflight_attempts=attempt, preflight_cpu2_pct=quiet[0],preflight_cpu3_pct=quiet[1])
    after_core=cores()
    for i in (2,3):
        total,idle=[b-a for a,b in zip(before_core[i],after_core[i])]
        audit[f"cpu{i}_busy_pct"]=round(100*(1-idle/max(total,1)),2)
    append("runs.jsonl",json.dumps(audit))
    append("diagnostics.log",str(cmd)+"\n"+stderr)
    if proc.returncode: raise RuntimeError((cmd,proc.returncode,stderr))
    lines=stdout.strip().splitlines()
    if binary=="adversary_bench":
        lines.insert(0,Path("results/adversary_bench.csv").open().readline().strip())
    assert len(lines)==2,(cmd,lines)
    row=dict(zip(lines[0].split(","),lines[1].split(",")))
    assert row.get("check") in ["ok","full_ok","proper_ok"],row
    filename=suite+".csv"
    if not (out/filename).exists(): append(filename,"run_seed,build,"+lines[0])
    append(filename,f"{seed},{binary},"+lines[1])
    for prefix,source in [("CLASH","clash_bench"),("PROF","opt_prof")]:
        for line in stderr.splitlines():
            if line.startswith(prefix+","):
                f=prefix.lower()+("_repeat" if suite.endswith("_repeat") else "")+".csv"
                if not (out/f).exists(): append(f,"build,"+Path("results",source+".csv").open().readline().strip())
                append(f,binary+","+line)

def graphfile(g):
    return ((Path("results/fresh_cpu") if g in large else Path("../data"))/(g+"_adj.tsv")).as_posix()

def normal(g,seed):
    cfg=[(a,b,"random") for a,b in pairs+[("static",0),("naive",0),("bchn",4)]]+[("g1",0,"zero"),("bchn",2,"zero")]
    random.Random(seed+small.__len__()).shuffle(cfg)
    for a,b,init in cfg:
        run("bench",["--graph",graphfile(g),"--algo",a,"--beta",b,"--init",init,"--check",2],seed,"normal")
if __name__=="__main__":
    # Separate the timing campaign from build, download and correctness workloads.
    for g in small+large:
        for seed in (seeds if g in small else [1]):
            normal(g,seed)
    temporal=sorted(Path("../data/temporal").glob("*.txt"))
    for graph in temporal:
        for window in (30,365):
            for seed in seeds:
                cfg=classic.copy()
                random.Random(seed).shuffle(cfg)
                for a,b in cfg:
                    run("stream_bench",["--file",graph,"--window-days",window,"--algo",a,"--beta",b],seed,"temporal")
                if graph.stem in ["sx-superuser","wiki-talk-temporal"]:
                    run("stream_bench",["--file",graph,"--window-days",window,"--algo","naive","--naive-smaller-id"],seed,"temporal")
    for seed in seeds:
        for graph,toggles in [("hubs",250000),(graphfile(small[1]),250000),(graphfile(small[1]),1000000)]:
            for a,b in classic:
                run("adversary_bench",["--graph",graph,"--toggles",toggles,"--algo",a,"--beta",b],seed,"targeted")
    for g in small:
        for seed in seeds:
            for binary,cases in [("prof",pairs),("clash",pairs+[("naive",0)]),("load35",pairs),("shift",[(a,b) for a,b in pairs if a.endswith("fast")])]:
                for a,b in cases:
                    run(binary,["--graph",graphfile(g),"--algo",a,"--beta",b,"--check",2],seed,"instrumented" if binary in ["prof","clash"] else "ablation")
    for graph in temporal:
        for window in (30,365):
            for seed in seeds:
                for a,b in classic:
                    run("stream_clash",["--file",graph,"--window-days",window,"--algo",a,"--beta",b],seed,"temporal_instrumented")

