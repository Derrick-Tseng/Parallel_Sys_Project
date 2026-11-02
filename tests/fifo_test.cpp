// Single-thread FIFO checks for every queue in FOR_EACH_QUEUE.
#include <cstdint>
#include <cstdio>
#include <type_traits>

#include "queues/all_queues.hpp"

static int failures = 0;

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

template <ConcurrentQueue Q>
void test_queue() {
  if constexpr (std::is_same_v<Q, NullQueue>) {
    std::printf("SKIP %s (stores nothing)\n", Q::name);
  } else {
    const int before = failures;
    Q q(1024);
    uint64_t v = 0;

    // Empty at start
    CHECK(!q.dequeue(v));

    // Order: 1..1000 in, 1..1000 out
    for (uint64_t i = 1; i <= 1000; ++i) CHECK(q.enqueue(i));
    for (uint64_t i = 1; i <= 1000; ++i) {
      CHECK(q.dequeue(v));
      CHECK(v == i);
    }
    CHECK(!q.dequeue(v));

    // Interleaved enqueues and dequeues
    CHECK(q.enqueue(7));
    CHECK(q.enqueue(8));
    CHECK(q.dequeue(v) && v == 7);
    CHECK(q.enqueue(9));
    CHECK(q.dequeue(v) && v == 8);
    CHECK(q.dequeue(v) && v == 9);
    CHECK(!q.dequeue(v));

    // Capacity: holds at least the 1024 items it was built for
    for (uint64_t i = 0; i < 1024; ++i) CHECK(q.enqueue(i));
    for (uint64_t i = 0; i < 1024; ++i) CHECK(q.dequeue(v) && v == i);
    CHECK(!q.dequeue(v));

    // Many short cycles: exercises node recycling
    for (uint64_t i = 0; i < 100000; ++i) {
      CHECK(q.enqueue(i));
      CHECK(q.dequeue(v) && v == i);
    }

    std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", Q::name);
  }
}

int main() {
#define RUN_FIFO(Q) test_queue<Q>();
  FOR_EACH_QUEUE(RUN_FIFO)
  return failures == 0 ? 0 : 1;
}