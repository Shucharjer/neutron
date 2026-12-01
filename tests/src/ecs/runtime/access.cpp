#include "neutron/detail/utility/macros.hpp"
// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <atomic>
    #include <cstddef>
    #include <memory>
    #include <tuple>
    #include <type_traits>
    #include <neutron/ecs.hpp>
#endif
#include "require.hpp"

using namespace neutron;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

using alloc_t = std::allocator<std::byte>;

struct position {
    using component_concept = component_tag;
    int value               = 0;
};

struct score {
    using resource_concept = resource_tag;
    int value              = 0;
};

/// Synchronizes itself, so systems may write it at the same time.
struct counter {
    std::atomic<int> value = 0;
};

namespace neutron {
template <>
constexpr bool as_concurrent_safe<counter> = true;
} // namespace neutron

void write_score(res<score&>) {}
void read_score(res<score>) {}
void read_const_score(res<const score>) {}
void move(query<with<position&>>) {}
void look(query<with<const position&>>) {}
void write_global(global<int&>) {}
void read_global(global<const int>) {}
void count(global<counter&>) {}
void spawn(commands) {}
void record(command_list) {}
void stop(stop_request) {}
void own_state(local<int>) {}

/// The first conflict of the systems of `Stage` in `Desc`.
template <typename>
struct conflict_of;

template <stage Stage, system_spec... Specs>
struct conflict_of<_add_systems_t<Stage, Specs...>> {
    static constexpr auto value =
        internal::find_stage_conflict<Stage, Specs...>();
};

template <auto Desc, stage Stage = update>
constexpr auto stage_conflict =
    conflict_of<decltype(get_systems<Stage>(Desc))>::value;

template <auto Desc, stage Stage = update>
constexpr bool has_conflict = stage_conflict<Desc, Stage>.found();

// What a system accesses.
using write_access = internal::system_access<system_spec{ &write_score }>;
static_assert(write_access::count == 1);
static_assert(type_list_element_t<0, write_access::accesses>::write);
static_assert(!write_access::exclusive);
static_assert(
    !type_list_element_t<
        0,
        internal::system_access<system_spec{ &read_score }>::accesses>::write);
static_assert(!type_list_element_t<
              0, internal::system_access<system_spec{
                     &read_const_score }>::accesses>::write);
static_assert(internal::system_access<system_spec{ &spawn }>::exclusive);
static_assert(internal::system_access<system_spec{ &record }>::command_list);
static_assert(!internal::system_access<system_spec{ &record }>::exclusive);
static_assert(internal::system_access<system_spec{ &stop }>::count == 0);
static_assert(internal::system_access<system_spec{ &own_state }>::count == 0);
static_assert(concurrent_safe<std::atomic<int>>);
static_assert(concurrent_safe<counter&>);
static_assert(!concurrent_safe<score>);

// Systems of one stage that may run at the same time.
static_assert(
    has_conflict<world_desc | add_systems<update, &write_score, &read_score>>);
static_assert(has_conflict<world_desc | add_systems<update, &move, &look>>);
static_assert(has_conflict<
              world_desc | add_systems<update, &write_global, &read_global>>);
static_assert(has_conflict<world_desc | add_systems<update, &spawn, &stop>>);
static_assert(!has_conflict<
              world_desc |
              add_systems<
                  update, &write_score, { &read_score, after<&write_score> }>>);
static_assert(
    !has_conflict<
        world_desc | add_systems<update, &read_score, &read_const_score>>);
static_assert(!has_conflict<world_desc | add_systems<update, &count, &count>>);
static_assert(!has_conflict<
              world_desc | add_systems<update, &record, &stop, &own_state>>);
static_assert(!has_conflict<
              world_desc |
              add_systems<update, &spawn, { &write_score, after<&spawn> }>>);

// The conflict names the two systems and the access.
constexpr auto found =
    stage_conflict<world_desc | add_systems<update, &look, &read_score, &move>>;
static_assert(found.lhs == 0);
static_assert(found.rhs == 2);
static_assert(found.access == 0);
static_assert(
    stage_conflict<world_desc | add_systems<update, &spawn, &look>>.access ==
    internal::no_conflict);

// Different worlds: only globals are shared.
template <auto Lhs, stage LhsStage, auto Rhs, stage RhsStage>
constexpr bool worlds_conflict =
    internal::_cross_world_conflict<
        decltype(get_systems<LhsStage>(Lhs)),
        decltype(get_systems<RhsStage>(Rhs))>::find()
        .found();

constexpr auto writer = world_desc | add_systems<update, &write_global>;
constexpr auto reader =
    world_desc | enable_render | add_systems<render, &read_global>;
constexpr auto score_writer = world_desc | add_systems<update, &write_score>;
static_assert(worlds_conflict<writer, update, reader, render>);
static_assert(worlds_conflict<writer, update, writer, update>);
static_assert(!worlds_conflict<score_writer, update, score_writer, update>);
static_assert(!worlds_conflict<reader, render, reader, render>);

// Which stages of different worlds are checked against each other.
template <auto... Worlds>
using envs_t = run_envs_for<alloc_t, Worlds...>;

constexpr auto individual_writer = writer | execute<individual>;
constexpr auto late_writer =
    world_desc | add_systems<stage::last, &write_global>;
constexpr auto individual_late_writer = late_writer | execute<individual>;
static_assert(internal::check_runtime_conflicts(
    std::type_identity<envs_t<individual_late_writer, writer>>{}));
static_assert(
    internal::check_env_conflicts<
        internal::overlap::active_stages,
        std::tuple_element_t<0, envs_t<individual_late_writer, writer>>,
        std::tuple_element_t<1, envs_t<individual_late_writer, writer>>>());

void test_worlds_without_conflicts_run_together() {
    // A writer and a reader in different stages: not run together by
    // `run_envs`, so only a runtime would reject them.
    envs_t<individual_writer, reader> envs;
    // One writes in `last`, which the runtime does not overlap with frames.
    envs_t<individual_late_writer, writer> late;
    auto scheduler = execution::inline_scheduler{};

    require(this_thread::sync_wait(envs.run<update>(scheduler, {})));
    require(this_thread::sync_wait(late.run<update>(scheduler, {})));
}

extern "C++" int main() {
    test_worlds_without_conflicts_run_together();
    return neutron_test::result();
}
