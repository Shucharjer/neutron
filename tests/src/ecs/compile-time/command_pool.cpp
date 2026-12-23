// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <cstddef>
    #include <limits>
    #include <stdexcept>
    #include <type_traits>
    #include <neutron/detail/ecs/compile-time/task_plan.hpp>
    #include <neutron/ecs.hpp>
#endif
#include "command_allocator.hpp"
#include "require.hpp"

using namespace neutron;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

static void noop() {}
void record_a(command_list) {}
void record_b(command_list) {}
void record_c(command_list) {}

template <auto Desc>
constexpr std::size_t buffers_of =
    internal::world_command_buffers<std::remove_cvref_t<decltype(Desc)>>();

// Without systems taking a command_list, no buffer is needed.
constexpr auto no_lists = world_desc | add_systems<update, &noop>;
static_assert(buffers_of<no_lists> == 0);

// Each system of a stage has a buffer of its own.
constexpr auto two = world_desc | add_systems<update, &record_a, &record_b>;
static_assert(buffers_of<two> == 2);

// Ordering does not share a buffer: they are held until the flush point.
constexpr auto ordered =
    world_desc |
    add_systems<update, &record_a, { &record_b, after<&record_a> }>;
static_assert(buffers_of<ordered> == 2);

// The stages of a world run one after another: the largest one decides.
constexpr auto staged = world_desc |
                        add_systems<startup, &record_a, &record_b, &record_c> |
                        add_systems<update, &record_a>;
static_assert(buffers_of<staged> == 3);

constexpr auto fixed_parallel =
    world_desc |
    add_systems<update, { &record_a, invoke_parallel<4> }, &record_b>;
static_assert(buffers_of<fixed_parallel> == 5);

constexpr auto dynamic_parallel =
    world_desc | add_systems<
                     update, { &record_a, invoke_parallel<> },
                     { &record_b, invoke_parallel<> }, &record_c>;
using dynamic_descriptor = std::remove_cvref_t<decltype(dynamic_parallel)>;
static_assert(internal::world_command_buffers<dynamic_descriptor>(3) == 7);

constexpr auto crossing_stages =
    world_desc | add_systems<startup, { &record_a, invoke_parallel<8> }> |
    add_systems<update, { &record_b, invoke_parallel<> }, &record_c>;
using crossing_descriptor = std::remove_cvref_t<decltype(crossing_stages)>;
static_assert(internal::world_command_buffers<crossing_descriptor>(2) == 8);
static_assert(internal::world_command_buffers<crossing_descriptor>(9) == 10);

constexpr auto no_parallel_lists =
    world_desc | add_systems<update, { &noop, invoke_parallel<> }>;
static_assert(buffers_of<no_parallel_lists> == 0);

static_assert(internal::dynamic_command_buffers<dynamic_descriptor>);
static_assert(!internal::dynamic_command_buffers<decltype(fixed_parallel)>);
static_assert(internal::world_command_buffers<dynamic_descriptor>(0) == 3);

constexpr auto empty_world = world_desc;
static_assert(buffers_of<empty_world> == 0);
constexpr auto repeated_param =
    world_desc | add_systems<
                     update, { +[](command_list, command_list) {
                              },
                               invoke_parallel<4> }>;
static_assert(buffers_of<repeated_param> == 4);

void test_runtime_count_and_overflow() {
    std::size_t parallelism = 3;
    require(
        internal::world_command_buffers<dynamic_descriptor>(parallelism) == 7);
    parallelism = 9;
    require(
        internal::world_command_buffers<crossing_descriptor>(parallelism) ==
        10);
    bool overflow = false;
    ATOM_TRY {
        static_cast<void>(internal::world_command_buffers<dynamic_descriptor>(
            (std::numeric_limits<std::size_t>::max)()));
    }
    ATOM_CATCH(const std::length_error&) { overflow = true; }
    require(overflow);
}

void test_world_state_and_env_allocation() {
    using alloc = neutron_test::command_allocator<std::byte>;
    neutron_test::command_allocation_state allocations;
    {
        world_state<std::remove_cvref_t<decltype(fixed_parallel)>, alloc> state{
            alloc{ &allocations }, 3
        };
        require(allocations.initial == 5);
    }
    require(allocations.outstanding == 0);
    allocations.initial = 0;
    {
        world_state<dynamic_descriptor, alloc> state{ alloc{ &allocations },
                                                      3 };
        require(allocations.initial == 7);
    }
    require(allocations.outstanding == 0);
    allocations.initial = 0;
    {
        constexpr auto separate = dynamic_parallel | execute<individual>;
        run_envs_for<alloc, fixed_parallel, dynamic_parallel, separate> envs{
            alloc{ &allocations }, 3
        };
        require(allocations.initial == 19);
    }
    require(allocations.outstanding == 0);
}

extern "C++" int test_ecs_compile_time_command_pool() {
    test_runtime_count_and_overflow();
    test_world_state_and_env_allocation();
    return neutron_test::result();
}
