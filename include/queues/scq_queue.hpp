#pragma once

#include <cstddef>
#include <cstdint>
#include <new>

#include "queue_interface.hpp"
#include "stall.hpp"
#include "../../src/scq.h"

class ScqQueue{
    public:
    static constexpr const char* name = "scq";

    explicit ScqQueue(std::size_t capacity): q_(scq_create(capacity)){
        if (!q_){
            throw std::bad_alloc();
        }
        values_ = scq_values(q_);
    }
    ~ScqQueue(){scq_destroy(q_);}
    ScqQueue(const ScqQueue&) = delete;
    ScqQueue& operator=(const ScqQueue&) = delete;

    bool enqueue(uint64_t v){
        const std::size_t idx = scq_take_free(q_);
        // full
        if (idx == SCQ_NONE){
            return false;
        }
        values_[idx] = v;
        STALL_POINT();
        scq_put_used(q_, idx);
        return true;
    }

    bool dequeue(uint64_t& out) {
        const std::size_t idx = scq_take_used(q_);
        if (idx == SCQ_NONE){
            return false;
        }
        out = values_[idx];
        scq_put_free(q_, idx);
        return true;
    }

    private:
    scq* q_;
    uint64_t* values_ = nullptr;
};