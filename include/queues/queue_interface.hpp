#pragma once
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <utility>

#if defined(__x86_64__)
    #include <immintrin.h>
#endif

// put each hot variable in different cache lines to prevent from false sharing
inline constexpr std::size_t kCacheLine = 128;

// padded<T> wraps any value T so it sits on its own 128byte block
template<typename T>
struct alignas(kCacheLine) Padded{
    T value;
    Padded() = default;

    template<typename... Args>
    explicit Padded(Args&&... args): value(std::forward<Args>(args)...){}

    T& operator*() {return value;}
    const T& operator*() const {return value;}

    T* operator->() {return &value;}
    const T* operator->() const {return &value;}
};

static_assert(alignof(Padded<std::atomic<uint64_t>>) == kCacheLine);
static_assert(sizeof(Padded<std::atomic<uint64_t>>) == kCacheLine);


// Use it in every spin-wait loop
// When we're spinning, free the resources for the hyperthread sibling
inline void cpu_relax(){
    #if defined(__x86_64__)
        _mm_pause();
    #elif defined(__aarch64__)
        asm volatile("yield" ::: "memory");
    #endif
}

template <typename Q>
concept ConcurrentQueue = std::constructible_from<Q, std::size_t> && requires(Q& q, uint64_t v, uint64_t& out){
    {q.enqueue(v)} -> std::same_as<bool>;
    {q.dequeue(out)} -> std::same_as<bool>;
    {Q::name} -> std::convertible_to<const char*>;

};