#!/usr/bin/env bash
# Per-operation benchmark: insert / delete / build times, on one pinned CPU.
# Usage: bash CPU_benchmarksuites/run_ops_bench.sh [data_dir] [out.csv]
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
DATA=${1:-"$data_dir"}
OUT=${2:-"$results_dir/ops_bench.csv"}
GRAPHS=${GRAPHS:-"soc-Slashdot0902 flickrEdges roadNet-CA"}
SEEDS=${SEEDS:-"1 2 3"}
PIN=${PIN:-2}
mkdir -p "$(dirname "$OUT")"
"$bin_dir/bench.exe" --header > "$OUT"
for g in $GRAPHS; do
  f="$DATA/${g}_adj.tsv"
  [ -f "$f" ] || { echo "missing $f" >&2; continue; }
  for s in $SEEDS; do
    "$bin_dir/bench.exe" --pin $PIN --graph "$f" --algo static --seed $s >> "$OUT"
    "$bin_dir/bench.exe" --pin $PIN --graph "$f" --algo naive  --seed $s --check 2 >> "$OUT"
    "$bin_dir/bench.exe" --pin $PIN --graph "$f" --algo g1     --seed $s --check 2 >> "$OUT"
    for b in 2 25; do
      "$bin_dir/bench.exe" --pin $PIN --graph "$f" --algo bchn --beta $b --seed $s --check 2 >> "$OUT"
    done
  done
done
echo "done: $OUT" >&2
