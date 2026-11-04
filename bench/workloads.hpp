#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "platform.hpp"

// Busy-wait for n loop iterations (simulated local work). 
// The empty asm keeps the compiler from deleting the loop
__attribute__((noinline)) inline void spin_iters(uint64_t n){
    for(uint64_t i=0; i<n; ++i){
        asm volatile("" ::: "memory");
    }
}

// loop iteration per second (best of 3 timings)
inline double iters_per_ns(){
    static const double value = []{
        constexpr uint64_t kIters = 20000000;
        double best = 0;
        for(int rep=0; rep<3; ++rep){
            const uint64_t t0 = steady_ns();
            spin_iters(kIters);
            const uint64_t t1 = steady_ns();
            best = std::max(best, double(kIters) / double(std::max<uint64_t>(1, t1-t0)));
        }
        return best;
    }();
    return value;
}

// converts a delay in nanoseconds into a number of busy-loop iterations.
inline uint64_t local_work_iters(double ns){
    return ns <= 0 ? 0 : uint64_t(std::llround(ns * iters_per_ns()));
}