// Interface between the C11 SCQ code (src/scq.c) and C++ (scq_queue.hpp).
#ifndef QUEUES_SCQ_H
#define QUEUES_SCQ_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCQ_NONE ((size_t)-1)   // "no index": the ring was empty

typedef struct scq scq;

scq* scq_create(size_t capacity);   // capacity is rounded up to a power of two
void scq_destroy(scq* q);
size_t scq_capacity(const scq* q);
uint64_t* scq_values(scq* q);

size_t scq_take_free(scq* q);       // SCQ_NONE if every slot is in use (full)
void scq_put_free(scq* q, size_t idx);
size_t scq_take_used(scq* q);       // SCQ_NONE if no slot holds a value (empty)
void scq_put_used(scq* q, size_t idx);

#ifdef __cplusplus
}
#endif

#endif