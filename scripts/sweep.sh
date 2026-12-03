#!/usr/bin/env bash
# Run a sweep: every queue x thread count, REPS times, in shuffled order.
# Repetitions are the outer loop, so slow drift on the machine spreads across
# all configs instead of landing on one queue. Override anything from the
# environment, e.g.:
#   THREADS="1 2" QUEUES="null mutex" REPS=1 OUT=/tmp/dry.csv bash scripts/sweep.sh
set -euo pipefail

BIN=${BIN:-./build/bench}
WORKLOAD=${WORKLOAD:-pairs}
MODE=${MODE:-throughput}
THREADS=${THREADS:-"1 2 4 8 12 13 16 20 24"}   # m5zn.metal: 12 cores/socket, keep 12 and 13
QUEUES=${QUEUES:-"mutex spin"}
LOCAL_WORK_NS=${LOCAL_WORK_NS:-0}
REPS=${REPS:-5}
WARMUP=${WARMUP:-0.5}
WINDOW=${WINDOW:-2}
NUMACTL=${NUMACTL:-}                  # on the server: NUMACTL="numactl --interleave=all"
NUMA_LABEL=${NUMA_LABEL:-none}        # recorded in the CSV, e.g. interleave
EXTRA=${EXTRA:-}                      # any other bench flags, e.g. "--prefill 10000"
OUT=${OUT:-results/$(date +%Y%m%d-%H%M)-$WORKLOAD.csv}

if command -v shuf >/dev/null; then SHUF=shuf; else SHUF="sort -R"; fi   # macOS has no shuf

configs=()
for q in $QUEUES; do for t in $THREADS; do configs+=("$q:$t"); done; done
total=$(( ${#configs[@]} * REPS ))
echo "sweep: ${#configs[@]} configs x $REPS reps = $total runs -> $OUT"

n=0
for rep in $(seq 1 "$REPS"); do
  for cfg in $(printf '%s\n' "${configs[@]}" | $SHUF); do
    q=${cfg%%:*}; t=${cfg##*:}
    n=$((n + 1))
    echo "[$n/$total] rep=$rep queue=$q threads=$t"
    # shellcheck disable=SC2086
    $NUMACTL "$BIN" --queue "$q" --workload "$WORKLOAD" --mode "$MODE" --threads "$t" \
      --local-work-ns "$LOCAL_WORK_NS" --warmup "$WARMUP" --window "$WINDOW" --rep "$rep" \
      --numa-policy "$NUMA_LABEL" --out "$OUT" $EXTRA
  done
done
echo "done: $OUT"6