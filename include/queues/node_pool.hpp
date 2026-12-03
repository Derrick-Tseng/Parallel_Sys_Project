#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "queues/queue_interface.hpp"
#include "queues/stats.hpp"

// node index in the low 32 bits, tag in the high 32 bits.
// Changing the tag on every update
inline constexpr uint64_t pack(uint32_t index, uint32_t tag){
    return (uint64_t(tag) << 32) | index;
}
inline constexpr uint32_t index_of(uint64_t tagged){ return uint32_t(tagged); }
inline constexpr uint32_t tag_of(uint64_t tagged){ return uint32_t(tagged >> 32); }

class NodePool{
    public:
    static constexpr uint32_t kNull = 0xFFFFFFFFu;   // "no node"

    struct Node{
        std::atomic<uint64_t> next{pack(kNull, 0)};
        std::atomic<uint64_t> value{0};
    };

    // Allocate and link all nodes into the free list
    explicit NodePool(uint32_t capacity)
        : capacity_(capacity), nodes_(new Node[capacity]), head_(pack(kNull, 0)){
        for(uint32_t i=0; i<capacity_; ++i){
            const uint32_t next = (i + 1) < capacity ? i + 1 : kNull;
            nodes_[i].next.store(pack(next, 0));
        }
        // otherwise, it's (kNull, 0)
        if(capacity > 0){
            head_->store(pack(0, 0));
        }
    }

    // Pop an index off the free list
    // kNull if the pool is empty
    uint32_t allocate(){
        uint64_t h = head_->load();
        
        for(;;){
            uint32_t idx = index_of(h);
            if(idx == kNull){
                return kNull;
            }

            const uint64_t next = nodes_[idx].next.load();

            STAT_CAS_ATTEMPT(); // cas attempt++
            // if head_ == h, head_ = pack(index_of(next), tag_of(h) + 1)
            // else, h = head_
            if(head_->compare_exchange_weak(h, pack(index_of(next), tag_of(h) + 1))){
                return idx;
            }
            STAT_CAS_FAIL();  // cas fail++
        }
        
    }

    // Push an index back onto the free list.
    void deallocate(uint32_t idx){
        for(;;){
            uint64_t h = head_->load();
            const uint32_t own_tag = tag_of(nodes_[idx].next.load());
            nodes_[idx].next.store(pack(index_of(h), own_tag + 1));
            STAT_CAS_ATTEMPT();
            if(head_->compare_exchange_weak(h, pack(idx, tag_of(h) + 1))){
                return;
            }
            STAT_CAS_FAIL();
        }
    }

    Node& operator[](uint32_t idx){ return nodes_[idx]; }
    uint32_t capacity() const{ return capacity_; }

    private:
    const uint32_t capacity_;
    std::unique_ptr<Node[]> nodes_;
    Padded<std::atomic<uint64_t>> head_;
};