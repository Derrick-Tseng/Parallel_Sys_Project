#pragma once
// Which CPUs exist and in what order workers are placed on them.
// "Compact" order: one hardware thread per physical core on socket 0, then
// socket 1, ..., then the hyperthread siblings last. So thread count n always
// means the same hardware, and the socket crossing happens at a known n.
#include <algorithm>
#include <cstdio>
#include <map>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#if defined(__linux__)
  #include <sched.h>
  #include <unistd.h>
#endif

struct Topology {
  std::vector<int> order;              // CPU ids in placement order
  std::vector<int> cores_per_socket;   // physical cores on each socket
  int sockets = 1;
  int physical_cores = 0;
  int logical_cpus = 0;
  bool from_sysfs = false;             // false: no real topology info (e.g. macOS)

  void print(std::FILE* f) const {
    std::fprintf(f, "sockets=%d physical_cores=%d logical_cpus=%d cores_per_socket=", sockets,
                 physical_cores, logical_cpus);
    for (std::size_t i = 0; i < cores_per_socket.size(); ++i)
      std::fprintf(f, "%s%d", i ? "," : "", cores_per_socket[i]);
    std::fprintf(f, " source=%s\norder:", from_sysfs ? "sysfs" : "fallback (no pinning)");
    for (int cpu : order) std::fprintf(f, " %d", cpu);
    std::fprintf(f, "\n");
  }
};

#if defined(__linux__)
inline int read_int_file(const char* path, int fallback) {
  std::FILE* f = std::fopen(path, "r");
  if (!f) return fallback;
  int v = fallback;
  if (std::fscanf(f, "%d", &v) != 1) v = fallback;
  std::fclose(f);
  return v;
}
#endif

inline Topology detect_topology() {
  Topology t;
#if defined(__linux__)
  cpu_set_t allowed;   // respects taskset / container limits
  CPU_ZERO(&allowed);
  if (sched_getaffinity(0, sizeof(allowed), &allowed) == 0) {
    std::map<std::pair<int, int>, std::vector<int>> by_core;   // (socket, core) -> cpus
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
      if (!CPU_ISSET(cpu, &allowed)) continue;
      char path[128];
      std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/topology/physical_package_id", cpu);
      const int socket = std::max(0, read_int_file(path, 0));
      std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/topology/core_id", cpu);
      const int core = read_int_file(path, cpu);
      by_core[{socket, core}].push_back(cpu);
    }
    std::vector<std::pair<int, int>> primaries, siblings;   // (socket, cpu)
    std::map<int, int> cores_on;
    for (auto& [key, cpus] : by_core) {
      std::sort(cpus.begin(), cpus.end());
      primaries.push_back({key.first, cpus[0]});
      for (std::size_t i = 1; i < cpus.size(); ++i) siblings.push_back({key.first, cpus[i]});
      ++cores_on[key.first];
    }
    std::sort(primaries.begin(), primaries.end());
    std::sort(siblings.begin(), siblings.end());
    for (auto& p : primaries) t.order.push_back(p.second);
    for (auto& s : siblings) t.order.push_back(s.second);
    for (auto& [socket, n] : cores_on) t.cores_per_socket.push_back(n);
    t.sockets = int(cores_on.size());
    t.physical_cores = int(primaries.size());
    t.logical_cpus = int(t.order.size());
    t.from_sysfs = true;
  }
#endif
  if (t.order.empty()) {   // macOS or no sysfs: plain 0..n-1, treated as one socket
    const int n = int(std::max(1u, std::thread::hardware_concurrency()));
    for (int i = 0; i < n; ++i) t.order.push_back(i);
    t.cores_per_socket = {n};
    t.physical_cores = t.logical_cpus = n;
  }
  return t;
}