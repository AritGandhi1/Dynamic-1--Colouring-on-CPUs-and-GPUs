Dynamic graph colouring | Fresh CPU evidence

The primary deliverable is output/pdf/dyncolor-fresh-cpu-study.pdf.
This folder contains the raw observations for a new CPU-only campaign.
The earlier partial campaign lives in results/fresh_cpu and supplied only the
two large input graph files. No timing from that campaign was imported.

Normal and extra_large contain uninstrumented random-update trials. Temporal
and targeted cover the sliding-window and precomputed hub workloads. Ablation
contains alternative hash-table builds. Instrumented, large_clash, and the
temporal instrumented tables retain benchmark output from profiling or conflict
timing binaries. The prof, clash, and clash_repeat tables contain their detailed
counters. Fixed_seed_repeat and interference_repeat retain the sensitivity
checks separately from primary results.

Runs.jsonl records process order, exact arguments, verified affinity, preflight
utilization, sibling activity, wall time, and process CPU time. Host_samples.csv
contains periodic memory and logical-CPU utilization samples. These measurements
cover broader intervals than the algorithm update timer. They cannot guarantee
that a particular update was interruption-free on Windows.

The manifest identifies the exact graph inputs, source files, and executables
by SHA-256 and byte size. The larger input paths in runs.jsonl refer to the
independently downloaded files in results/fresh_cpu. Their public sources are:
https://graphchallenge.s3.amazonaws.com/snap/cit-Patents/cit-Patents_adj.tsv
https://graphchallenge.s3.amazonaws.com/synthetic/graph500-scale21-ef16/graph500-scale21-ef16_adj.tsv.gz

From the project root, build.ps1 records the Windows compilation recipe.
The original and optimized tests use the argument 3. The baseline sanitizer
suite uses a separate Ubuntu C++17 build with AddressSanitizer and
UndefinedBehaviorSanitizer and the argument 1. The three test logs show the
rebuild verification. campaign.py runs after these logs exist and requires a
clean output directory with no prior runs.jsonl. It calls the primary and
supplementary drivers, verifies coverage and counters, archives evidence, and
renders the report with ReportLab. Use the source archive to inspect the exact
scripts and input paths before reproducing the campaign on another machine.
