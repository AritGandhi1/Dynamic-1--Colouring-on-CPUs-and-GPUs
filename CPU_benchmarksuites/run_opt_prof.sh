#!/usr/bin/env bash
# Part-by-part timers (build with -DDC_PROFILE) for old and optimized code.
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
OUT=${1:-"$results_dir/opt_prof.csv"}
SEEDS=${SEEDS:-"1 2 3"}
CORE=${CORE:-1}
BIN=${BIN:-"$bin_dir/bench_opt_prof"}
echo "tag,graph,algo,beta,seed,ins_ns,del_ns,ins_lists_ns,ins_clash_ns,ins_refresh_ns,ins_mu_ns,ins_levels_ns,del_lists_ns,del_mu_ns,del_levels_ns,clash_table_remove_ns,clash_pick_ns,clash_table_add_ns,hash_per_ins,hash_per_del,swaps_per_upd,clashes" > "$OUT"
for s in $SEEDS; do
  for g in soc-Slashdot0902 flickrEdges roadNet-CA; do
    for a in "g1 0" "g1fast 0" "bchn 25" "bchnfast 25" "bchn 2" "bchnfast 2"; do
      set -- $a
      taskset -c $CORE "$BIN" --graph "$data_dir/${g}_adj.tsv" --algo $1 --beta $2 --seed $s --check 0 2>&1 >/dev/null | grep '^PROF' >> "$OUT"
    done
  done
done
echo "done: $OUT" >&2
