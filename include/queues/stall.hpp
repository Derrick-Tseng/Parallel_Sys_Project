#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <thread>

// stall injection for the experiment

namespace stall{
    inline std::atomic<int64_t> at_ns {std::numeric_limits<int64_t>::max()};
    inline std::atomic<int64_t> for_ns{0};
    inline thread_local bool armed = false; //set by the harness on the chosen thread
    inline thread_local bool fired = false; // each armed thread stalls once

    inline int64_t now_ns(){
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count();
    }

    // if it time yet
    inline void maybe_stall(){
        if(fired || now_ns() < at_ns.load(std::memory_order_relaxed)){
            return;
        }
        fired = true;
        std::this_thread::sleep_for(std::chrono::nanoseconds(for_ns.load(std::memory_order_relaxed)));
    }
}

#define STALL_POINT() \
    do{ \
        if(stall::armed) stall::maybe_stall(); \
    }while(0)