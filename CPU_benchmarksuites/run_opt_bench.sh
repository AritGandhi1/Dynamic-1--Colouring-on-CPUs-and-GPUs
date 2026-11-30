#!/usr/bin/env bash
# Old vs optimized CPU code, same protocol as run_ops_bench.sh (Linux, one pinned core).
# Usage: bash CPU_benchmarksuites/run_opt_bench.sh [data_dir] [out.csv]
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
DATA=${1:-"$data_dir"}
OUT=${2:-"$results_dir/opt_bench.csv"}
GRAPHS=${GRAPHS:-"soc-Slashdot0902 flickrEdges roadNet-CA"}
SEEDS=${SEEDS:-"1 2 3"}
CORE=${CORE:-1}
BIN=${BIN:-"$bin_dir/bench_opt"}
mkdir -p "$(dirname "$OUT")"
"$BIN" --header > "$OUT"
for s in $SEEDS; do
  for g in $GRAPHS; do
    f="$DATA/${g}_adj.tsv"
    [ -f "$f" ] || { echo "missing $f" >&2; continue; }
    for a in "g1 0" "g1fast 0" "bchn 25" "bchnfast 25" "bchn 2" "bchnfast 2"; do
      set -- $a
      echo "$g seed $s $1 beta $2" >&2
      taskset -c $CORE "$BIN" --graph "$f" --algo $1 --beta $2 --seed $s --check 2 >> "$OUT" 2>/dev/null
    done
  done
done
echo "done: $OUT" >&2
