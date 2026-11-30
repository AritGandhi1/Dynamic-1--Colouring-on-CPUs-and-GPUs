#!/usr/bin/env bash
# Runs every algorithm on every graph, one process per run.
# Usage: bash CPU_benchmarksuites/run_bench.sh [data_dir] [out.csv]
# Env: GRAPHS (names), SEEDS (default "1 2 3"), BIG_SEEDS for the two largest
#      graphs (default "1"), APPEND=1 to append to an existing csv.
set -u
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh" || exit 1
DATA=${1:-/home/claude/data}
OUT=${2:-"$results_dir/bench.csv"}
GRAPHS=${GRAPHS:-"roadNet-CA soc-Slashdot0902 flickrEdges cit-Patents graph500-scale21-ef16"}
SEEDS=${SEEDS:-"1 2 3"}
BIG_SEEDS=${BIG_SEEDS:-"1"}
mkdir -p "$(dirname "$OUT")"
[ "${APPEND:-0}" = 1 ] || "$bin_dir/bench" --header > "$OUT"
for g in $GRAPHS; do
  f="$DATA/${g}_adj.tsv"
  [ -f "$f" ] || { echo "missing $f" >&2; continue; }
  case $g in cit-Patents|graph500*) seeds=$BIG_SEEDS ;; *) seeds=$SEEDS ;; esac
  for s in $seeds; do
    "$bin_dir/bench" --graph "$f" --algo static --seed $s >> "$OUT"
    "$bin_dir/bench" --graph "$f" --algo naive  --seed $s --check 2 >> "$OUT"
    "$bin_dir/bench" --graph "$f" --algo g1     --seed $s --check 2 >> "$OUT"
    for b in 2 4 25; do
      "$bin_dir/bench" --graph "$f" --algo bchn --beta $b --seed $s --check 2 >> "$OUT"
    done
    # stress: every vertex starts with colour 0, so early insertions conflict
    "$bin_dir/bench" --graph "$f" --algo g1 --init zero --seed $s --check 2 >> "$OUT"
    "$bin_dir/bench" --graph "$f" --algo bchn --beta 2 --init zero --seed $s --check 2 >> "$OUT"
  done
done
echo "done: $OUT" >&2
