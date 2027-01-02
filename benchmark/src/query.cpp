#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <tuple>
#include <type_traits>
#include <vector>
#include <benchmark/benchmark.h>
#include <neutecs/ecs.hpp>
#include <neutecs/execution.hpp>

using namespace neutecs;
using enum stage;

struct Position {
    using component_concept = neutecs::component_tag;
    float x{ 0.0F };
    float y{ 0.0F };
};

struct Velocity {
    using component_concept = neutecs::component_tag;
    float x{ 0.0F };
    float y{ 0.0F };
};

template <std::size_t Limit>
struct GpuPosition {
    using component_concept = neutecs::gpu_component_tag;
    float x{ 0.0F };
    float y{ 0.0F };
};

template <std::size_t Limit>
struct neutecs::contiguous_limit<GpuPosition<Limit>> {
    static constexpr auto value = Limit;
};

using query_t = query<with<Position&, const Velocity&>>;
using changed_query_t =
    query<with<Position&, const Velocity&>, changed<Position>>;
using querior_t         = query_t::manual_querior_type;
using changed_querior_t = changed_query_t::manual_querior_type;
using benchmark_slice_t = slice<Position, Velocity>;
using benchmark_view_t  = query_t::view_t;
using gpu_position_t    = GpuPosition<256>;
using gpu_query_t = query<with<const gpu_position_t&>, changed<gpu_position_t>>;

struct query_result {
    std::size_t matched = 0;
    float sum           = 0.0F;
};

static auto run_query_iteration(auto&& range) -> query_result {
    query_result result{};
    for (auto [position, velocity] : range) {
        ++result.matched;
        result.sum += position.x + velocity.y;
    }
    return result;
}

static auto run_slice_iteration(const benchmark_slice_t& slice)
    -> query_result {
    query_result result{};
    result.matched = slice.size();
    for (auto [position, velocity] : benchmark_view_t{ slice }) {
        result.sum += position.x + velocity.y;
    }
    return result;
}

static void publish(query_result result) {
    benchmark::DoNotOptimize(result.matched);
    benchmark::DoNotOptimize(result.sum);
    benchmark::ClobberMemory();
}

struct automatic_context {
    static void update(query_t query) {
        publish(run_query_iteration(query.get()));
    }
};

constexpr auto automatic_desc =
    world_desc | add_systems<update, &automatic_context::update>;

struct descriptor_context {
    static void update(changed_query_t query) {
        publish(run_query_iteration(query.get()));
    }
};

constexpr auto descriptor_changed_desc =
    world_desc | add_systems<update, &descriptor_context::update>;

struct gpu_chunk_context {
    static inline std::vector<gpu_position_t> staging;
    static inline std::size_t copied;
    static inline std::size_t interval;

    static void write(query<with<gpu_position_t&>> positions) {
        if (interval == 0) {
            return;
        }
        constexpr auto width = contiguous_limit_of<gpu_position_t>();
        for (const auto rows : positions.slices()) {
            for (std::size_t row = 0; row < rows.size();
                 row += width * interval) {
                rows.chunk<0>(row).back().x += 1.0F;
            }
        }
    }

    static void update(gpu_query_t query) {
        copied = 0;
        for (auto [row, buffers] : query.chunks()) {
            const auto positions = std::get<0>(buffers);
            std::memcpy(
                staging.data() + row, positions.data(), positions.size_bytes());
            copied += positions.size_bytes();
        }
        benchmark::ClobberMemory();
    }
};

constexpr auto gpu_chunk_desc =
    world_desc | add_systems<preupdate, &gpu_chunk_context::write> |
    add_systems<update, &gpu_chunk_context::update>;

static void BM_query_manual_call(benchmark::State& state) {
    const auto count = static_cast<std::size_t>(state.range());

    basic_world<decltype(world_desc)> world;
    world.reserve(count);
    world.template reserve<Position, Velocity>(count);
    for (std::size_t i = 0; i < count; ++i) {
        world.spawn(
            Position{ static_cast<float>(i), static_cast<float>(i + 1U) },
            Velocity{
                static_cast<float>(i + 2U),
                static_cast<float>(i + 3U),
            });
    }

    // prefetch
    querior_t querior{ world };
    query_t query{ querior };
    publish(run_query_iteration(query.get()));

    for (auto _ : state) {
        querior_t querior{ world };
        query_t query{ querior };
        publish(run_query_iteration(query.get()));
    }
}

static void BM_query_slice_raw(benchmark::State& state) {
    const auto count = static_cast<std::size_t>(state.range());

    archetype<> arche{ type_spreader<Position, Velocity>{} };
    arche.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        arche.emplace(
            static_cast<entity_t>(i + 1U),
            Position{ static_cast<float>(i), static_cast<float>(i + 1U) },
            Velocity{
                static_cast<float>(i + 2U),
                static_cast<float>(i + 3U),
            });
    }

    // prefetch
    const auto slice = slice_of<Position, Velocity>(arche);
    publish(run_slice_iteration(slice));

    for (auto _ : state) {
        const auto slice = slice_of<Position, Velocity>(arche);
        publish(run_slice_iteration(slice));
    }
}

static void BM_query_changed_call(benchmark::State& state) {
    const auto count = static_cast<std::size_t>(state.range());

    basic_world<decltype(world_desc)> world;
    world.reserve(count);
    world.template reserve<Position, Velocity>(count);
    for (std::size_t i = 0; i < count; ++i) {
        world.spawn(
            Position{ static_cast<float>(i), static_cast<float>(i + 1U) },
            Velocity{
                static_cast<float>(i + 2U),
                static_cast<float>(i + 3U),
            });
    }

    changed_querior_t warmup{ world };
    publish(run_query_iteration(changed_query_t{ warmup }.get()));
    auto& archetypes = world_accessor::archetypes(world);
    for (auto _ : state) {
        for (auto& [_, archetype] : archetypes) {
            archetype.mark_all_changed(hash_of<Position>());
        }
        const auto start = std::chrono::steady_clock::now();
        changed_querior_t querior{ world };
        changed_query_t query{ querior };
        publish(run_query_iteration(query.get()));
        state.SetIterationTime(
            std::chrono::duration<double>(
                std::chrono::steady_clock::now() - start)
                .count());
    }
}

template <bool Changed>
static void run_descriptor(benchmark::State& state) {
    const auto count = static_cast<std::size_t>(state.range());

    using environment = std::conditional_t<
        Changed,
        run_envs_for<std::allocator<std::byte>, descriptor_changed_desc>,
        run_envs_for<std::allocator<std::byte>, automatic_desc>>;
    environment env;
    auto& world = std::get<0>(env).template get<0>();
    world.reserve(count);
    world.template reserve<Position, Velocity>(count);
    for (std::size_t i = 0; i < count; ++i) {
        world.spawn(
            Position{ static_cast<float>(i), static_cast<float>(i + 1U) },
            Velocity{
                static_cast<float>(i + 2U),
                static_cast<float>(i + 3U),
            });
    }

    auto scheduler = execution::inline_scheduler{};
    this_thread::sync_wait(env.template run<update>(scheduler, {}));
    for (auto _ : state) {
        if constexpr (Changed) {
            for (auto& [key, archetype] : world_accessor::archetypes(world)) {
                archetype.mark_all_changed(hash_of<Position>());
            }
        }
        const auto start = std::chrono::steady_clock::now();
        this_thread::sync_wait(env.template run<update>(scheduler, {}));
        state.SetIterationTime(
            std::chrono::duration<double>(
                std::chrono::steady_clock::now() - start)
                .count());
    }
}

static void BM_query_descriptor_call(benchmark::State& state) {
    run_descriptor<false>(state);
}

static void BM_query_descriptor_changed_call(benchmark::State& state) {
    run_descriptor<true>(state);
}

static void BM_query_gpu_chunk_transfer(benchmark::State& state) {
    const auto count     = static_cast<std::size_t>(state.range(0));
    const auto interval  = static_cast<std::size_t>(state.range(1));
    constexpr auto width = contiguous_limit_of<gpu_position_t>();
    run_envs_for<std::allocator<std::byte>, gpu_chunk_desc> env;
    auto& world = std::get<0>(env).get<0>();
    world.reserve(count);
    world.reserve<gpu_position_t>(count);
    for (std::size_t index = 0; index < count; ++index) {
        world.spawn(
            gpu_position_t{ static_cast<float>(index),
                            static_cast<float>(index + 1U) });
    }

    auto scheduler = execution::inline_scheduler{};
    gpu_chunk_context::staging.resize(count);
    gpu_chunk_context::interval = interval;
    this_thread::sync_wait(env.run<update>(scheduler, {}));
    if (gpu_chunk_context::copied != count * sizeof(gpu_position_t)) {
        state.SkipWithError("Incomplete initial upload");
        return;
    }

    std::size_t bytes = 0;
    for (std::size_t row = 0; interval != 0 && row < count;
         row += width * interval) {
        bytes += (std::min)(width, count - row) * sizeof(gpu_position_t);
    }
    for (auto iteration : state) {
        this_thread::sync_wait(env.run<preupdate>(scheduler, {}));
        const auto start = std::chrono::steady_clock::now();
        this_thread::sync_wait(env.run<update>(scheduler, {}));
        state.SetIterationTime(
            std::chrono::duration<double>(
                std::chrono::steady_clock::now() - start)
                .count());
        if (gpu_chunk_context::copied != bytes) {
            state.SkipWithError("Incorrect incremental upload size");
            break;
        }
    }
    state.SetBytesProcessed(
        state.iterations() * static_cast<std::int64_t>(bytes));
    state.counters["bytes_per_update"] = static_cast<double>(bytes);
}

template <std::size_t Index>
struct fragment {
    using component_concept = component_tag;
};

struct sparse {
    static constexpr std::size_t step = 100;

    ATOM_ATTRS(ATOM_NODISCARD)
    bool fetch(const auto&, entity_t entity) const noexcept {
        return static_cast<std::size_t>(entity) % step == 0;
    }
};

struct pipeline_context {
    static inline std::size_t matched;

    static void write(query<with<Position&>> values) {
        for (auto [position] : values.get()) {
            position.x += 1;
        }
        benchmark::ClobberMemory();
    }

    static void write_sparse(query<with<Position&>, sparse> values) {
        for (auto [position] : values.get()) {
            position.x += 1;
        }
        benchmark::ClobberMemory();
    }

    static void transform(
        query<with<const Position&, Velocity&>, changed<Position>> values) {
        for (auto [position, velocity] : values.get()) {
            velocity.x = position.x;
        }
        benchmark::ClobberMemory();
    }

    static void
        observe(query<with<const Position&>, changed<Position>> values) {
        matched = 0;
        for (auto [position] : values.get()) {
            auto value = position.x;
            benchmark::DoNotOptimize(value);
            ++matched;
        }
    }

    static void upload(query<with<const Velocity&>, changed<Velocity>> values) {
        matched = 0;
        for (auto [velocity] : values.get()) {
            auto value = velocity.x;
            benchmark::DoNotOptimize(value);
            ++matched;
        }
    }
};

constexpr auto write_desc =
    world_desc | add_systems<update, &pipeline_context::write>;
constexpr auto unrelated_desc =
    write_desc | add_systems<postupdate, &pipeline_context::upload>;
constexpr auto tracked_desc =
    write_desc | add_systems<postupdate, &pipeline_context::observe>;
constexpr auto multiple_desc =
    tracked_desc | add_systems<preupdate, &pipeline_context::upload>;
constexpr auto sparse_desc =
    world_desc | add_systems<preupdate, &pipeline_context::write_sparse> |
    add_systems<update, &pipeline_context::observe>;
constexpr auto chain_desc =
    world_desc | add_systems<preupdate, &pipeline_context::write_sparse> |
    add_systems<update, &pipeline_context::transform> |
    add_systems<postupdate, &pipeline_context::upload>;

template <
    auto Descriptor, bool Sparse = false, bool Chain = false,
    bool Fragmented = false>
static void measure_updates(benchmark::State& state) {
    const auto count = static_cast<std::size_t>(state.range());
    run_envs_for<std::allocator<std::byte>, Descriptor> env;
    auto& world = std::get<0>(env).template get<0>();
    world.reserve(count);
    if constexpr (Fragmented) {
        [&]<std::size_t... Indices>(std::index_sequence<Indices...>) {
            for (std::size_t index = 0; index < count / sizeof...(Indices);
                 ++index) {
                (world.spawn(Position{}, Velocity{}, fragment<Indices>{}), ...);
            }
        }(std::make_index_sequence<64>{});
    } else {
        world.template reserve<Position, Velocity>(count);
        for (std::size_t index = 0; index < count; ++index) {
            world.spawn(Position{}, Velocity{});
        }
    }
    auto scheduler = execution::inline_scheduler{};
    auto run       = [&]<stage Stage> {
        this_thread::sync_wait(env.template run<Stage>(scheduler, {}));
    };
    run.template operator()<update>();
    if constexpr (Chain) {
        run.template operator()<postupdate>();
    }
    for (auto iteration : state) {
        static_cast<void>(iteration);
        if constexpr (Sparse) {
            run.template operator()<preupdate>();
        }
        const auto start = std::chrono::steady_clock::now();
        if constexpr (Chain) {
            run.template operator()<preupdate>();
        }
        run.template operator()<update>();
        if constexpr (Chain) {
            run.template operator()<postupdate>();
        }
        state.SetIterationTime(
            std::chrono::duration<double>(
                std::chrono::steady_clock::now() - start)
                .count());
        if constexpr (Sparse || Chain) {
            if (pipeline_context::matched != count / sparse::step) {
                state.SkipWithError("Unexpected sparse update count");
                break;
            }
        }
    }
}

static void BM_query_write(benchmark::State& state) {
    measure_updates<write_desc>(state);
}
static void BM_query_write_unrelated(benchmark::State& state) {
    measure_updates<unrelated_desc>(state);
}
static void BM_query_write_tracked(benchmark::State& state) {
    measure_updates<tracked_desc>(state);
}
static void BM_query_write_multiple(benchmark::State& state) {
    measure_updates<multiple_desc>(state);
}
static void BM_query_write_fragmented(benchmark::State& state) {
    measure_updates<write_desc, false, false, true>(state);
}
static void BM_query_write_fragmented_tracked(benchmark::State& state) {
    measure_updates<tracked_desc, false, false, true>(state);
}
static void BM_query_cpu_sparse(benchmark::State& state) {
    measure_updates<sparse_desc, true>(state);
}
static void BM_query_chain(benchmark::State& state) {
    measure_updates<chain_desc, false, true>(state);
}

BENCHMARK(BM_query_manual_call)
    ->Unit(benchmark::kMicrosecond)
    ->RangeMultiplier(2)
    ->Range(1, 1U << 20U);

BENCHMARK(BM_query_slice_raw)
    ->Unit(benchmark::kMicrosecond)
    ->RangeMultiplier(2)
    ->Range(1, 1U << 20U);

BENCHMARK(BM_query_changed_call)
    ->Unit(benchmark::kMicrosecond)
    ->UseManualTime()
    ->RangeMultiplier(2)
    ->Range(1, 1U << 20U);

BENCHMARK(BM_query_descriptor_call)
    ->Unit(benchmark::kMicrosecond)
    ->UseManualTime()
    ->RangeMultiplier(2)
    ->Range(1, 1U << 20U);

BENCHMARK(BM_query_descriptor_changed_call)
    ->Unit(benchmark::kMicrosecond)
    ->UseManualTime()
    ->RangeMultiplier(2)
    ->Range(1, 1U << 20U);

BENCHMARK(BM_query_gpu_chunk_transfer)
    ->Unit(benchmark::kMicrosecond)
    ->UseManualTime()
    ->ArgsProduct(
        {
            { 16384, 262144, 262147 },
            { 0, 100, 16, 1 }
});

BENCHMARK(BM_query_write)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(16384)
    ->Arg(262144);
BENCHMARK(BM_query_write_unrelated)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(16384)
    ->Arg(262144);
BENCHMARK(BM_query_write_tracked)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(16384)
    ->Arg(262144);
BENCHMARK(BM_query_write_multiple)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(16384)
    ->Arg(262144);
BENCHMARK(BM_query_write_fragmented)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(1024);
BENCHMARK(BM_query_write_fragmented_tracked)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(1024);
BENCHMARK(BM_query_cpu_sparse)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(16384)
    ->Arg(262144);
BENCHMARK(BM_query_chain)
    ->UseManualTime()
    ->Unit(benchmark::kMicrosecond)
    ->Arg(16384)
    ->Arg(262144);

BENCHMARK_MAIN();
