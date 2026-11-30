#!/usr/bin/env bash
# Streams built to make naive's clash fixes expensive (report section 10).
# Usage: bash CPU_benchmarksuites/run_adversary_bench.sh [out.csv]
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
OUT=${1:-"$results_dir/adversary_bench.csv"}
SEEDS=${SEEDS:-"1 2 3"}
PIN=${PIN:-2}
T=${TOGGLES:-250000}
"$bin_dir/adversary_bench.exe" --header > "$OUT"
for s in $SEEDS; do
  for g in hubs "$data_dir/flickrEdges_adj.tsv"; do
    for a in "naive 0" "g1 0" "bchn 25" "bchn 2"; do
      set -- $a
      "$bin_dir/adversary_bench.exe" --pin $PIN --graph "$g" --hubs 50 --leaves 40000 --toggles $T --algo $1 --beta $2 --seed $s >> "$OUT"
    done
  done
done
echo "done: $OUT" >&2
