#!/usr/bin/env bash
# Time ONLY the clash-fixing step (naive / G1 / BCHN), on one pinned CPU.
# Needs bench_clash.exe and stream_clash.exe (built with -DDC_CLASH_TIMER).
# Usage: bash CPU_benchmarksuites/run_clash_bench.sh [out.csv]
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
OUT=${1:-"$results_dir/clash_bench.csv"}
SEEDS=${SEEDS:-"1 2 3"}
PIN=${PIN:-2}
echo "tag,graph,algo,beta,seed,phase,clashes,avg_ns,median_ns,p99_ns,max_ns,total_ms" > "$OUT"
for g in soc-Slashdot0902 flickrEdges roadNet-CA; do
  for s in $SEEDS; do
    for a in "naive 0" "g1 0" "bchn 25" "bchn 2"; do
      set -- $a
      "$bin_dir/bench_clash.exe" --pin $PIN --graph "$data_dir/${g}_adj.tsv" --algo $1 --beta $2 --seed $s 2>&1 >/dev/null | grep '^CLASH' >> "$OUT"
    done
  done
done
for f in email-Eu-core-temporal sx-mathoverflow sx-askubuntu sx-superuser wiki-talk-temporal; do
  for w in 30 365; do
    for s in $SEEDS; do
      for a in "naive 0" "g1 0" "bchn 25" "bchn 2"; do
        set -- $a
        "$bin_dir/stream_clash.exe" --pin $PIN --file "$data_dir/temporal/$f.txt" --algo $1 --beta $2 --window-days $w --seed $s 2>&1 >/dev/null | grep '^CLASH' >> "$OUT"
      done
    done
  done
done
echo "done: $OUT" >&2
