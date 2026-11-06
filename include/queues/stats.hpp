#pragma once
#include <cstdint>

// per thread operation counter

namespace qstats{

struct Counters{
    uint64_t cas_attempts = 0;
    uint64_t cas_failures = 0;
    uint64_t faa_ops = 0;
};

inline thread_local Counters tls;

// return the counter and reset to 0
inline Counters take(){
    Counters c = tls;
    tls = Counters{};
    return c;
}

#if defined(QUEUE_STATS)
    inline constexpr bool kEnabled = true;
#else
    inline constexpr bool kEnabled = false;
#endif

}

#if defined(QUEUE_STATS)
    #define  STAT_CAS_ATTEMPT() (++qstats:tls.cas_attempts)
    #define STAT_CAS_FAIL() (++qstats::tls.cas_failures)
    #define STAT_FAA() (++qstats::tls.faa_ops)
#else
    #define STAT_CAS_ATTEMPT() ((void)0)
    #define STAT_CAS_FAIL() ((void)0)
    #define STAT_FAA() ((void)0)
#endif 