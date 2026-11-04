#pragma once

// everythin CPU or OS specific lives here

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

#if defined(__linux__)
    #include <pthread.h>
    #include <sched.h>
#endif

#if defined(__x86_64__)
    #include <x86intrin.h>
#endif 

inline uint64_t steady_ns(){
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count()
    );
}

inline const char* os_name(){
    #if defined(__linux__)
        return "linux";
    #elif defined(__APPLE__)
        return "macos";
    #else
        return other;
    #endif
}

// pin the calling thread to once CPU and check
// macOS does not have pinning API, so return false
inline bool pin_self(int cpu){
    #if defined(__linux__)
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(cpu, &set);
        if(pthread_setaffinity_np(pthread_self(), sizeof(set), &set) != 0){
            return false;
        }
        return sched_getcpu() == cpu;
    #else
        (void)cpu;
        return false;
    #endif
}

inline int current_cpu(){
    #if defined(__linux__)
        return sched_getcpu();
    #else
        return -1;
    #endif
}

// // pre-operation timer
// // on x86 it reads the tiem stamp counter
// // mac(or elsewhere) it fallback to steady_ns
// #if defined(__x86_64__)
//     inline constexpr bool kHasTsc = true;
//     inline uint64_t tsc_begin(){
//         _mm_lfence();
//         return __rdtsc();
//     }

//     inline uint64_t tsc_end(){
//         unsigned int aux;
//         const uint64_t t = __rdtscp(&aux);
//         _mm_lfence();
//         return t;
//     }
// #else
//     inline constexpr bool kHasTsc = false;
//     inline uint64_t tsc_begin(){
//         return steady_ns();
//     }

//     inline uint64_t tsc_end(){
//         return steady_ns();
//     }
// #endif

// inline double ticks_per_ns(){
//     static const double value = []{
//         if(!kHasTsc){
//             return 1.0;
//         }
//         const uint64_t n0 = steady_ns();
//         const uint64_t t0 = tsc_begin();
//         std::this_thread::sleep_for(std::chrono::milliseconds(100));
//         const uint64_t n1 = steady_ns();
//         const uint64_t t1 = tsc_end();
//         return double(t1 - t0) / double(n1 - n0);
//     }();
// }

// // cost of the timer itself in ns (median)
// inline double time_overhead_ns(){
//     std::vector<uint64_t> d(100000);
//     for(auto& x: d){
//         const uint64_t a = tsc_begin();
//         const uint64_t b = tsc_end();
//         x = b - a;
//     }
//     std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
//     return double(d[d.size() / 2]) / ticks_per_ns();
// }