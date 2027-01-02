#include "neutecs/detail/utility/macros.hpp"
// With modules, an implementation unit of neutecs that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <atomic>
    #include <cstddef>
    #include <memory>
    #include <tuple>
    #include <type_traits>
    #include <neutecs/ecs.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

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

struct score_writer {};

namespace neutecs {
template <>
struct param_spec<score_writer> :
    param_spec_base<
        false,
        data_access<access_domain::resource, request_accessibility<score&>>> {};
} // namespace neutecs

/// Synchronizes itself, so systems may write it at the same time.
struct counter {
    std::atomic<int> value = 0;
};

namespace neutecs {
template <>
constexpr bool as_concurrent_safe<counter> = true;
} // namespace neutecs

struct safe_component {
    using component_concept = component_tag;
    int value{};
};
template <>
inline constexpr bool neutecs::as_concurrent_safe<safe_component> = true;
void update_safe(query<with<safe_component&>>) {}
void update_safe_other(query<with<safe_component&>>) {}
void read_safe_changes(query<changed<safe_component>>) {}
void read_safe_changes_other(query<changed<safe_component>>) {}
void watch_position(query<with<const position&>, changed<position>>) {}
void write_score(res<score&>) {}
void read_score(res<score>) {}
void read_const_score(res<const score>) {}
void move(query<with<position&>>) {}
void look(query<with<const position&>>) {}
void move_bundle(query<with<bundle<position&>>>) {}
void write_global(global<int&>) {}
void read_global(global<const int>) {}
void count(global<counter&>) {}
void spawn(commands) {}
void record(command_list) {}
void stop(stop_request) {}
void own_state(local<int>) {}
void write_custom_score(score_writer) {}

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

static_assert(
    has_conflict<world_desc | add_systems<update, &move_bundle, &look>>);
static_assert(
    has_conflict<
        world_desc | add_systems<update, &write_custom_score, &read_score>>);
static_assert(!has_conflict<
              world_desc | add_systems<update, &write_custom_score, &look>>);
static_assert(!has_conflict<
              world_desc | add_systems<
                               update, &write_custom_score,
                               { &read_score, after<&write_custom_score> }>>);

static_assert(
    !has_conflict<world_desc | add_systems<update, &watch_position, &look>>);
static_assert(
    !has_conflict<
        world_desc | add_systems<update, &update_safe, &update_safe_other>>);
static_assert(
    !has_conflict<
        world_desc |
        add_systems<update, &read_safe_changes, &read_safe_changes_other>>);
static_assert(
    has_conflict<
        world_desc | add_systems<update, &update_safe, &read_safe_changes>>);

// What a system accesses.
using write_access = system_traits<decltype(system_spec{ &write_score })>;
static_assert(write_access::count == 1);
static_assert(
    type_list_element_t<0, write_access::accesses>::ability ==
    accessibility::write);
static_assert(!write_access::exclusive);
static_assert(
    type_list_element_t<
        0, system_traits<decltype(system_spec{ &read_score })>::accesses>::
        ability == accessibility::read);
static_assert(
    type_list_element_t<
        0, system_traits<decltype(system_spec{
               &read_const_score })>::accesses>::ability ==
    accessibility::read);
static_assert(system_traits<decltype(system_spec{ &spawn })>::exclusive);
static_assert(
    system_traits<decltype(system_spec{ &record })>::use_command_list);
static_assert(!system_traits<decltype(system_spec{ &record })>::exclusive);
static_assert(system_traits<decltype(system_spec{ &stop })>::count == 0);
static_assert(system_traits<decltype(system_spec{ &own_state })>::count == 0);
static_assert(concurrent_safe<std::atomic<int>>);
static_assert(concurrent_safe<counter&>);
static_assert(!concurrent_safe<score>);

// `request_accessibility` writes exactly where `storage_ref_t` is non-const.
template <typename Ty>
constexpr bool access_matches_storage_ref =
    (request_accessibility<Ty>::ability == accessibility::write) ==
    !std::is_const_v<std::remove_reference_t<storage_ref_t<Ty>>>;
static_assert(access_matches_storage_ref<score>);
static_assert(access_matches_storage_ref<const score>);
static_assert(access_matches_storage_ref<const score&>);
static_assert(access_matches_storage_ref<score&>);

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
    internal::cross_world_conflict<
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

extern "C++" int test_ecs_compile_time_conflict() {
    test_worlds_without_conflicts_run_together();
    return neutecs_test::result();
}
