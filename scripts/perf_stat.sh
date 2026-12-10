#!/usr/bin/env bash
# runs each queue under `perf stat` and writes one CSV row per (queue, rep, event) with the count per operation.
#   QUEUES="mutex spin two_lock ms scq" THREADS=24 REPS=3 bash scripts/perf_stat.sh
set -euo pipefail

BIN=${BIN:-./build/bench}
QUEUES=${QUEUES:-"mutex spin two_lock ms scq"}
THREADS=${THREADS:-24}
REPS=${REPS:-3}
WINDOW=${WINDOW:-2}
EVENTS=${EVENTS:-cycles,instructions,cache-references,cache-misses}
NUMACTL=${NUMACTL:-}
OUT=${OUT:-results/$(date +%Y%m%d-%H%M)-F8-perf.csv}
HASH=$(git describe --always --dirty --abbrev=7)
TMP=$(mktemp -d)

mkdir -p "$(dirname "$OUT")"
[ -s "$OUT" ] || echo "timestamp,git_hash,host,queue,threads,rep,event,count,ops,per_op" > "$OUT"

for rep in $(seq 1 "$REPS"); do
  for q in $QUEUES; do
    echo "[perf] rep=$rep queue=$q threads=$THREADS"
    # No warm-up: perf counts the whole process, so keep the untimed part small.
    # shellcheck disable=SC2086
    perf stat -x, -e "$EVENTS" -o "$TMP/perf.txt" -- \
      $NUMACTL "$BIN" --queue "$q" --threads "$THREADS" --warmup 0 --window "$WINDOW" \
      --rep "$rep" --out "$TMP/run.csv" > /dev/null
    ops=$(tail -1 "$TMP/run.csv" | cut -d, -f19)   # the "ops" column
    # perf -x, lines: count,unit,event,... ; skip comments and unsupported events
    grep -v '^#' "$TMP/perf.txt" | grep -v '^$' | while IFS=, read -r count _unit event _rest; do
      case "$count" in ''|*[!0-9]*) echo "  skipped $event ($count)"; continue ;; esac
      per_op=$(awk -v c="$count" -v o="$ops" 'BEGIN { printf "%.4f", c / o }')
      echo "$(date -Iseconds),$HASH,$(hostname),$q,$THREADS,$rep,$event,$count,$ops,$per_op" >> "$OUT"
    done
  done
done
rm -rf "$TMP"
echo "done: $OUT"