#include <neutron/macros.hpp>
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <array>
    #include <atomic>
    #include <cstddef>
    #include <cstdint>
    #include <cstdlib>
    #include <memory>
    #include <new>
    #include <neutron/ecs.hpp>
#endif
#include "command_allocator.hpp"
#include "require.hpp"

using namespace neutron;

namespace {
using allocator = neutron_test::command_allocator<std::byte>;

struct Position {
    using component_concept = component_tag;
    float x{ 0 };
};

using world_t = basic_world<world_descriptor_t<>>;

std::size_t count_positions(world_t& world) {
    basic_querior<std::allocator<std::byte>, with<Position&>> querior{ world };
    query<with<Position&>> qry{ querior };
    std::size_t count = 0;
    for (auto [position] : qry.get()) {
        static_cast<void>(position);
        ++count;
    }
    return count;
}

void test_apply_runs_recorded_commands() {
    world_t world;
    command_block_pool<std::allocator<std::byte>> pool;
    command_buffer<> buffer{ &pool };
    const auto entity = buffer.spawn(Position{ 1 });
    buffer.kill(entity);
    buffer.spawn(Position{ 2 });

    buffer.apply(world);

    require(count_positions(world) == 1);
}

void test_apply_leaves_the_buffer_empty() {
    world_t world;
    command_block_pool<std::allocator<std::byte>> pool;
    command_buffer<> buffer{ &pool };
    buffer.spawn(Position{});

    buffer.apply(world);
    buffer.apply(world);

    require(count_positions(world) == 1);
}

void test_blocks_are_reused_across_frames() {
    neutron_test::command_allocation_state state;
    {
        basic_world<world_descriptor_t<>, allocator> world{ allocator{
            &state } };
        command_block_pool<allocator> pool{ allocator{ &state } };
        command_buffer<allocator> buffer{ &pool, allocator{ &state } };
        require(buffer.get_allocator().state == &state);
        require(state.initial == 1);
        constexpr int commands_per_frame = 180000;
        std::array<int, 3> allocations{};
        for (int& allocated : allocations) {
            const int before = state.blocks.load();
            for (int i = 0; i < commands_per_frame; ++i) {
                buffer.kill(entity_t{});
            }
            buffer.apply(world);
            allocated = state.blocks.load() - before;
        }
        require(allocations[0] >= 2);
        require(allocations[1] == 0);
        require(allocations[2] == 0);
    }
    require(state.outstanding == 0);
}

void test_initial_storage_failure() {
    neutron_test::command_allocation_state state;
    state.fail_after = 0;
    bool caught      = false;
    ATOM_TRY {
        command_block_pool<allocator> pool{ allocator{ &state } };
        command_buffer<allocator> buffer{ &pool, allocator{ &state } };
    }
    ATOM_CATCH(const std::bad_alloc&) { caught = true; }
    require(caught);
    require(state.outstanding == 0);
}

struct alignas(256) aligned_component {
    using component_concept = component_tag;
    std::array<std::byte, 2048> bytes{};
    aligned_component()  = default;
    ~aligned_component() = default;
    aligned_component(const aligned_component&) {
        require(reinterpret_cast<std::uintptr_t>(this) % 256 == 0);
    }
    aligned_component(aligned_component&&) noexcept {
        require(reinterpret_cast<std::uintptr_t>(this) % 256 == 0);
    }
    aligned_component& operator=(const aligned_component&) = default;
    aligned_component& operator=(aligned_component&&)      = default;
};

void test_overaligned_command() {
    command_block_pool<std::allocator<std::byte>> pool;
    command_buffer<> buffer{ &pool };
    buffer.spawn(aligned_component{});
}

void test_unapplied_command_is_destroyed() {
    struct owned_component {
        using component_concept = component_tag;
        std::shared_ptr<int> value;
    };
    auto value = std::make_shared<int>(42);
    {
        command_block_pool<std::allocator<std::byte>> pool;
        command_buffer<> buffer{ &pool };
        buffer.spawn(owned_component{ value });
        require(value.use_count() == 2);
    }
    require(value.use_count() == 1);
}

void test_recording_failure_destroys_payload() {
    struct owned_component {
        using component_concept = component_tag;
        std::shared_ptr<int> value;
    };
    neutron_test::command_allocation_state state;
    auto value = std::make_shared<int>(42);
    {
        command_block_pool<allocator> pool{ allocator{ &state } };
        command_buffer<allocator> buffer{ &pool, allocator{ &state } };
        state.fail_after = 0;
        bool caught      = false;
        ATOM_TRY { buffer.spawn(owned_component{ value }); }
        ATOM_CATCH(const std::bad_alloc&) { caught = true; }
        require(caught);
        require(value.use_count() == 1);
        buffer.spawn(owned_component{ value });
        require(value.use_count() == 2);
    }
    require(value.use_count() == 1);
    require(state.outstanding == 0);
}

void test_command_list_records_into_a_command_buffer() {
    world_t world;
    command_block_pool<std::allocator<std::byte>> pool;
    command_buffer<> buffer{ &pool };
    command_list list{ buffer };

    list.spawn(Position{ 3 });
    list.spawn(Position{ 4 });

    buffer.apply(world);
    require(count_positions(world) == 2);
}

} // namespace

extern "C++" int test_ecs_core_command_buffer() {
    test_apply_runs_recorded_commands();
    test_apply_leaves_the_buffer_empty();
    test_blocks_are_reused_across_frames();
    test_command_list_records_into_a_command_buffer();
    test_initial_storage_failure();
    test_overaligned_command();
    test_unapplied_command_is_destroyed();
    test_recording_failure_destroys_payload();
    return neutron_test::result();
}
