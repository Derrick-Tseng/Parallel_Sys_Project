#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "queues/node_pool.hpp"
#include "queues/queue_interface.hpp"
#include "queues/stall.hpp"

// test-and-test-and-set lock
class TtasLock{
    public:
    void lock(){
        for(;;){
            while(locked_.load(std::memory_order_relaxed)){
                cpu_relax();
            }
            if(!locked_.exchange(true, std::memory_order_acquire)){
                return;
            }
        }

    }
    void unlock() {
        locked_.store(false, std::memory_order_release);
    }

    private:
    std::atomic<bool> locked_{false};
};

// one lock for the head, one for the tail,
// so one enqueuer and one dequeuer can work at the same time.
class TwoLockQueue{
    public:
    static constexpr const char* name = "two_lock";

    explicit TwoLockQueue(std::size_t capacity) : pool_(uint32_t(capacity + 1)){
        const uint32_t dummy = pool_.allocate();
        pool_[dummy].next.store(pack(NodePool::kNull, 0));
        head_->index = dummy;
        tail_->index = dummy;
    }

    bool enqueue(uint64_t v){
        const uint32_t n = pool_.allocate();
        if(n == NodePool::kNull){
            return false;
        }

        pool_[n].value.store(v);
        pool_[n].next.store(pack(NodePool::kNull, 0));

        tail_->lock.lock();
        pool_[tail_->index].next.store(pack(n, 0));
        tail_->index = n;
        STALL_POINT();
        tail_->lock.unlock();

        return true;
    }

    bool dequeue(uint64_t& out){
        head_->lock.lock();

        const uint32_t old_dummy = head_->index;
        const uint32_t first = index_of(pool_[old_dummy].next.load());
        if(first == NodePool::kNull){
            head_->lock.unlock();
            return false;
        }

        out = pool_[first].value.load();
        head_->index = first;
        STALL_POINT();

        head_->lock.unlock();

        pool_.deallocate(old_dummy);
        return true;
    }

    private:
    // Each end keeps its lock and its index on its own cache line
    struct End {
        TtasLock lock;
        uint32_t index = NodePool::kNull;
    };
    NodePool pool_;
    Padded<End> head_;
    Padded<End> tail_;
};

static_assert(ConcurrentQueue<TwoLockQueue>);