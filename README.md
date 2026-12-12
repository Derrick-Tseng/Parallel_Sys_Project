# queues

Benchmarks comparing concurrent FIFO queues (lock-based vs. lock-free) in C++20.
Standard library and pthreads only. Builds on macOS (Apple clang) and Linux x86-64
(GCC or Clang). Measurements are meant to run on the Linux server; the Mac is for
development and the pilot run.

| Queue | Kind |
|---|---|
| `mutex` | one `std::mutex` around the whole queue |
| `spin` | one spinlock around the whole queue |
| `two_lock` | Michael-Scott two-lock queue (separate head and tail locks) |
| `ms` | Michael-Scott lock-free queue (CAS) |
| `scq` | SCQ ring from the authors' code in `third_party/scq` |
| `null` | does nothing; measures the harness ceiling |

## Layout

```
include/queues/   queue headers (header-only)
bench/            benchmark harness and the `bench` executable
src/, third_party/scq/   SCQ ring code (C11) and our glue
tests/            fifo, stress and node-pool tests
scripts/          setup, sweep, plotting (see below)
results/          CSV output, one file per figure
figures/          plots (PDF + PNG, named with the git hash)
notes/            lab-notebook.md
```

## Build and test

```
make          # release build in build/        (-O2; -march=native on Linux x86-64)
make stats    # release + QUEUE_STATS in build-stats/   (CAS/FAA counters)
make tsan     # build in build-tsan/ for the ThreadSanitizer test run
make test     # builds release and tsan, then runs ctest in both
make clean    # removes build*/
```

Each target reconfigures first, so the `GIT_HASH` stored in every CSV row tracks
`HEAD` (`-dirty` means uncommitted changes, `unknown` outside a git checkout).

## Running the experiments on the server

Run every command from the repository root.

**1. One-time setup** on a fresh Ubuntu 24.04 machine:

```
sudo apt-get update
sudo apt-get install -y build-essential cmake git numactl tmux \
  linux-tools-common "linux-tools-$(uname -r)"

# let perf read all counters as a normal user (resets on reboot)
sudo sysctl -w kernel.perf_event_paranoid=-1
# fixed clock policy, if the machine allows it (best effort)
sudo cpupower frequency-set -g performance

make && make stats && make test
```

**2. Check the machine** before any measurement:

```
mkdir -p results
{
  echo "# server profile, $(date -Iseconds), commit $(git describe --always --dirty --abbrev=7)"
  echo; echo "## lscpu";                   lscpu
  echo; echo "## numactl --hardware";      numactl --hardware
  echo; echo "## kernel and governor";     uname -r
  cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
  echo; echo "## perf_event_paranoid";     cat /proc/sys/kernel/perf_event_paranoid
  echo; echo "## bench --topology";        ./build/bench --topology
} > results/server-profile.txt 2>&1

# pinning check: every worker must land on the CPU it asked for
./build/bench --queue mutex --threads 24 --warmup 0.1 --window 0.3 --out /tmp/pincheck.csv 2>&1 | grep '^pinning'
tail -1 /tmp/pincheck.csv | grep -q ',true$' && echo "pinning ok"
```

If the `pinning` line says `FAILED`, or `pinning ok` is not printed, fix that before
measuring. The profile in `results/server-profile.txt` records the machine for the report.

**3. Run the experiments** (use `tmux`; the full run is long):

```
bash scripts/run_experiments.sh pilot      # every figure once, short: checks the pipeline
bash scripts/run_experiments.sh all        # F1 F2 F3 F4 F5 F7 F8 F9
bash scripts/run_experiments.sh F2 F5      # or pick figures
```

Output goes to `results/<DAY>-<figure>.csv` (`DAY` defaults to today, `YYYYMMDD`).
Settings can be overridden from the environment:

| Variable | Default | Meaning |
|---|---|---|
| `DAY` | today | date prefix of the result files |
| `RESULTS` | `results` | output directory |
| `REPS` | 5 | repetitions per configuration |
| `WINDOW` / `WARMUP` | 2 / 0.5 | measured and warmup seconds |
| `NUMA` | `numactl --interleave=all` | wrapper command; set `NUMA=` to disable |

| Figure | Experiment |
|---|---|
| F1 | CAS vs FAA on one shared counter |
| F2 | throughput vs threads, all queues |
| F3 | contention dial: local work between operations, 24 threads |
| F4 | failed CAS per operation (stats build) |
| F5 | producer/consumer splits, 24 threads |
| F7 | one thread stalls for 0.2 s (interval mode) |
| F8 | hardware counters per operation (`perf stat`) |
| F9 | oversubscription: 24 to 96 threads |

**4. Make the figures:**

```
DAY=20261211 bash scripts/make_figures.sh
```

Reads `results/<DAY>-*.csv` and writes `figures/<name>-<git hash>.{pdf,png}`.
Needs `python3` with `pandas` and `matplotlib`. Figures whose CSV is missing are
skipped. Use `DAY=20261211-pilot` for the pilot results.

## Running a single benchmark

```
./build/bench --queue ms --threads 8 --workload pairs --out /tmp/x.csv
./build/bench --help
```

`scripts/sweep.sh` runs queue × thread-count grids in shuffled order (repetitions are
the outer loop, so machine drift spreads across all configurations). It is configured
by environment variables; see the header of the script.