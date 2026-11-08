// Checks for include/queues/node_pool.hpp.
// Usage: node_pool_test [--threads T] [--iters N]
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "queues/node_pool.hpp"

static int failures = 0;

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// packing an index and a tag into one word and unpacking them gives back the same values.
static void test_pack() {
  CHECK(index_of(pack(0, 0)) == 0);
  CHECK(tag_of(pack(0, 0)) == 0);
  CHECK(index_of(pack(NodePool::kNull - 1, 0xFFFFFFFFu)) == NodePool::kNull - 1);
  CHECK(tag_of(pack(123, 0xFFFFFFFFu)) == 0xFFFFFFFFu);
  CHECK(index_of(pack(NodePool::kNull, 7)) == NodePool::kNull);
  CHECK(pack(5, 1) != pack(5, 2));   // same index, different tag: different word
}


// allocate all 1024 nodes (all different), the next allocate returns kNull, free them all, and they can all be allocated again.
static void test_single_thread() {
  NodePool pool(1024);
  CHECK(pool.capacity() == 1024);
  std::vector<uint32_t> got;
  for (int i = 0; i < 1024; ++i) {
    const uint32_t idx = pool.allocate();
    CHECK(idx != NodePool::kNull && idx < 1024);
    got.push_back(idx);
  }
  CHECK(pool.allocate() == NodePool::kNull);   // exhausted
  std::sort(got.begin(), got.end());
  CHECK(std::adjacent_find(got.begin(), got.end()) == got.end());   // all distinct
  for (uint32_t idx : got) pool.deallocate(idx);
  for (int i = 0; i < 1024; ++i) CHECK(pool.allocate() != NodePool::kNull);   // all back
  CHECK(pool.allocate() == NodePool::kNull);
}

// A small pool shared by many threads forces heavy reuse of the same indices,
// which is exactly when a missing ABA tag hands one node to two threads.
static void test_concurrent(int threads, uint64_t iters) {
  constexpr uint32_t kNodes = 64;
  NodePool pool(kNodes);
  std::vector<std::atomic<bool>> owned(kNodes);   // all false
  std::atomic<uint64_t> double_owned{0};
  std::atomic<bool> go{false};

  std::vector<std::thread> ts;
  for (int t = 0; t < threads; ++t) {
    ts.emplace_back([&, t] {
      while (!go.load()) std::this_thread::yield();
      for (uint64_t i = 0; i < iters; ++i) {
        const uint32_t idx = pool.allocate();
        if (idx == NodePool::kNull) {
          cpu_relax();
          continue;
        }
        if (owned[idx].exchange(true)) double_owned.fetch_add(1);
        pool[idx].value.store(uint64_t(t), std::memory_order_relaxed);
        owned[idx].store(false);
        pool.deallocate(idx);
      }
    });
  }
  go.store(true);
  for (auto& th : ts) th.join();

  CHECK(double_owned.load() == 0);
  // Every node must still be allocatable afterwards, exactly once. The cap stops
  // the loop if a corrupted free list has become a cycle (more than kNodes).
  uint32_t recovered = 0;
  while (recovered <= kNodes && pool.allocate() != NodePool::kNull) ++recovered;
  CHECK(recovered == kNodes);
  std::printf("  concurrent: %d threads x %llu iters, double-owned=%llu, recovered=%u/%u\n",
              threads, (unsigned long long)iters, (unsigned long long)double_owned.load(),
              recovered, kNodes);
}

int main(int argc, char** argv) {
  int threads = 8;
  uint64_t iters = 200000;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string key = argv[i];
    if (key == "--threads") threads = std::atoi(argv[i + 1]);
    else if (key == "--iters") iters = std::strtoull(argv[i + 1], nullptr, 10);
  }
  test_pack();
  test_single_thread();
  test_concurrent(threads, iters);
  std::printf("%s node_pool\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}