#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>
#include <neutecs/lockfree.hpp>

using neutecs::intrusive_lifo_queue;

namespace {

struct alignas(8) bench_node {
    std::atomic<bench_node*> next{ nullptr };
    std::uint64_t payload = 0;
};

void bm_intrusive_lifo_push_pop_back(benchmark::State& state) {
    intrusive_lifo_queue<&bench_node::next> queue;
    bench_node node;

    for (auto _ : state) {
        queue.push_back(&node);
        bench_node* popped = queue.pop_back();
        benchmark::DoNotOptimize(popped);
    }

    state.SetItemsProcessed(state.iterations());
}

void bm_intrusive_lifo_push_pop_front(benchmark::State& state) {
    intrusive_lifo_queue<&bench_node::next> queue;
    constexpr std::size_t batch = 64;
    std::array<bench_node, batch> nodes;

    for (auto _ : state) {
        for (std::size_t i = 0; i < batch; ++i) {
            queue.push_back(&nodes[i]);
        }
        for (std::size_t i = 0; i < batch; ++i) {
            bench_node* popped = queue.pop_front();
            benchmark::DoNotOptimize(popped);
        }
    }

    state.SetItemsProcessed(
        state.iterations() * static_cast<std::int64_t>(batch));
}

void bm_intrusive_lifo_mpmc(benchmark::State& state) {
    static intrusive_lifo_queue<&bench_node::next> queue;
    static std::array<bench_node, 64> nodes;
    bench_node* cur = &nodes[static_cast<std::size_t>(state.thread_index())];

    for (auto _ : state) {
        queue.push_back(cur);
        while ((cur = queue.pop_back()) == nullptr) {}
        benchmark::DoNotOptimize(cur);
    }

    state.SetItemsProcessed(state.iterations());
}

} // namespace

BENCHMARK(bm_intrusive_lifo_push_pop_back)->Unit(benchmark::kNanosecond);
BENCHMARK(bm_intrusive_lifo_push_pop_front)->Unit(benchmark::kNanosecond);
BENCHMARK(bm_intrusive_lifo_mpmc)
    ->Threads(2)
    ->Threads(4)
    ->Threads(8)
    ->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
