#include "neutecs/detail/utility/macros.hpp"
#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <atomic>
    #include <cstddef>
    #include <memory>
    #include <tuple>
    #include <neutecs/ecs.hpp>
    #include <neutecs/execution.hpp>
#endif
#include "require.hpp"
#include "thread_pool.hpp"

using namespace neutecs;

struct upload_position {
    using component_concept = gpu_component_tag;
    int value{};
};

template <>
struct neutecs::contiguous_limit<upload_position> {
    static constexpr std::size_t value = 4;
};

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

namespace {

using alloc_t = std::allocator<std::byte>;

struct Position {
    using component_concept = component_tag;
    float x{ 0 };
};

struct Velocity {
    using component_concept = component_tag;
    float x{ 0 };
};

int visited = 0;

void spawn_positions(commands cmds) {
    for (int i = 0; i < 4; ++i) {
        cmds.spawn(Position{ static_cast<float>(i) });
    }
}

void count_positions(query<with<Position&>> qry) {
    for (auto [position] : qry.get()) {
        static_cast<void>(position);
        ++visited;
    }
}

void test_query_parameter_sees_entities_spawned_earlier() {
    constexpr auto desc = world_desc | add_systems<startup, &spawn_positions> |
                          add_systems<update, &count_positions>;
    run_envs_for<alloc_t, desc> world;
    auto scheduler = execution::inline_scheduler{};
    visited        = 0;

    this_thread::sync_wait(world.run<startup>(scheduler, {}));
    this_thread::sync_wait(world.run<update>(scheduler, {}));

    require(visited == 4);
}

void move_positions(query<with<Position&>> qry) {
    for (auto [position] : qry.get()) {
        position.x += 10;
    }
}

float position_sum = 0;

void sum_positions(query<with<const Position&>> qry) {
    position_sum = 0;
    for (auto [position] : qry.get()) {
        position_sum += position.x;
    }
}

void test_writes_through_query_persist() {
    constexpr auto desc = world_desc | add_systems<startup, &spawn_positions> |
                          add_systems<update, &move_positions> |
                          add_systems<postupdate, &sum_positions>;
    run_envs_for<alloc_t, desc> world;
    auto scheduler = execution::inline_scheduler{};

    this_thread::sync_wait(world.run<startup>(scheduler, {}));
    this_thread::sync_wait(world.run<update>(scheduler, {}));
    this_thread::sync_wait(world.run<postupdate>(scheduler, {}));

    // 0 + 1 + 2 + 3, each moved by 10.
    require(position_sum == 46);
}

void spawn_moving(commands cmds) {
    cmds.spawn(Position{}, Velocity{});
    cmds.spawn(Position{}, Velocity{});
}

void test_archetypes_created_after_first_use_are_picked_up() {
    constexpr auto desc = world_desc | add_systems<startup, &spawn_positions> |
                          add_systems<preupdate, &spawn_moving> |
                          add_systems<update, &count_positions>;
    run_envs_for<alloc_t, desc> world;
    auto scheduler = execution::inline_scheduler{};

    this_thread::sync_wait(world.run<startup>(scheduler, {}));
    visited = 0;
    this_thread::sync_wait(world.run<update>(scheduler, {}));
    require(visited == 4);

    // preupdate creates the {Position, Velocity} archetype.
    this_thread::sync_wait(world.run<preupdate>(scheduler, {}));
    visited = 0;
    this_thread::sync_wait(world.run<update>(scheduler, {}));
    require(visited == 6);
}

void count_moving(query<with<const Position&, const Velocity&>> qry) {
    for (auto [position, velocity] : qry.get()) {
        static_cast<void>(position);
        static_cast<void>(velocity);
        ++visited;
    }
}

void test_filters_select_matching_archetypes_only() {
    constexpr auto desc = world_desc | add_systems<startup, &spawn_positions> |
                          add_systems<preupdate, &spawn_moving> |
                          add_systems<update, &count_moving>;
    run_envs_for<alloc_t, desc> world;
    auto scheduler = execution::inline_scheduler{};

    this_thread::sync_wait(world.run<startup>(scheduler, {}));
    this_thread::sync_wait(world.run<preupdate>(scheduler, {}));
    visited = 0;
    this_thread::sync_wait(world.run<update>(scheduler, {}));
    require(visited == 2);
}

std::atomic<int> parallel_visits = 0;

template <int>
void count_positions_in_parallel(query<with<const Position&>> qry) {
    for (auto [position] : qry.get()) {
        static_cast<void>(position);
        parallel_visits.fetch_add(1, std::memory_order_relaxed);
    }
}

void test_parallel_systems_share_one_cached_query() {
    constexpr auto desc =
        world_desc | add_systems<startup, &spawn_positions> |
        add_systems<
            update, system_spec{ &count_positions_in_parallel<0>, individual },
            system_spec{ &count_positions_in_parallel<1>, individual },
            system_spec{ &count_positions_in_parallel<2>, individual },
            system_spec{ &count_positions_in_parallel<3>, individual }>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool_for_test::thread_pool pool;

    this_thread::sync_wait(envs.run<startup>(pool.get_scheduler(), {}));
    // The world changed in startup: the cache is synchronized once before
    // update, then the four systems only read it.
    parallel_visits = 0;
    this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {}));
    require(parallel_visits == 16);
}

void test_query_on_empty_world_yields_nothing() {
    constexpr auto desc = world_desc | add_systems<update, &count_positions>;
    run_envs_for<alloc_t, desc> world;
    auto scheduler = execution::inline_scheduler{};
    visited        = 0;

    this_thread::sync_wait(world.run<update>(scheduler, {}));

    require(visited == 0);
}

template <int Index>
int observed_positions = 0;

template <int Index>
void observe_changes(
    query<with<const Position&>, changed<Position>> positions) {
    observed_positions<Index> = 0;
    for (auto row : positions.entities()) {
        static_cast<void>(row);
        ++observed_positions<Index>;
    }
}

void test_parallel_change_observers() {
    constexpr auto desc =
        world_desc | add_systems<startup, &spawn_positions> |
        add_systems<
            update, system_spec{ &observe_changes<0>, individual },
            system_spec{ &observe_changes<1>, individual }> |
        add_systems<postupdate, &move_positions>;
    run_envs_for<alloc_t, desc> env;
    thread_pool_for_test::thread_pool pool;
    auto scheduler = pool.get_scheduler();
    this_thread::sync_wait(env.run<startup>(scheduler, {}));
    auto check = [&](int expected) {
        this_thread::sync_wait(env.run<update>(scheduler, {}));
        require(observed_positions<0> == expected);
        require(observed_positions<1> == expected);
    };
    check(4);
    check(0);
    this_thread::sync_wait(env.run<postupdate>(scheduler, {}));
    check(4);
    check(0);
}

void change_one_position(query<with<Velocity&, Position&>> qry) {
    for (auto [entity, velocity, position] : qry.get_with_entity()) {
        velocity.x = position.x;
        ++position.x;
        break;
    }
}

void test_partial_tracking() {
    constexpr auto desc = world_desc | add_systems<startup, &spawn_moving> |
                          add_systems<update, &change_one_position> |
                          add_systems<postupdate, &observe_changes<0>>;
    run_envs_for<alloc_t, desc> env;
    auto scheduler = execution::inline_scheduler{};
    this_thread::sync_wait(env.run<startup>(scheduler, {}));
    this_thread::sync_wait(env.run<postupdate>(scheduler, {}));
    require(observed_positions<0> == 2);
    this_thread::sync_wait(env.run<update>(scheduler, {}));
    this_thread::sync_wait(env.run<postupdate>(scheduler, {}));
    require(observed_positions<0> == 1);
    this_thread::sync_wait(env.run<postupdate>(scheduler, {}));
    require(observed_positions<0> == 0);
}

int descriptor_changed_visits = 0;

void count_changed_positions(query<with<Position&>, changed<Position>> qry) {
    descriptor_changed_visits = 0;
    for (auto [position] : qry.get()) {
        static_cast<void>(position);
        ++descriptor_changed_visits;
    }
}

void test_changed_query_from_descriptor() {
    constexpr auto desc = world_desc | add_systems<startup, &spawn_positions> |
                          add_systems<update, &count_changed_positions>;
    run_envs_for<alloc_t, desc> world;
    auto scheduler = execution::inline_scheduler{};

    this_thread::sync_wait(world.run<startup>(scheduler, {}));
    this_thread::sync_wait(world.run<update>(scheduler, {}));
    require(descriptor_changed_visits == 4);

    this_thread::sync_wait(world.run<update>(scheduler, {}));
    require(descriptor_changed_visits == 0);
}

void spawn_upload_positions(commands cmds) {
    for (int index = 0; index < 10; ++index) {
        cmds.spawn(upload_position{ index });
    }
}

void write_one_chunk(query<with<upload_position&>> positions) {
    positions.slices().front().chunk<0>(6).front().value = 42;
}

std::size_t transferred = 0;
std::size_t first_row   = 0;
int uploaded_value      = 0;

void upload_chunks(
    query<with<const upload_position&>, changed<upload_position>> positions) {
    transferred = 0;
    for (const auto [offset, buffers] : positions.chunks()) {
        const auto values = std::get<0>(buffers);
        first_row         = offset;
        transferred += values.size();
        if (offset == 4 && values.size() == 4) {
            uploaded_value = values[2].value;
        }
    }
}

void test_descriptor_uploads_only_written_chunk() {
    constexpr auto desc = world_desc |
                          add_systems<startup, &spawn_upload_positions> |
                          add_systems<preupdate, &write_one_chunk> |
                          add_systems<update, &upload_chunks>;
    run_envs_for<alloc_t, desc> env;
    auto scheduler = execution::inline_scheduler{};
    this_thread::sync_wait(env.run<startup>(scheduler, {}));
    this_thread::sync_wait(env.run<update>(scheduler, {}));
    require(transferred == 10);
    this_thread::sync_wait(env.run<preupdate>(scheduler, {}));
    this_thread::sync_wait(env.run<update>(scheduler, {}));
    require(transferred == 4);
    require(first_row == 4);
    require(uploaded_value == 42);
    this_thread::sync_wait(env.run<update>(scheduler, {}));
    require(transferred == 0);
}

} // namespace

extern "C++" int test_ecs_params_construct_query() {
    test_query_parameter_sees_entities_spawned_earlier();
    test_writes_through_query_persist();
    test_archetypes_created_after_first_use_are_picked_up();
    test_filters_select_matching_archetypes_only();
    test_parallel_systems_share_one_cached_query();
    test_query_on_empty_world_yields_nothing();
    test_changed_query_from_descriptor();
    test_parallel_change_observers();
    test_partial_tracking();
    test_descriptor_uploads_only_written_chunk();
    return neutecs_test::result();
}
