#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <memory>
#include <vector>
#include <benchmark/benchmark.h>
#include <neutron/detail/ecs/core/command_buffer.hpp>
#include "command_pool_variants.hpp"

namespace {
using namespace command_pool_benchmark;

template <typename Pool>
void recycle(benchmark::State& state) {
    static std::unique_ptr<Pool> pool;
    const auto bytes = static_cast<std::size_t>(state.range(0));
    const auto burst = static_cast<std::size_t>(state.range(1));
    if (state.thread_index() == 0) {
        pool = std::make_unique<Pool>();
        std::vector<std::byte*> blocks;
        for (std::size_t i = 0; i < capacity; ++i) {
            auto* p = pool->acquire();
            if (bytes != 0) {
                std::memset(p, 1, bytes);
            }
            blocks.push_back(p);
        }
        for (auto* p : blocks) {
            pool->release(p);
        }
    }
    std::array<std::byte*, 8> blocks{};
    for (auto _ : state) {
        for (std::size_t i = 0; i < burst; ++i) {
            blocks[i] = pool->acquire();
            if (bytes != 0) {
                std::memset(blocks[i], state.thread_index() + 1, bytes);
            }
            benchmark::DoNotOptimize(blocks[i]);
        }
        benchmark::ClobberMemory();
        for (std::size_t i = 0; i < burst; ++i) {
            pool->release(blocks[i]);
        }
    }
    state.SetItemsProcessed(state.iterations() * burst);
    state.counters["pool_bytes"] =
        benchmark::Counter(sizeof(Pool), benchmark::Counter::kAvgThreads);
    if (state.thread_index() == 0) {
        pool.reset();
    }
}
using selected     = neutron::command_block_pool<std::allocator<std::byte>>;
using compact      = lifo_pool<false, false>;
using padded       = lifo_pool<true, false>;
using split        = lifo_pool<false, true>;
using shared_heads = lifo_pool<false, false, false>;

void arguments(benchmark::Benchmark* b) {
    for (int bytes : { 0, 4096, 65536 }) {
        for (int burst : { 1, 8 }) {
            b->Args({ bytes, burst });
        }
    }
    b->Threads(1)->Threads(2)->Threads(8)->Threads(24)->UseRealTime();
}
BENCHMARK_TEMPLATE(recycle, selected)->Apply(arguments);
BENCHMARK_TEMPLATE(recycle, fifo_pool)->Apply(arguments);
BENCHMARK_TEMPLATE(recycle, compact)->Apply(arguments);
BENCHMARK_TEMPLATE(recycle, padded)->Apply(arguments);
BENCHMARK_TEMPLATE(recycle, split)->Apply(arguments);
BENCHMARK_TEMPLATE(recycle, shared_heads)->Apply(arguments);
} // namespace
BENCHMARK_MAIN();
