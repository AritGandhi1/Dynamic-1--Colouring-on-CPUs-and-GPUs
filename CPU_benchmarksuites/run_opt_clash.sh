#!/usr/bin/env bash
# Cost of one clash fix (build with -DDC_CLASH_TIMER) for old and optimized code.
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
OUT=${1:-"$results_dir/opt_clash.csv"}
SEEDS=${SEEDS:-"1 2 3"}
CORE=${CORE:-1}
BIN=${BIN:-"$bin_dir/bench_opt_clash"}
echo "tag,graph,algo,beta,seed,phase,clashes,avg_ns,median_ns,p99_ns,max_ns,total_ms" > "$OUT"
for s in $SEEDS; do
  for g in soc-Slashdot0902 flickrEdges roadNet-CA; do
    for a in "g1 0" "g1fast 0" "bchn 25" "bchnfast 25" "bchn 2" "bchnfast 2"; do
      set -- $a
      taskset -c $CORE "$BIN" --graph "$data_dir/${g}_adj.tsv" --algo $1 --beta $2 --seed $s --check 0 2>&1 >/dev/null | grep '^CLASH' | grep updates >> "$OUT"
    done
  done
done
echo "done: $OUT" >&2
