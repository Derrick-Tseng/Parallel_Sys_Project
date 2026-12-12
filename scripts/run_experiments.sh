#!/usr/bin/env bash

set -euo pipefail

DAY=${DAY:-$(date +%Y%m%d)}
RESULTS=${RESULTS:-results}
REPS=${REPS:-5}
WINDOW=${WINDOW:-2}
WARMUP=${WARMUP:-0.5}
NUMA=${NUMA-"numactl --interleave=all"}
QUEUES_ALL="mutex spin two_lock ms scq"
SWEEP_THREADS="1 2 4 8 12 13 16 20 24"

sweep(){
  local fig=$1; shift
  env REPS="$REPS" WINDOW="$WINDOW" WARMUP="$WARMUP" NUMACTL="$NUMA" NUMA_LABEL="${NUMA:+interleave}" \
    OUT="$RESULTS/$DAY-$fig.csv" "$@" bash scripts/sweep.sh
}

F1(){   # CAS vs FAA on one shared counter
  sweep F1 WORKLOAD=counter-cas QUEUES=counter THREADS="$SWEEP_THREADS"
  sweep F1 WORKLOAD=counter-faa QUEUES=counter THREADS="$SWEEP_THREADS"
}

F2(){   # throughput vs threads, all queues
  sweep F2 QUEUES="null $QUEUES_ALL" THREADS="$SWEEP_THREADS"
}

F3(){   # contention dial: local work at 24 threads
  for lw in 0 100 250 500 1000 2000 4000 8000 16000; do
    sweep F3 QUEUES="$QUEUES_ALL" THREADS=24 LOCAL_WORK_NS=$lw
  done
}

F4(){   # CAS failures per operation (stats build)
  sweep F4 BIN=./build-stats/bench QUEUES="spin two_lock ms" THREADS="$SWEEP_THREADS"
}

F5(){   # producer/consumer splits at 24 threads
  for p in 1 4 8 12 16 20 23; do
    sweep F5 WORKLOAD=prodcons QUEUES="$QUEUES_ALL" THREADS=24 EXTRA="--producers $p"
  done
}

F7(){   # stalled thread: worker 1 sleeps 0.2 s, 1 s into the window
  sweep F7 MODE=interval QUEUES="$QUEUES_ALL" THREADS=24 WINDOW=2 \
    EXTRA="--stall-thread 1 --stall-at 1.0 --stall-for 0.2 --interval-ms 10"
}

F8(){   # hardware counters per operation
  NUMACTL="$NUMA" QUEUES="$QUEUES_ALL" THREADS=24 REPS=$(( REPS < 3 ? REPS : 3 )) \
    OUT="$RESULTS/$DAY-F8-perf.csv" bash scripts/perf_stat.sh
}

F9(){   # more threads than the 48 hardware threads (oversubscription)
  sweep F9 QUEUES="$QUEUES_ALL" THREADS="24 48 64 96"
}

pilot(){   # every figure once, short: checks the whole pipeline before the long run
  REPS=1 WINDOW=0.5 WARMUP=0.2 DAY="$DAY-pilot"
  for f in F1 F2 F3 F4 F5 F7 F8 F9; do "$f"; done
}

[ $# -gt 0 ] || { sed -n 2,6p "$0"; exit 1; }
for arg in "$@"; do
  case "$arg" in
    all) for f in F1 F2 F3 F4 F5 F7 F8 F9; do "$f"; done ;;
    pilot|F1|F2|F3|F4|F5|F7|F8|F9) "$arg" ;;
    *) echo "unknown experiment: $arg"; exit 1 ;;
  esac
done
echo "all done; $RESULTS/$DAY-*.csv"