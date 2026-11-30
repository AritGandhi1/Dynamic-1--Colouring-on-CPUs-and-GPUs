#!/usr/bin/env bash
# Real timestamped streams: naive / G1 / BCHN, edges expire after a window.
# Usage: bash CPU_benchmarksuites/run_stream_bench.sh [data_dir] [out.csv]
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
DATA=${1:-"$data_dir/temporal"}
OUT=${2:-"$results_dir/stream_bench.csv"}
FILES=${FILES:-"email-Eu-core-temporal sx-mathoverflow sx-askubuntu sx-superuser wiki-talk-temporal"}
WINDOWS=${WINDOWS:-"30 365"}
SEEDS=${SEEDS:-"1 2 3"}
PIN=${PIN:-2}
"$bin_dir/stream_bench.exe" --header > "$OUT"
for f in $FILES; do
  for w in $WINDOWS; do
    for s in $SEEDS; do
      for a in naive g1; do
        "$bin_dir/stream_bench.exe" --pin $PIN --file "$DATA/$f.txt" --algo $a --window-days $w --seed $s >> "$OUT"
      done
      for b in 25 2; do
        "$bin_dir/stream_bench.exe" --pin $PIN --file "$DATA/$f.txt" --algo bchn --beta $b --window-days $w --seed $s >> "$OUT"
      done
    done
  done
done
echo "done: $OUT" >&2
