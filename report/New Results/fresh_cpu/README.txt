Fresh dynamic-colouring CPU campaign

Start with output/pdf/fresh-cpu-replication.pdf. The fresh raw CSVs reside in
results/fresh_cpu. The four CSVs one directory higher are historical source
files retained for their original column headers and graph dimensions.

normal.csv contains the uninstrumented random-update study. extra_large.csv
extends the six main comparison methods to seeds 2 and 3 on the two largest
graphs. fixed_seed_repeat.csv contains independent same-seed repeat timings.
temporal.csv contains both endpoint policies where tested. targeted.csv is the
precomputed-toggle experiment. ablation.csv contains the lower-load-factor and
backward-shift builds. instrumented*.csv, temporal_instrumented*.csv and
large_clash.csv contain process output from timer-enabled builds. prof.csv,
clash.csv and clash_repeat.csv contain their detailed instrument counters.
gpu_cpu.csv comes from the sequential CPU branch of the CPU/GPU harness.

runs.jsonl records process order, UTC completion time, wall seconds, CPU seconds,
system-wide CPU utilization and independently verified affinity. The sequential
CPU/GPU comparator is recorded separately in gpu_cpu.csv. host_samples.csv
samples available physical memory and logical CPU busy fractions every 10 seconds,
starting partway through the small-graph trials. diagnostics.log contains command
arguments and benchmark stderr for logged trials. Tests emit their own log files.
manifest.csv identifies the source, data and binary files by SHA-256 and byte size.

Build and input reproduction

Use an empty results/fresh_cpu output area for new measurements. The Python
drivers append rows as each trial finishes. Keep the results from this delivery
in their original separate archive. In a clean project tree run build.ps1 from
the project root or inspect its compiler arguments. Windows GCC 16.2.0 built
all performance binaries with -O2 -march=native -std=c++17. The tests programs
each take the argument 3. Ubuntu WSL provided the sanitizer build:

g++ -std=c++17 -O1 -g -Iinclude -fsanitize=address,undefined src/tests.cpp -o results/fresh_cpu/bin/tests_asan_linux
results/fresh_cpu/bin/tests_asan_linux 1

The normal small graphs are ../data/{soc-Slashdot0902,flickrEdges,roadNet-CA}_adj.tsv.
Temporal inputs are ../data/temporal/*.txt. The two large adjacency inputs are
results/fresh_cpu/cit-Patents_adj.tsv and results/fresh_cpu/graph500-scale21-ef16_adj.tsv.
The original public download addresses are:
https://graphchallenge.s3.amazonaws.com/snap/cit-Patents/cit-Patents_adj.tsv
https://graphchallenge.s3.amazonaws.com/synthetic/graph500-scale21-ef16/graph500-scale21-ef16_adj.tsv.gz

Run run.py, then supplement.py, sequentially from the project root using native
Windows CPython. Each measured benchmark is a separate process. The monitor
uses CPU 11 on this 12-logical-processor machine. The benchmarks use CPU 2.
Run the monitor during the campaign; creating results/fresh_cpu/sampling_finished
lets it exit at its next sample. report.py uses ReportLab to render the PDF.
package.py computes file hashes and assembles the audit archive after timing.
The archive includes source for all CPU experiments; large graph files and
compiled executables are identified by the manifest and excluded from the archive.
