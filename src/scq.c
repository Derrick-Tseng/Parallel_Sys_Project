// C side of the SCQ wrapper. The authors' ring (third_party/scq/lfring_cas1.h)
// is C11 code built on <stdatomic.h>, so it is compiled as C here and called
// from C++ (include/queues/scq_queue.hpp) through these small functions.
//
// One SCQ "queue" is two rings of slot indices plus a value array, exactly as
// in the authors' SCQD benchmark queue:
//   free ring  indices of empty slots      (starts full: 0..n-1)
//   used ring  indices of filled slots, in FIFO order (starts empty)
#include "scq.h"

#include <stdlib.h>

#include "../third_party/scq/lfring_cas1.h"

struct scq {
  size_t order;          // each ring holds 2^order indices
  struct lfring* free_ring;
  struct lfring* used_ring;
  uint64_t* values;      // values[i] belongs to whoever holds index i
};

static struct lfring* ring_alloc(size_t order) {
  // aligned_alloc needs a size that is a multiple of the alignment.
  size_t size = LFRING_SIZE(order);
  size = (size + LF_CACHE_BYTES - 1) / LF_CACHE_BYTES * LF_CACHE_BYTES;
  return (struct lfring*)aligned_alloc(LF_CACHE_BYTES, size);
}

scq* scq_create(size_t capacity) {
  size_t order = LFRING_MIN;   // the ring's index mapping needs at least this
  while (((size_t)1 << order) < capacity) ++order;

  scq* q = (scq*)malloc(sizeof(scq));
  if (!q) return NULL;
  q->order = order;
  q->free_ring = ring_alloc(order);
  q->used_ring = ring_alloc(order);
  q->values = (uint64_t*)calloc((size_t)1 << order, sizeof(uint64_t));
  if (!q->free_ring || !q->used_ring || !q->values) {
    scq_destroy(q);
    return NULL;
  }
  lfring_init_full(q->free_ring, order);
  lfring_init_empty(q->used_ring, order);
  return q;
}

void scq_destroy(scq* q) {
  if (!q) return;
  free(q->free_ring);
  free(q->used_ring);
  free(q->values);
  free(q);
}

size_t scq_capacity(const scq* q) { return (size_t)1 << q->order; }

uint64_t* scq_values(scq* q) { return q->values; }

// The last argument ("nonempty") lets a ring skip its emptiness check. We
// pass false everywhere: the free ring can run empty when the queue is full,
// and with true a take from an empty ring would spin forever.
size_t scq_take_free(scq* q) { return lfring_dequeue(q->free_ring, q->order, false); }
void scq_put_free(scq* q, size_t idx) { lfring_enqueue(q->free_ring, q->order, idx, false); }
size_t scq_take_used(scq* q) { return lfring_dequeue(q->used_ring, q->order, false); }
void scq_put_used(scq* q, size_t idx) { lfring_enqueue(q->used_ring, q->order, idx, false); }