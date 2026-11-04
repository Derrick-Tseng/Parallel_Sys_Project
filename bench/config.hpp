#pragma once
// Command-line options for ./build/bench.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

struct Config {
  std::string queue = "mutex";
  std::string workload = "pairs";     // pairs | prodcons | counter-faa | counter-cas
  std::string mode = "throughput";    // throughput | interval
  int threads = 4;
  int producers = 0;                  // prodcons only; 0 = half the threads
  double local_work_ns = 0;
  uint64_t prefill = 1000;
  std::size_t capacity = 1 << 20;
  double warmup_s = 0.5;
  double window_s = 2.0;
  int rep = 1;                        // repetition number, recorded in the CSV
  int interval_ms = 10;               // interval mode
  int stall_thread = -1;              // -1 = no stall
  double stall_at_s = 1.0;            // seconds into the measured window
  double stall_for_s = 0.2;
  std::string numa_policy = "none";   // a label only; the policy itself is set by numactl
  std::string out = "results/out.csv";
  bool show_topology = false;
  bool help = false;
};

inline void print_usage(std::FILE* f) {
  std::fprintf(f,
      "usage: bench [options]\n"
      "  --queue NAME            null | mutex | ... (see include/queues/all_queues.hpp)\n"
      "  --workload W            pairs | prodcons | counter-faa | counter-cas   [pairs]\n"
      "  --mode M                throughput | interval                         [throughput]\n"
      "  --threads N             worker threads                                 [4]\n"
      "  --producers P           prodcons: producer threads (rest consume)      [threads/2]\n"
      "  --local-work-ns NS      busy work after every queue operation          [0]\n"
      "  --prefill K             items put in the queue before starting         [1000]\n"
      "  --capacity K            queue capacity                                 [1048576]\n"
      "  --warmup S              seconds before measuring                       [0.5]\n"
      "  --window S              measured seconds                               [2]\n"
      "  --rep R                 repetition number written to the CSV           [1]\n"
      "  --interval-ms MS        interval mode: sampling period                 [10]\n"
      "  --stall-thread T        interval mode: worker that stalls once         [-1 = none]\n"
      "  --stall-at S            seconds into the window when it stalls         [1.0]\n"
      "  --stall-for S           how long it stalls                             [0.2]\n"
      "  --numa-policy LABEL     recorded in the CSV (e.g. interleave)          [none]\n"
      "  --out PATH              CSV file; interval mode adds -interval\n"
      "  --topology              print detected CPU topology and exit\n"
      "  --help                  this message\n");
}

// Returns false and sets `error` on bad input.
inline bool parse_args(int argc, char** argv, Config& c, std::string& error) {
  for (int i = 1; i < argc; ++i) {
    const std::string key = argv[i];
    if (key == "--help" || key == "-h") { c.help = true; continue; }
    if (key == "--topology") { c.show_topology = true; continue; }
    if (i + 1 >= argc) { error = "missing value for " + key; return false; }
    const std::string val = argv[++i];
    try {
      if (key == "--queue") c.queue = val;
      else if (key == "--workload") c.workload = val;
      else if (key == "--mode") c.mode = val;
      else if (key == "--threads") c.threads = std::stoi(val);
      else if (key == "--producers") c.producers = std::stoi(val);
      else if (key == "--local-work-ns") c.local_work_ns = std::stod(val);
      else if (key == "--prefill") c.prefill = std::stoull(val);
      else if (key == "--capacity") c.capacity = std::stoull(val);
      else if (key == "--warmup") c.warmup_s = std::stod(val);
      else if (key == "--window") c.window_s = std::stod(val);
      else if (key == "--rep") c.rep = std::stoi(val);
      else if (key == "--interval-ms") c.interval_ms = std::stoi(val);
      else if (key == "--stall-thread") c.stall_thread = std::stoi(val);
      else if (key == "--stall-at") c.stall_at_s = std::stod(val);
      else if (key == "--stall-for") c.stall_for_s = std::stod(val);
      else if (key == "--numa-policy") c.numa_policy = val;
      else if (key == "--out") c.out = val;
      else { error = "unknown option " + key; return false; }
    } catch (const std::exception&) {
      error = "bad value for " + key + ": " + val;
      return false;
    }
  }
  const bool queue_workload = c.workload == "pairs" || c.workload == "prodcons";
  const bool counter_workload = c.workload == "counter-faa" || c.workload == "counter-cas";
  if (!queue_workload && !counter_workload) { error = "unknown workload " + c.workload; return false; }
  if (c.mode != "throughput" && c.mode != "interval") { error = "unknown mode " + c.mode; return false; }
  if (c.threads < 1) { error = "--threads must be at least 1"; return false; }
  if (c.workload == "prodcons" && c.threads < 2) { error = "prodcons needs at least 2 threads"; return false; }
  if (c.producers < 0 || (c.workload == "prodcons" && c.producers >= c.threads)) { error = "--producers must leave at least one consumer"; return false; }
  if (c.window_s <= 0 || c.warmup_s < 0 || c.local_work_ns < 0) { error = "times must be positive"; return false; }
  if (c.interval_ms < 1) { error = "--interval-ms must be at least 1"; return false; }
  if (c.prefill > c.capacity) { error = "--prefill is larger than --capacity"; return false; }
  if (c.stall_thread >= c.threads) { error = "--stall-thread must be below --threads"; return false; }
  return true;
}