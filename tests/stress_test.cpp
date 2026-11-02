// Multi-thread correctness check for every queue in FOR_EACH_QUEUE.
// P producers each enqueue N unique values: (producer id << 40) | sequence.
// C consumers dequeue until all P*N values are out, and check that
//   - every value comes out exactly once (no loss, no duplicates)
//   - each consumer sees each producer's values in increasing order (FIFO)
//
// Usage: stress_test [--queue NAME|all] [--producers P] [--consumers C]
//                    [--ops N] [--repeat R] [--capacity K] [--timeout SECONDS]
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "queues/all_queues.hpp"

namespace {

struct Options {
  std::string queue = "all";
  int producers = 2;
  int consumers = 2;
  uint64_t ops = 200000;   // per producer
  int repeat = 1;
  std::size_t capacity = 4096;   // small on purpose: producers also hit "full"
  double timeout_s = 10;   // fail if no progress for this long
};

constexpr uint64_t kSeqBits = 40;
constexpr uint64_t kSeqMask = (uint64_t(1) << kSeqBits) - 1;

using Clock = std::chrono::steady_clock;

template <ConcurrentQueue Q>
bool stress_once(const Options& o) {
  const int P = o.producers;
  const int C = o.consumers;
  const uint64_t N = o.ops;
  const uint64_t total = uint64_t(P) * N;

  auto q = std::make_unique<Q>(o.capacity);
  std::vector<std::atomic<uint8_t>> seen(total);
  std::atomic<uint64_t> consumed{0};
  std::atomic<uint64_t> bad{0};
  std::atomic<uint64_t> dup{0};
  std::atomic<uint64_t> order{0};
  std::atomic<bool> go{false};
  std::atomic<bool> abort{false};

  std::vector<std::thread> threads;
  for (int p = 0; p < P; ++p) {
    threads.emplace_back([&, p] {
      while (!go.load()){
        std::this_thread::yield();
      }
      
      for (uint64_t seq = 0; seq < N; ++seq) {
        const uint64_t v = (uint64_t(p) << kSeqBits) | seq;
        while (!q->enqueue(v)) {   // full: wait for consumers
          if (abort.load(std::memory_order_relaxed)) return;
          cpu_relax();
        }
      }
    });
  }

  for (int c = 0; c < C; ++c) {
    threads.emplace_back([&] {
      std::vector<int64_t> last(P, -1);
      while (!go.load()) std::this_thread::yield();
      uint64_t v = 0;
      while (consumed.load(std::memory_order_relaxed) < total &&
             !abort.load(std::memory_order_relaxed)) {
        if (!q->dequeue(v)) {
          cpu_relax();
          continue;
        }
        const uint64_t p = v >> kSeqBits, seq = v & kSeqMask;
        if (p >= uint64_t(P) || seq >= N) {
          bad.fetch_add(1);
        } else {
          if (int64_t(seq) <= last[p]) order.fetch_add(1);
          last[p] = int64_t(seq);
          if (seen[p * N + seq].fetch_add(1) != 0) dup.fetch_add(1);
        }
        consumed.fetch_add(1, std::memory_order_relaxed);
      }
    });
  }

  const auto start = Clock::now();
  go.store(true);

  // Watchdog: stop if consumers make no progress for timeout_s (lost items).
  uint64_t last_count = 0;
  auto last_progress = Clock::now();
  while (consumed.load() < total) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const uint64_t now_count = consumed.load();
    if (now_count != last_count) {
      last_count = now_count;
      last_progress = Clock::now();
    } else if (std::chrono::duration<double>(Clock::now() - last_progress).count() > o.timeout_s) {
      abort.store(true);
      break;
    }
  }
  for (auto& t : threads) t.join();
  const double secs = std::chrono::duration<double>(Clock::now() - start).count();

  uint64_t missing = 0;
  for (auto& s : seen) missing += (s.load() == 0);

  const bool ok = !abort.load() && missing == 0 && bad == 0 && dup == 0 && order == 0;
  std::printf("%s %s %dx%d ops=%llu (%.2f s)", ok ? "PASS" : "FAIL", Q::name, P, C,
              (unsigned long long)N, secs);
  if (!ok) {
    std::printf("  missing=%llu duplicates=%llu out_of_order=%llu bad_values=%llu%s",
                (unsigned long long)missing, (unsigned long long)dup.load(),
                (unsigned long long)order.load(), (unsigned long long)bad.load(),
                abort.load() ? " (stopped: no progress)" : "");
  }
  std::printf("\n");
  return ok;
}

template <ConcurrentQueue Q>
bool stress(const Options& o, bool& matched){
  if (o.queue != "all" && o.queue != Q::name){
    return true;
  }

  matched = true;

  if constexpr (std::is_same_v<Q, NullQueue>){
    std::printf("SKIP %s (stores nothing)\n", Q::name);
    return true;
  }
  else{
    bool ok = true;
    for (int r = 0; r < o.repeat && ok; ++r){
        ok = stress_once<Q>(o);
    }
    return ok;
  }
}

bool parse(int argc, char** argv, Options& o){
  for (int i = 1; i < argc; ++i) {
    const std::string key = argv[i];
    if (i + 1 >= argc) return false;
    const char* val = argv[++i];
    if (key == "--queue") o.queue = val;
    else if (key == "--producers") o.producers = std::atoi(val);
    else if (key == "--consumers") o.consumers = std::atoi(val);
    else if (key == "--ops") o.ops = std::strtoull(val, nullptr, 10);
    else if (key == "--repeat") o.repeat = std::atoi(val);
    else if (key == "--capacity") o.capacity = std::strtoull(val, nullptr, 10);
    else if (key == "--timeout") o.timeout_s = std::atof(val);
    else return false;
  }
  return o.producers > 0 && o.consumers > 0 && o.ops > 0 && o.ops <= kSeqMask && o.repeat > 0 &&
         o.capacity > 0;
}

}

int main(int argc, char** argv) {
  Options o;
  if (!parse(argc, argv, o)) {
    std::fprintf(stderr,
                 "usage: stress_test [--queue NAME|all] [--producers P] [--consumers C] "
                 "[--ops N] [--repeat R] [--capacity K] [--timeout SECONDS]\n");
    return 2;
  }
  bool ok = true, matched = false;
#define RUN_STRESS(Q) ok = stress<Q>(o, matched) && ok;
  FOR_EACH_QUEUE(RUN_STRESS)
  if (!matched) {
    std::fprintf(stderr, "unknown queue: %s\n", o.queue.c_str());
    return 2;
  }
  return ok ? 0 : 1;
}