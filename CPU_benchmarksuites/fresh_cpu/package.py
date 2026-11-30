"""Record provenance after timing and archive outputs without duplicating the graphs."""
from pathlib import Path
import csv
import hashlib
import zipfile

root=Path("results/fresh_cpu")
archive=Path("output/pdf/fresh-cpu-evidence.zip")
all_files=[*sorted(Path("include").glob("*.hpp")),*sorted(Path("src").glob("*.cpp")), *sorted(Path("CPU_benchmarksuites/tests").glob("*.cpp")),Path("GPU_benchmarksuites/gpu_bench.cu"),
           *sorted(Path("../data").glob("*_adj.tsv")),*sorted(Path("../data/temporal").glob("*.txt")),
           *sorted(root.glob("*.tsv")),*sorted(root.glob("*.tsv.gz")),*sorted((root/"bin").iterdir())]
with (root/"manifest.csv").open("w",newline="") as out:
    writer=csv.writer(out);writer.writerow(["file","bytes","sha256"])
    for path in all_files:
        with path.open("rb") as f: digest=hashlib.file_digest(f,"sha256").hexdigest()
        writer.writerow([path.as_posix(),path.stat().st_size,digest])
with zipfile.ZipFile(archive,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=8) as z:
    for path in sorted(Path("CPU_benchmarksuites", root.name).iterdir()):
        if path.suffix in [".py", ".ps1"]:
            z.write(path, path.as_posix())
    for path in sorted(root.iterdir()):
        if path.suffix in [".csv",".jsonl",".log",".py",".ps1",".txt"]:
            z.write(path,path.as_posix())
    for path in [*sorted(Path("include").glob("*.hpp")),*sorted(Path("src").glob("*.cpp")), *sorted(Path("CPU_benchmarksuites/tests").glob("*.cpp")),Path("GPU_benchmarksuites/gpu_bench.cu")]:
        z.write(path,path.as_posix())
    for name in ("bench.csv","adversary_bench.csv","clash_bench.csv","opt_prof.csv"):
        z.write(Path("results")/name,"results/"+name)
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None
