#pragma once

#include "mutex_queue.hpp"
#include "null_queue.hpp"
#include "spin_queue.hpp"
#include "two_lock_queue.hpp"
#include "ms_queue.hpp"
#include "scq_queue.hpp"

// The one list of queues
// The benchmark and the tests both loop over it

#define FOR_EACH_QUEUE(X) \
    X(NullQueue) \
    X(MutexQueue) \
    X(SpinQueue) \
    X(TwoLockQueue) \
    X(MsQueue) \
    X(ScqQueue)