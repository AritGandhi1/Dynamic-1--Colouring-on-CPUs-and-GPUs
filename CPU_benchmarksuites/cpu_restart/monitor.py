"""Sample all logical processors and available memory on CPU 11 every ten seconds."""
import csv
import ctypes as c
import datetime
import os
from pathlib import Path
import time

k=c.windll.kernel32
n=os.cpu_count()
assert k.SetProcessAffinityMask(c.c_void_p(-1), 1 << (n-1))
class Counters(c.Structure):
    _fields_=[(f,c.c_int64) for f in ["idle","kernel","user","dpc","interrupt"]]+[("count",c.c_uint32)]
def sample():
    data=(Counters*n)()
    written=c.c_uint32()
    status=c.windll.ntdll.NtQuerySystemInformation(8,c.byref(data),c.sizeof(data),c.byref(written))
    assert status==0 and written.value==c.sizeof(data)
    return [(d.idle,d.kernel+d.user) for d in data]
out=Path("results/cpu_restart")
before=sample()
with (out/"host_samples.csv").open("w",newline="") as f:
    writer=csv.writer(f)
    writer.writerow(["utc","available_MiB"]+[f"cpu{i}_busy_pct" for i in range(n)])
    while not (out/"sampling_finished").exists():
        time.sleep(10)
        after=sample()
        rates=[round(100*(1-(b[0]-a[0])/max(1,b[1]-a[1])),2) for a,b in zip(before,after)]
        mem=(c.c_uint64*8)()
        c.cast(mem,c.POINTER(c.c_uint32))[0]=64
        assert k.GlobalMemoryStatusEx(c.byref(mem))
        writer.writerow([datetime.datetime.now(datetime.timezone.utc).isoformat(),mem[2]//1048576,*rates])
        f.flush()
        before=after

