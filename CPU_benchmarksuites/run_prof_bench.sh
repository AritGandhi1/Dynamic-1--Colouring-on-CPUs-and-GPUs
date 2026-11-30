#!/usr/bin/env bash
# Time each part of G1 and BCHN updates (needs bench_prof.exe, built with -DDC_PROFILE).
# Usage: bash CPU_benchmarksuites/run_prof_bench.sh [out.csv]
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
OUT=${1:-"$results_dir/prof_bench.csv"}
SEEDS=${SEEDS:-"1 2 3"}
PIN=${PIN:-2}
echo "tag,graph,algo,beta,seed,ins_ns,del_ns,ins_lists_ns,ins_clash_ns,ins_refresh_ns,ins_mu_ns,ins_levels_ns,del_lists_ns,del_mu_ns,del_levels_ns,clash_table_remove_ns,clash_pick_ns,clash_table_add_ns,hash_per_ins,hash_per_del,swaps_per_upd,clashes" > "$OUT"
for g in soc-Slashdot0902 flickrEdges roadNet-CA; do
  for s in $SEEDS; do
    for a in "g1 0" "bchn 25" "bchn 2"; do
      set -- $a
      "$bin_dir/bench_prof.exe" --pin $PIN --graph "$data_dir/${g}_adj.tsv" --algo $1 --beta $2 --seed $s 2>&1 >/dev/null | grep '^PROF' >> "$OUT"
    done
  done
done
echo "done: $OUT" >&2
