"""Builds gpu_colab.ipynb: a Colab notebook with the code inside it (no uploads needed).
Usage (from the dyncolor folder): python GPU_benchmarksuites/make_colab.py
"""
import json

def src(path):
    return open(path, encoding="utf-8").read()

cells = []
def md(t):
    cells.append({"cell_type": "markdown", "metadata": {}, "source": t})
def code(t):
    cells.append({"cell_type": "code", "metadata": {}, "execution_count": None, "outputs": [], "source": t})

md("""# GPU test: naive vs G1

**How to run:** Runtime → Change runtime type → pick **T4 GPU** → Save. Then Runtime → **Run all**.
It takes about 10-20 minutes. At the end, a file `gpu_bench.csv` downloads. Put it in `dyncolor/results/`.

What it does: builds the GPU versions of naive and G1, downloads the 3 graphs from the CPU report,
and times both on the GPU (batch sizes 100 to 100,000) and on the CPU (one update at a time).""")
code("!nvidia-smi\n!nvcc --version | tail -2")
for p in ["include/common.hpp", "include/baselines.hpp", "include/g1.hpp", "GPU_benchmarksuites/gpu_bench.cu", "GPU_benchmarksuites/gpu_table.py"]:
    code(f"%%writefile dyncolor/{p}\n" + src(p))
code("""%cd /content
!mkdir -p data dyncolor/include dyncolor/GPU_benchmarksuites dyncolor/results
for g in ["soc-Slashdot0902", "flickrEdges", "roadNet-CA"]:
    !test -f data/{g}_adj.tsv || wget -q https://graphchallenge.s3.amazonaws.com/snap/{g}/{g}_adj.tsv -O data/{g}_adj.tsv
!ls -la data""")
# the %%writefile cells must run after the folders exist, so move the folder cell first
cells.insert(2, cells.pop())
code("""%cd /content/dyncolor
!nvcc -O3 -std=c++17 -arch=native -Iinclude -o gpu_bench GPU_benchmarksuites/gpu_bench.cu
# quick self-test on a small random graph
!./gpu_bench --header --graph rmat:12:30000 --batches 10,1000 --updates 20000""")
code("""%cd /content/dyncolor
import subprocess
out = "results/gpu_bench.csv"
subprocess.run(f"./gpu_bench --header > {out}", shell=True, check=True)
for seed in [1, 2, 3]:
    for g in ["soc-Slashdot0902", "flickrEdges", "roadNet-CA"]:
        print("running", g, "seed", seed, flush=True)
        subprocess.run(f"./gpu_bench --graph ../data/{g}_adj.tsv --seed {seed} "
                       f"--batches 100,1000,10000,100000 >> {out}", shell=True, check=True)
print(open(out).read())""")
code("""%cd /content/dyncolor
!python GPU_benchmarksuites/gpu_table.py results/gpu_bench.csv
!nvidia-smi --query-gpu=name --format=csv,noheader > results/gpu_name.txt; lscpu | grep 'Model name' >> results/gpu_name.txt; cat results/gpu_name.txt
from google.colab import files
files.download("results/gpu_bench.csv")
files.download("results/gpu_name.txt")""")

nb = {"cells": cells, "metadata": {"accelerator": "GPU", "colab": {"provenance": [], "gpuType": "T4"},
      "kernelspec": {"name": "python3", "display_name": "Python 3"}}, "nbformat": 4, "nbformat_minor": 0}
for c in nb["cells"]:
    c["source"] = c["source"].splitlines(keepends=True)
json.dump(nb, open("GPU_benchmarksuites/gpu_colab.ipynb", "w", encoding="utf-8"), indent=1)
print("wrote gpu_colab.ipynb with", len(cells), "cells")
