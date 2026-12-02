#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "queues/node_pool.hpp"
#include "queues/queue_interface.hpp"
#include "queues/stall.hpp"

class SpinQueue {
    public:
    static constexpr const char* name = "spin";

    // capacity + 1 nodes: the list always holds one dummy node.
    explicit SpinQueue(std::size_t capacity) : pool_(uint32_t(capacity + 1)) {
        uint32_t dummy = pool_.allocate();
        pool_[dummy].next.store(pack(NodePool::kNull, 0));
        head_ = dummy;
        tail_ = dummy;
    }

    bool enqueue(uint64_t v) {
        const uint32_t node = pool_.allocate();
        if(node == NodePool::kNull){
            return false;
        }

        pool_[node].value.store(v);
        pool_[node].next.store(pack(NodePool::kNull, 0));

        lock();
        pool_[tail_].next.store(pack(node, 0));
        tail_ = node;
        STALL_POINT();
        unlock();

        return true;
    }

    bool dequeue(uint64_t& out) {

        lock();
        const uint32_t old_dummy = head_;
        const uint32_t first = index_of(pool_[old_dummy].next.load());
        if(first == NodePool::kNull){
            unlock();
            return false;
        }
        out = pool_[first].value.load();
        head_ = first;

        STALL_POINT();
        unlock();

        pool_.deallocate(old_dummy);

        return true;
    }

    private:
    void lock() {
        for(;;){
            // wait while someone holds it
            while(locked_->load(std::memory_order_relaxed)){
                cpu_relax();
            }
            // // exchange writes true and returns the old value
            // false = it was free
            if(!locked_->exchange(true, std::memory_order_acquire)){
                return;
            }
        }
    }
    void unlock() {
        locked_->store(false, std::memory_order_release);
    }

    NodePool pool_;
    Padded<std::atomic<bool>> locked_{false};   // alone on its own cache line
    uint32_t head_ = NodePool::kNull;           // dummy node
    uint32_t tail_ = NodePool::kNull;           // last node
};

static_assert(ConcurrentQueue<SpinQueue>);