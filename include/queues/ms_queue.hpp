#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "queues/node_pool.hpp"
#include "queues/queue_interface.hpp"
#include "queues/stall.hpp"
#include "queues/stats.hpp"

class MsQueue {
    public:
    static constexpr const char* name = "ms";

    explicit MsQueue(std::size_t capacity) : pool_(uint32_t(capacity + 1)){
        const uint32_t dummy = pool_.allocate();
        pool_[dummy].next.store(pack(NodePool::kNull, 0));
        head_->store(pack(dummy, 0));
        tail_->store(pack(dummy, 0));
    }

    bool enqueue(uint64_t v){

        const uint32_t n = pool_.allocate();
        if(n == NodePool::kNull){
            return false;
        }
        pool_[n].value.store(v);
        pool_[n].next.store(pack(NodePool::kNull, tag_of(pool_[n].next.load()) + 1));

        // link
        uint64_t t;
        for(;;){
            t = tail_->load();
            uint64_t next = pool_[index_of(t)].next.load();
            if(t != tail_->load()){
                continue;
            }

            if(index_of(next) == NodePool::kNull){
                STAT_CAS_ATTEMPT();
                if(pool_[index_of(t)].next.compare_exchange_weak(next, pack(n, tag_of(next) + 1))){
                    break;
                }
                STAT_CAS_FAIL();
            }
            else{
                STAT_CAS_ATTEMPT();
                if(!tail_->compare_exchange_weak(t, pack(index_of(next), tag_of(t) + 1))){
                    STAT_CAS_FAIL();
                }
            }
        }

        STALL_POINT();
        STAT_CAS_ATTEMPT();
        if(!tail_->compare_exchange_strong(t, pack(n, tag_of(t)+1))){
            STAT_CAS_FAIL();
        }
        return true;
    }

    bool dequeue(uint64_t& out){
        for(;;){
            uint64_t h = head_->load();
            uint64_t t = tail_->load();
            const uint64_t next = pool_[index_of(h)].next.load();
            if(h != head_->load()){
                continue;
            }

            if(index_of(h) == index_of(t)){
                if(index_of(next) == NodePool::kNull){
                    return false;
                }
                STAT_CAS_ATTEMPT();
                if(!tail_->compare_exchange_strong(t, pack(index_of(next), tag_of(t)+1))){
                    STAT_CAS_FAIL();
                }
            }
            else{
                const uint64_t v = pool_[index_of(next)].value.load();
                STAT_CAS_ATTEMPT();
                if(head_->compare_exchange_strong(h, pack(index_of(next), tag_of(h)+1))){
                    out = v;
                    pool_.deallocate(index_of(h));
                    return true;
                }
                STAT_CAS_FAIL();
            }
        }
    }

    private:
    NodePool pool_;
    Padded<std::atomic<uint64_t>> head_; 
    Padded<std::atomic<uint64_t>> tail_;
};

static_assert(ConcurrentQueue<MsQueue>);