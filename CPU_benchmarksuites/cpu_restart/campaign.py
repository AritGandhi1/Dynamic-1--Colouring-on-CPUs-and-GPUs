from pathlib import Path
import subprocess, sys, time, os, json
from datetime import datetime
root = Path("results/cpu_restart")
drivers = Path(__file__).resolve().parent
start = time.time()
for name, check in [("tests", "152"), ("tests_fast","202"), ("tests_asan","62")]:
    while True:
        path = root/(name+".log")
        if path.exists() and check+" passed, 0 failed" in path.read_text(errors="replace").replace(" checks ", " "):
            break
        if time.time()-start>600:
            raise RuntimeError(f"Correctness log incomplete: {path}")
        time.sleep(2)
assert not (root/"runs.jsonl").exists()
monitor=subprocess.Popen([sys.executable,str(drivers/"monitor.py")])
try:
    for script in ["run.py","supplement.py","verify.py","package.py","report.py"]:
        (root/"current_phase.txt").write_text(script)
        subprocess.run([sys.executable,str(drivers/script)],check=True)
        if script=="supplement.py":
            (root/"sampling_finished").touch()
            monitor.wait()
    (root/"current_phase.txt").write_text("complete")
finally:
    (root/"sampling_finished").touch()
    monitor.wait()

