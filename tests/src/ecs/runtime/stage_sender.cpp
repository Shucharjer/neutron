#include "neutron/detail/utility/macros.hpp"
// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <chrono>
    #include <cstddef>
    #include <memory>
    #include <neutron/ecs.hpp>
#endif
#include "require.hpp"

using namespace std::chrono_literals;
using namespace neutron;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

using alloc_t = std::allocator<std::byte>;

/// Wraps the inline scheduler and counts the hops onto it.
struct counting_scheduler {
    using scheduler_concept = execution::scheduler_tag;
    int* count;

    auto schedule() const noexcept {
        ++*count;
        return execution::schedule(execution::inline_scheduler{});
    }

    // beman requires the query, stdexec defaults it.
    static constexpr auto
        query(execution::get_forward_progress_guarantee_t) noexcept {
        return execution::forward_progress_guarantee::weakly_parallel;
    }

    bool operator==(const counting_scheduler&) const noexcept = default;
};

/// Runs `Stage` of `envs` at `time`; returns the hops.
template <stage Stage, typename Envs, typename Wrap>
int hops_of(Envs& envs, _time_point_t time, Wrap wrap) {
    int count = 0;
    this_thread::sync_wait(
        envs.template run<Stage>(wrap(counting_scheduler{ &count }), time));
    return count;
}

constexpr auto plain = [](counting_scheduler scheduler) {
    return scheduler;
};
constexpr auto resident = [](counting_scheduler scheduler) {
    return internal::stage_context<counting_scheduler, true>{ scheduler };
};

static_assert(
    !execution::scheduler<internal::stage_context<counting_scheduler, true>>);

int runs = 0;
void run_a() { ++runs; }
void run_b() { ++runs; }

// --- resident start ---

void test_a_resident_stage_starts_inline() {
    constexpr auto desc =
        world_desc | add_systems<update, &run_a, { &run_b, after<&run_a> }>;
    run_envs_for<alloc_t, desc> envs;
    runs = 0;

    require(hops_of<update>(envs, {}, plain) == 1);
    require(hops_of<update>(envs, {}, resident) == 0);

    require(runs == 4);
}

void test_only_the_last_world_of_a_group_starts_inline() {
    constexpr auto first  = world_desc | add_systems<update, &run_a>;
    constexpr auto second = world_desc | add_systems<update, &run_b>;
    run_envs_for<alloc_t, first, second> envs;
    runs = 0;

    // The first world would otherwise hold up the second one.
    require(hops_of<update>(envs, {}, resident) == 1);

    require(runs == 2);
}

// --- systems that are not due ---

// The systems below are chained: the stage hops once, then they run inline.

void test_a_stage_with_nothing_due_is_not_started() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, { &run_a, tick_rate<1> },
                         { &run_b, after<&run_a>, tick_rate<2> }>;
    run_envs_for<alloc_t, desc> envs;
    const auto time = _time_point_t{};
    runs            = 0;

    require(hops_of<update>(envs, time, plain) == 1);
    require(runs == 2);

    // Neither is due 100 ms later: no hop, nothing runs.
    require(hops_of<update>(envs, time + 100ms, plain) == 0);
    require(runs == 2);
}

void test_a_stage_with_an_unthrottled_system_is_started() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, { &run_a, tick_rate<1> }, { &run_b, after<&run_a> }>;
    run_envs_for<alloc_t, desc> envs;
    const auto time = _time_point_t{};
    runs            = 0;

    require(hops_of<update>(envs, time, plain) == 1);
    require(hops_of<update>(envs, time + 100ms, plain) == 1);

    require(runs == 3);
}

void test_an_individual_system_that_is_not_due_is_not_dispatched() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, &run_a,
                         { &run_b, after<&run_a>, individual, tick_rate<1> }>;
    run_envs_for<alloc_t, desc> envs;
    const auto time = _time_point_t{};
    runs            = 0;

    // The hop of the stage, then the one of `run_b`.
    require(hops_of<update>(envs, time, plain) == 2);
    require(runs == 2);

    require(hops_of<update>(envs, time + 100ms, plain) == 1);
    require(runs == 3);
}

void test_throttling_only_applies_to_high_frequency_stages() {
    constexpr auto desc =
        world_desc | add_systems<startup, { &run_a, tick_rate<1> }>;
    run_envs_for<alloc_t, desc> envs;
    runs = 0;

    require(hops_of<startup>(envs, {}, plain) == 1);
    require(hops_of<startup>(envs, {}, plain) == 1);

    require(runs == 2);
}

void test_world_clock_advances_when_no_system_is_due() {
    constexpr auto desc = world_desc | execute<tick_rate<2>> |
                          add_systems<update, { &run_a, tick_rate<1> }>;
    run_envs_for<alloc_t, desc> envs;
    const auto time = _time_point_t{};
    runs            = 0;
    require(hops_of<update>(envs, time, plain) == 1);
    require(hops_of<update>(envs, time + 750ms, plain) == 0);
    require(hops_of<update>(envs, time + 1000ms, plain) == 0);
    require(hops_of<update>(envs, time + 1250ms, plain) == 1);
    require(runs == 2);
}

extern "C++" int test_ecs_runtime_stage_sender() {
    test_world_clock_advances_when_no_system_is_due();
    test_a_resident_stage_starts_inline();
    test_only_the_last_world_of_a_group_starts_inline();
    test_a_stage_with_nothing_due_is_not_started();
    test_a_stage_with_an_unthrottled_system_is_started();
    test_an_individual_system_that_is_not_due_is_not_dispatched();
    test_throttling_only_applies_to_high_frequency_stages();
    return neutron_test::result();
}
