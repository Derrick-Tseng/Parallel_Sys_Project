#pragma once
#include <cstddef>
#include <cstdint>

#include "queue_interface.hpp"

class NullQueue{
    public:
        static constexpr const char* name = "null";

        explicit NullQueue(std::size_t capacity) {}
        bool enqueue(uint64_t v) {return true;}
        bool dequeue(uint64_t& out) {
            out = 0;
            return true;
        }
};

static_assert(ConcurrentQueue<NullQueue>);