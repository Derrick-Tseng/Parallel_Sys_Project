#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

#include "queue_interface.hpp"
#include "queues/stall.hpp"

class MutexQueue{
    public:
        static constexpr const char* name = "mutex";

        explicit MutexQueue(std::size_t capacity): capacity_(capacity) {}

        bool enqueue(uint64_t v){
            std::lock_guard<std::mutex> guard(mutex_);
            if(items_.size() >= capacity_){
                return false;
            }
            items_.push_back(v);
            STALL_POINT();   // inside the lock, like the other lock-based queues
            return true;
        }

        bool dequeue(uint64_t& out) {
            std::lock_guard<std::mutex> guard(mutex_);
            if(items_.empty()){
                return false;
            }
            out = items_.front();
            items_.pop_front();
            STALL_POINT();
            return true;
        }
    
    private:
        const std::size_t capacity_;
        std::mutex mutex_;
        std::deque<uint64_t> items_;
};

static_assert(ConcurrentQueue<MutexQueue>);