#pragma once
#include "config.hpp"

// The benchmark harness: starts pinned worker threads, runs warm-up and a
// timed window, and writes CSV rows.
// Modes:
//   throughput  ops per second
//   interval    throughput sampled every --interval-ms
#include "harness.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "csv.hpp"
#include "platform.hpp"
#include "queues/all_queues.hpp"
#include "queues/stall.hpp"
#include "queues/stats.hpp"
#include "topology.hpp"
#include "workloads.hpp"

// CMake passes -DGIT_HASH=...; fall back when built or indexed without it.
#ifndef GIT_HASH
#define GIT_HASH "unknown"
#endif

namespace {

enum Phase: int {WARMUP, MEASURE, STOP};
enum class Mode {Throughput, Latency, Interval};

// One per worker, padded so workers never share a cache line.
struct alignas(kCacheLine) ThreadResult{
    uint64_t ops = 0;           // queue operations in the window (enqs + deqs)
    uint64_t empty_deqs = 0;    // dequeues that found the queue empty
    uint64_t failed_enqs = 0;   // enqueues that found it full
    qstats::Counters stats;     // filled only in the `make stats` build
    int cpu = -1;               // CPU asked for
    int actual_cpu = -1;        // CPU it ran on after pinning (-1 = unknown)
    bool pinned = false;
};

// State shared by the main thread and all workers.
struct Shared{
    const Config& cfg;
    Padded<std::atomic<int>> phase{int(WARMUP)};
    Padded<std::atomic<int>> ready{0};
    Padded<std::atomic<bool>> go{false};
    std::vector<Padded<std::atomic<uint64_t>>> progress;
    uint64_t local_iters = 0;
    int producers = 0;
    explicit Shared(const Config& c) : cfg(c), progress(std::size_t(c.threads)) {}
};

struct Sample {
    double t_ms; // milliseconnds since the window started
    double dt_ms; // milliseconnds since the previous sample
    uint64_t ops; // ops completed in that gap
};

struct Timeline {
    uint64_t t0 = 0;
    uint64_t t1 = 0;   // steady_ns at window start and end
    std::vector<Sample> samples;
};

inline uint32_t clamp32(uint64_t x) { return x > 0xFFFFFFFFull ? 0xFFFFFFFFu : uint32_t(x); }

// Called by each worker before its loop: pin, then wait until all are ready.
void begin_worker(Shared& sh, int id, int cpu, ThreadResult& r) {
    r.cpu = cpu;
    r.pinned = cpu >= 0 && pin_self(cpu);
    r.actual_cpu = current_cpu();
    stall::armed = (id == sh.cfg.stall_thread);
    sh.ready->fetch_add(1);
    while(!sh.go->load(std::memory_order_acquire)){
        std::this_thread::yield();
    }
}

template <Mode M, ConcurrentQueue Q>
void queue_worker(Shared& sh, Q& q, int id, int cpu, ThreadResult& r) {
    const bool pairs = sh.cfg.workload == "pairs";  // pair or prodcon
    const bool produce = pairs || id < sh.producers;
    const bool consume = pairs || id >= sh.producers;
    const uint64_t iters = sh.local_iters;
    begin_worker(sh, id, cpu, r);

    const uint64_t tag = uint64_t(id) << 40;  // puts the thread id of the thread that produced it in the upper 24 bits of the 64-bit value.
    uint64_t seq = 0, ops = 0, empty = 0, failed = 0;
    uint64_t ops0 = 0, empty0 = 0, failed0 = 0;
    bool measuring = false;

    for (;;) {
        const int p = sh.phase->load(std::memory_order_relaxed);
        if(p == STOP){
            break;
        }
        if(p == MEASURE && !measuring){   // first iteration of the window
            measuring = true;
            ops0 = ops, empty0 = empty, failed0 = failed;
            qstats::take(); // drop warm-up counts
        }
        if (produce){
            const bool ok = q.enqueue(tag | seq);
            ++seq;
            ++ops;
            if (!ok){
                ++failed;
            }
            spin_iters(iters);
        }
        if (consume) {
            uint64_t v;
            const bool ok = q.dequeue(v);
            ++ops;
            if (!ok){
                ++empty;
            }
            spin_iters(iters);
        }
        if constexpr (M == Mode::Interval) sh.progress[std::size_t(id)]->store(ops, std::memory_order_relaxed);
    }

    if (!measuring){
        ops0 = ops, empty0 = empty, failed0 = failed;   // window too short to see
    }

    r.ops = ops - ops0;
    r.empty_deqs = empty - empty0;
    r.failed_enqs = failed - failed0;
    r.stats = qstats::take();
}

// CAS vs FAA" every thread increments one shared counter.
template <Mode M, bool UseFaa>
void counter_worker(Shared& sh, std::atomic<uint64_t>& counter, int id, int cpu, ThreadResult& r) {
    const uint64_t iters = sh.local_iters;
    begin_worker(sh, id, cpu, r);
    uint64_t ops = 0, ops0 = 0;
    bool measuring = false;

    for(;;){
        const int p = sh.phase->load(std::memory_order_relaxed);
        if(p == STOP){
            break;
        }
        if(p == MEASURE && !measuring){
            measuring = true;
            ops0 = ops;
            qstats::take(); //clear the counter
        }
        if constexpr (UseFaa){
            counter.fetch_add(1);
            STAT_FAA();
        }
        else{
            uint64_t cur = counter.load(std::memory_order_relaxed);
            for (;;) {
                STAT_CAS_ATTEMPT();
                if(counter.compare_exchange_weak(cur, cur + 1)){
                    break;   // cur reloaded on failure
                }
                STAT_CAS_FAIL();
            }
        }
        ++ops;
        //  simulate local work
        spin_iters(iters);
        if constexpr (M == Mode::Interval){
            sh.progress[std::size_t(id)]->store(ops, std::memory_order_relaxed);
        }
    }
    if(!measuring){
        ops0 = ops;
    }
    r.ops = ops - ops0;
    r.stats = qstats::take();
}

// Start the workers, run warm-up and the window, stop, join.
template <typename WorkerFn>
Timeline drive(Shared& sh, const Topology& topo, std::vector<ThreadResult>& results, WorkerFn fn) {
    const Config& cfg = sh.cfg;
    const int n = cfg.threads;
    // order is the list of CPUs in the order workers get assigned.
    const auto& order = topo.order;

    // Workers use order[0..n-1]; pin main to a spare CPU so it can't steal
    // time from a worker. 
    // Linux (sysfs) only.
    if (topo.from_sysfs && n < int(order.size())){
        pin_self(order.back());
    }

    // start n worker threads, each running fn
    std::vector<std::thread> threads;
    for (int i = 0; i < n; ++i) {
        const int cpu = topo.from_sysfs ? order[std::size_t(i) % order.size()] : -1;
        // creates the thread and starts it right away
        threads.emplace_back([&, i, cpu] { fn(i, cpu, results[std::size_t(i)]); });
    }

    // It makes the main thread wait until every worker is ready, 
    // so they all start together
    while (sh.ready->load() < n){
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    sh.go->store(true, std::memory_order_release);

    // warmup for warmup_s seconds
    std::this_thread::sleep_for(std::chrono::duration<double>(cfg.warmup_s));

    // Open the measured window
    Timeline tl;
    stall::for_ns.store(int64_t(cfg.stall_for_s * 1e9));
    tl.t0 = steady_ns();
    stall::at_ns.store(int64_t(tl.t0) + int64_t(cfg.stall_at_s * 1e9));
    sh.phase->store(MEASURE, std::memory_order_relaxed);

    // Wait out the window
    const uint64_t end = tl.t0 + uint64_t(cfg.window_s * 1e9);
    if (cfg.mode == "interval") {
        auto total_ops = [&] {
            uint64_t s = 0;
            for (auto& p : sh.progress){
                s += p->load(std::memory_order_relaxed);
            }
            return s;
        };
        uint64_t prev_ops = total_ops();
        uint64_t prev_t = tl.t0;
        const uint64_t step = uint64_t(cfg.interval_ms) * 1'000'000ull;
        for (uint64_t next = tl.t0 + step;; next += step) {
            const uint64_t now0 = steady_ns();
            if (next > now0){
                std::this_thread::sleep_for(std::chrono::nanoseconds(next - now0));
            }
            const uint64_t now = steady_ns();
            const uint64_t ops = total_ops();

            tl.samples.push_back({double(now - tl.t0) / 1e6, double(now - prev_t) / 1e6, ops - prev_ops});
            prev_ops = ops;
            prev_t = now;

            if(now >= end){
                break;
            }
            // if the sampler woke up late, skip the ticks it missed
            while (next + step <= now){
                next += step;
            }
        }
    }
    else {
        std::this_thread::sleep_for(std::chrono::duration<double>(cfg.window_s));
    }
    tl.t1 = steady_ns();
    sh.phase->store(STOP, std::memory_order_relaxed);
    for (auto& t : threads){
        t.join();
    }
    return tl;
}

// prints which CPU each worker asked for, and FAILED if pinning did not work.
void print_pinning(const std::vector<ThreadResult>& results, const Topology& topo) {
    if(!topo.from_sysfs){
        std::fprintf(stderr, "pinning: unavailable on this OS (numbers are not results)\n");
        return;
    }

    std::fprintf(stderr, "pinning:");
    for(std::size_t i = 0; i < results.size(); ++i){
        const auto& r = results[i];
        std::fprintf(stderr, " %zu->%d%s", i, r.cpu, r.pinned ? "" : "(FAILED)");
    }
    std::fprintf(stderr, "\n");
}

std::string stat_field(uint64_t v) { return qstats::kEnabled ? std::to_string(v) : std::string(); }

void write_throughput(const Config& cfg, const char* qname, int producers, int consumers,
                      const std::vector<ThreadResult>& results, const Timeline& tl, bool all_pinned) {
    uint64_t ops = 0, empty = 0, failed = 0;
    qstats::Counters s;

    for(const auto& r : results){
        ops += r.ops, empty += r.empty_deqs, failed += r.failed_enqs;
        s.cas_attempts += r.stats.cas_attempts, s.cas_failures += r.stats.cas_failures, s.faa_ops += r.stats.faa_ops;
    }

    const double secs = double(tl.t1 - tl.t0) / 1e9;
    const double mops = double(ops) / secs / 1e6;

    const std::string header =
        "timestamp,git_hash,host,os,queue,workload,mode,threads,producers,consumers,local_work_ns,"
        "prefill,capacity,numa_policy,warmup_s,window_s,measured_s,rep,ops,mops_per_s,empty_deqs,"
        "failed_enqs,cas_attempts,cas_failures,faa_ops,load_avg,pinned";
    
    csv::Row row;
    row << csv::timestamp_now() << GIT_HASH << csv::hostname() << os_name() << qname << cfg.workload
        << cfg.mode << cfg.threads << producers << consumers << cfg.local_work_ns << cfg.prefill
        << cfg.capacity << cfg.numa_policy << cfg.warmup_s << cfg.window_s << secs << cfg.rep << ops
        << mops << empty << failed << stat_field(s.cas_attempts) << stat_field(s.cas_failures)
        << stat_field(s.faa_ops) << csv::load_avg_1m() << (all_pinned ? "true" : "false");
    
    csv::append(cfg.out, header, row.str());
    std::printf("%s %s threads=%d local_work_ns=%g: %.3f Mops/s (empty deqs %llu, failed enqs %llu) -> %s\n",
                qname, cfg.workload.c_str(), cfg.threads, cfg.local_work_ns, mops,
                (unsigned long long)empty, (unsigned long long)failed, cfg.out.c_str());
}

void write_interval(const Config& cfg, const char* qname, const Timeline& tl) {
    const std::string path = csv::with_suffix(cfg.out, "-interval");
    const std::string header =
        "timestamp,git_hash,host,os,queue,workload,threads,local_work_ns,rep,t_ms,dt_ms,ops,"
        "mops_per_s,stall_thread,stall_at_s,stall_for_s";
    
    const std::string ts = csv::timestamp_now(), host = csv::hostname();
    
    for(const auto& s : tl.samples){
        csv::Row row;
        row << ts << GIT_HASH << host << os_name() << qname << cfg.workload << cfg.threads
            << cfg.local_work_ns << cfg.rep << s.t_ms << s.dt_ms << s.ops
            << (s.dt_ms > 0 ? double(s.ops) / (s.dt_ms * 1e3) : 0.0) << cfg.stall_thread
            << cfg.stall_at_s << cfg.stall_for_s;
        csv::append(path, header, row.str());
    }
    std::printf("%s %s: %zu interval samples -> %s\n", qname, cfg.workload.c_str(), tl.samples.size(), path.c_str());
}

// True only if every worker was successfully pinned to its CPU
// (false if there are no results, or on a platform without pinning).
bool all_pinned(const std::vector<ThreadResult>& results) {
    for(const auto& r: results){
        if(!r.pinned){
            return false;
        }
    }
    return !results.empty();
}

template <ConcurrentQueue Q>
int run_queue(const Config& cfg, const Topology& topo) {
    Shared sh(cfg);
    sh.local_iters = local_work_iters(cfg.local_work_ns);
    sh.producers = cfg.workload == "prodcons" ? (cfg.producers > 0 ? cfg.producers : cfg.threads / 2)
                                            : cfg.threads;
    const int producers = sh.producers;
    const int consumers = cfg.workload == "prodcons" ? cfg.threads - producers : cfg.threads;

    auto q = std::make_unique<Q>(cfg.capacity);
    for(uint64_t i = 0; i < cfg.prefill; ++i){
        if(!q->enqueue(i)){
            std::fprintf(stderr, "error: queue full after %llu prefill items\n", (unsigned long long)i);
            return 1;
        }
    }

    std::vector<ThreadResult> results(std::size_t(cfg.threads));
    Timeline tl;

    if(cfg.mode == "interval"){
        tl = drive(sh, topo, results, [&](int i, int cpu, ThreadResult& r) { queue_worker<Mode::Interval>(sh, *q, i, cpu, r); });
    }
    else{
        tl = drive(sh, topo, results, [&](int i, int cpu, ThreadResult& r) { queue_worker<Mode::Throughput>(sh, *q, i, cpu, r); });
    }

    print_pinning(results, topo);

    if(cfg.mode == "interval"){
        write_interval(cfg, Q::name, tl);
    }
    else{
        write_throughput(cfg, Q::name, producers, consumers, results, tl, all_pinned(results));
    }

    return 0;
}

int run_counter(const Config& cfg, const Topology& topo) {
    Shared sh(cfg);
    sh.local_iters = local_work_iters(cfg.local_work_ns);
    Padded<std::atomic<uint64_t>> counter{uint64_t(0)};
    std::vector<ThreadResult> results(std::size_t(cfg.threads));
    const bool faa = cfg.workload == "counter-faa";
    const bool interval = cfg.mode == "interval";
    Timeline tl;

    if(faa && interval){
        tl = drive(sh, topo, results, [&](int i, int c, ThreadResult& r) { counter_worker<Mode::Interval, true>(sh, *counter, i, c, r); });
    }
    else if(faa){
        tl = drive(sh, topo, results, [&](int i, int c, ThreadResult& r) { counter_worker<Mode::Throughput, true>(sh, *counter, i, c, r); });
    }
    else if(interval){
        tl = drive(sh, topo, results, [&](int i, int c, ThreadResult& r) { counter_worker<Mode::Interval, false>(sh, *counter, i, c, r); });
    }
    else{
        tl = drive(sh, topo, results, [&](int i, int c, ThreadResult& r) { counter_worker<Mode::Throughput, false>(sh, *counter, i, c, r); });
    }

    print_pinning(results, topo);

    const char* name = faa ? "counter-faa" : "counter-cas";
    if(interval){
        write_interval(cfg, name, tl);
    }
    else{
        write_throughput(cfg, name, 0, 0, results, tl, all_pinned(results));
    }
    return 0;
}

}  // namespace

int run(const Config& cfg) {
    const Topology topo = detect_topology();
    if (cfg.workload == "counter-faa" || cfg.workload == "counter-cas"){
        return run_counter(cfg, topo);
    }

#define DISPATCH_QUEUE(Q) if (cfg.queue == Q::name) return run_queue<Q>(cfg, topo);
    FOR_EACH_QUEUE(DISPATCH_QUEUE)
#undef DISPATCH_QUEUE

    std::fprintf(stderr, "unknown queue '%s'; available:", cfg.queue.c_str());
#define LIST_QUEUE(Q) std::fprintf(stderr, " %s", Q::name);
    FOR_EACH_QUEUE(LIST_QUEUE)
#undef LIST_QUEUE
    std::fprintf(stderr, "\n");
    return 2;
}