#!/usr/bin/env bash
# Which part of the speed-up comes from what (needs bench_load35 and bench_shift, see report).
#   bench_opt    : default tables (FlatMap starts 60% full, FastMap 45%)
#   bench_load35 : both tables start 35% full (more memory)
#   bench_shift  : FastMap without tombstones (backward-shift erase, still one probe)
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
OUT=${1:-"$results_dir/opt_ablation.csv"}
SEEDS=${SEEDS:-"1 2 3"}
CORE=${CORE:-1}
echo "variant,$("$bin_dir/bench_opt" --header)" > "$OUT"
for s in $SEEDS; do
  for g in soc-Slashdot0902 flickrEdges roadNet-CA; do
    for v in load35 shift; do
      for a in "g1 0" "g1fast 0" "bchn 2" "bchnfast 2" "bchn 25" "bchnfast 25"; do
        set -- $a
        [ $v = shift ] && [ $1 != g1fast ] && [ $1 != bchnfast ] && continue
        r=$(taskset -c $CORE "$bin_dir/bench_$v" --graph "$data_dir/${g}_adj.tsv" --algo $1 --beta $2 --seed $s --check 1 2>/dev/null)
        echo "$v,$r" >> "$OUT"
      done
    done
  done
done
echo "done: $OUT" >&2
