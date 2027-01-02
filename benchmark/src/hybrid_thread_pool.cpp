#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <benchmark/benchmark.h>
#include <neutecs/execution.hpp>
#include <neutecs/execution_resource.hpp>

namespace ex = neutecs::execution;
using neutecs::hybrid_thread_pool;
using neutecs::this_thread::sync_wait;

namespace {

auto shared_pool() -> hybrid_thread_pool& {
    static hybrid_thread_pool pool;
    return pool;
}

template <hybrid_thread_pool::core_type Kind>
void bm_schedule_roundtrip(benchmark::State& state) {
    auto sch = shared_pool().get_scheduler(Kind);

    for (auto _ : state) {
        auto res = sync_wait(ex::schedule(sch));
        benchmark::DoNotOptimize(res);
    }

    state.SetItemsProcessed(state.iterations());
}

void bm_schedule_throughput_mt(benchmark::State& state) {
    auto sch = shared_pool().get_scheduler();

    for (auto _ : state) {
        auto res = sync_wait(ex::schedule(sch) | ex::then([] {
                                 return 1;
                             }));
        benchmark::DoNotOptimize(res);
    }

    state.SetItemsProcessed(state.iterations());
}

inline auto compute_step(std::uint64_t x) noexcept -> std::uint64_t {
    x ^= x >> 12U;
    x ^= x << 25U;
    x ^= x >> 27U;
    return x * 0x2545F4914F6CDD1DULL;
}

void bm_bulk_seq(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    std::vector<std::uint64_t> data(n);
    for (std::size_t i = 0; i < n; ++i) {
        data[i] = static_cast<std::uint64_t>(i + 1U);
    }

    auto sch = shared_pool().get_scheduler();
    for (auto _ : state) {
        auto sndr =
            ex::schedule(sch) | ex::bulk(ex::seq, n, [&](std::size_t i) {
                data[i] = compute_step(data[i]);
            });
        auto res = sync_wait(std::move(sndr));
        benchmark::DoNotOptimize(res);
    }

    benchmark::DoNotOptimize(data.data());
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(n));
}

void bm_bulk_par(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    std::vector<std::uint64_t> data(n);
    for (std::size_t i = 0; i < n; ++i) {
        data[i] = static_cast<std::uint64_t>(i + 1U);
    }

    auto sch = shared_pool().get_scheduler();
    for (auto _ : state) {
        auto sndr =
            ex::schedule(sch) | ex::bulk(ex::par, n, [&](std::size_t i) {
                data[i] = compute_step(data[i]);
            });
        auto res = sync_wait(std::move(sndr));
        benchmark::DoNotOptimize(res);
    }

    benchmark::DoNotOptimize(data.data());
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(n));
}

void bm_bulk_chunked_par(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    std::vector<std::uint64_t> data(n);
    for (std::size_t i = 0; i < n; ++i) {
        data[i] = static_cast<std::uint64_t>(i + 1U);
    }

    auto sch = shared_pool().get_scheduler();
    for (auto _ : state) {
        auto sndr = ex::schedule(sch) |
                    ex::bulk_chunked(
                        ex::par, n, [&](std::size_t begin, std::size_t end) {
                            for (std::size_t i = begin; i < end; ++i) {
                                data[i] = compute_step(data[i]);
                            }
                        });
        auto res = sync_wait(std::move(sndr));
        benchmark::DoNotOptimize(res);
    }

    benchmark::DoNotOptimize(data.data());
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(n));
}

void bm_bulk_unchunked_par(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    std::vector<std::uint64_t> data(n);
    for (std::size_t i = 0; i < n; ++i) {
        data[i] = static_cast<std::uint64_t>(i + 1U);
    }

    auto sch = shared_pool().get_scheduler();
    for (auto _ : state) {
        auto sndr = ex::schedule(sch) |
                    ex::bulk_unchunked(ex::par, n, [&](std::size_t i) {
                        data[i] = compute_step(data[i]);
                    });
        auto res = sync_wait(std::move(sndr));
        benchmark::DoNotOptimize(res);
    }

    benchmark::DoNotOptimize(data.data());
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(n));
}

} // namespace

BENCHMARK_TEMPLATE(bm_schedule_roundtrip, hybrid_thread_pool::core_type::any)
    ->Unit(benchmark::kNanosecond);
BENCHMARK_TEMPLATE(
    bm_schedule_roundtrip, hybrid_thread_pool::core_type::performance)
    ->Unit(benchmark::kNanosecond);
BENCHMARK_TEMPLATE(
    bm_schedule_roundtrip, hybrid_thread_pool::core_type::efficiency)
    ->Unit(benchmark::kNanosecond);

BENCHMARK(bm_schedule_throughput_mt)
    ->Threads(1)
    ->Threads(4)
    ->Threads(8)
    ->Unit(benchmark::kNanosecond);

BENCHMARK(bm_bulk_seq)
    ->Arg(1024)
    ->Arg(65536)
    ->Arg(262144)
    ->UseRealTime()
    ->Unit(benchmark::kMicrosecond);
BENCHMARK(bm_bulk_par)
    ->Arg(1024)
    ->Arg(65536)
    ->Arg(262144)
    ->UseRealTime()
    ->Unit(benchmark::kMicrosecond);
BENCHMARK(bm_bulk_chunked_par)
    ->Arg(1024)
    ->Arg(65536)
    ->Arg(262144)
    ->UseRealTime()
    ->Unit(benchmark::kMicrosecond);
BENCHMARK(bm_bulk_unchunked_par)
    ->Arg(1024)
    ->Arg(65536)
    ->Arg(262144)
    ->UseRealTime()
    ->Unit(benchmark::kMicrosecond);

BENCHMARK_MAIN();
