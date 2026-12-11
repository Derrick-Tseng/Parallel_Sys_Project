#!/usr/bin/env bash
# DAY=20261118 bash scripts/make_figures.sh
set -euo pipefail
DAY=${DAY:?set DAY to the date prefix of the results files, e.g. DAY=20261118}
R=${RESULTS:-results}/$DAY

P() {
  if [ -f "$2" ]; then python3 scripts/plot.py "$@"; else echo "skip: $2 not found"; fi
}

P scaling "$R-F1.csv" --title "CAS vs FAA on one shared counter" --socket-boundary 12 --name F1-counter
P scaling "$R-F2.csv" --title "Throughput vs threads (pairs, no local work)" --socket-boundary 12 --name F2-scaling
P scaling "$R-F2.csv" --queues "mutex spin two_lock ms scq" --socket-boundary 12 --name F2-scaling-no-null
P scaling "$R-F3.csv" --x local_work_ns --title "Contention: local work between operations (24 threads)" --name F3-localwork
P scaling "$R-F4.csv" --metric cas_failures/ops --ylabel "failed CAS per operation" --socket-boundary 12 --name F4-cas-failures
P scaling "$R-F5.csv" --x producers --metric ok_mops_per_s --ylabel "successful Mops/s" --title "Producers vs consumers (24 threads)" --name F5-prodcons
P interval "$R-F7-interval.csv" --where rep=1 --title "One thread stalls for 0.2 s (24 threads)" --name F7-stall
for ev in cache-misses cycles; do
  P bars "$R-F8-perf.csv" --where event=$ev --metric per_op --ylabel "$ev per operation" --name F8-$ev
done
P scaling "$R-F9.csv" --title "Oversubscription: more threads than hardware threads" --name F9-oversub
echo "figures done: figures/"