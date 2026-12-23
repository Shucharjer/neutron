#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <cstddef>
    #include <exception>
    #include <memory>
    #include <stdexcept>
    #include <type_traits>
    #include <neutron/ecs.hpp>
    #include <neutron/execution.hpp>
#endif
#include "require.hpp"

using namespace neutron;
using alloc_t = std::allocator<std::byte>;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

static_assert(std::is_nothrow_copy_constructible_v<stop_request>);

int dependents_ran    = 0;
int grandchildren_ran = 0;
int unrelated_ran     = 0;
int later_stage_ran   = 0;

void ask_to_stop(stop_request stop) { stop.request_stop(); }
void ask_the_first_time(stop_request stop, local<int> runs) {
    auto& [count] = runs;
    if (count++ == 0) {
        stop.request_stop();
    }
}
void dependent() { ++dependents_ran; }
void grandchild() { ++grandchildren_ran; }
void unrelated() { ++unrelated_ran; }
void next_stage() { ++later_stage_ran; }
void look(stop_request stop) { static_cast<void>(stop.stop_requested()); }

void reset_counters() {
    dependents_ran    = 0;
    grandchildren_ran = 0;
    unrelated_ran     = 0;
    later_stage_ran   = 0;
}

void test_a_request_cancels_the_systems_depending_on_it() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, &ask_to_stop,
                         { &dependent, after<&ask_to_stop> }, &unrelated>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();

    // Cancelling is not an error: the stage completes with a value.
    require(
        this_thread::sync_wait(
            envs.run<update>(execution::inline_scheduler{}, {})));

    require(dependents_ran == 0);
}

void test_systems_not_depending_on_it_still_run() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, &ask_to_stop,
                         { &dependent, after<&ask_to_stop> }, &unrelated>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();

    this_thread::sync_wait(envs.run<update>(execution::inline_scheduler{}, {}));

    require(unrelated_ran == 1);
}

void test_the_cancellation_reaches_indirect_dependents() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &ask_to_stop, { &dependent, after<&ask_to_stop> },
            { &grandchild, after<&dependent> }>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();

    this_thread::sync_wait(envs.run<update>(execution::inline_scheduler{}, {}));

    require(grandchildren_ran == 0);
}

void test_later_stages_are_not_cancelled() {
    constexpr auto desc = world_desc | add_systems<update, &ask_to_stop> |
                          add_systems<postupdate, &next_stage>;
    run_envs_for<alloc_t, desc> envs;
    auto scheduler = execution::inline_scheduler{};
    reset_counters();

    this_thread::sync_wait(envs.run<update>(scheduler, {}));
    this_thread::sync_wait(envs.run<postupdate>(scheduler, {}));

    require(later_stage_ran == 1);
}

void test_a_request_does_not_outlive_its_run() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, &ask_the_first_time,
                         { &dependent, after<&ask_the_first_time> }>;
    run_envs_for<alloc_t, desc> envs;
    auto scheduler = execution::inline_scheduler{};
    reset_counters();

    this_thread::sync_wait(envs.run<update>(scheduler, {}));
    require(dependents_ran == 0);

    this_thread::sync_wait(envs.run<update>(scheduler, {}));
    require(dependents_ran == 1);
}

void test_systems_may_share_it_unordered() {
    // It belongs to the system: not a conflict.
    constexpr auto desc = world_desc | add_systems<update, &ask_to_stop, &look>;
    run_envs_for<alloc_t, desc> envs;

    require(
        this_thread::sync_wait(
            envs.run<update>(execution::inline_scheduler{}, {})));
}

void test_stop_selects_only_its_handler() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, &ask_the_first_time,
                         { &dependent, after<&ask_the_first_time> },
                         { &unrelated, when_stopped<&ask_the_first_time> },
                         { &grandchild, after<&unrelated> },
                         { &next_stage, when_error<&ask_the_first_time> }>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();

    require(
        this_thread::sync_wait(
            envs.run<update>(execution::inline_scheduler{})));
    require(dependents_ran == 0);
    require(unrelated_ran == 1);
    require(grandchildren_ran == 1);
    require(later_stage_ran == 0);

    require(
        this_thread::sync_wait(
            envs.run<update>(execution::inline_scheduler{})));
    require(dependents_ran == 1);
    require(unrelated_ran == 1);
    require(grandchildren_ran == 1);
    require(later_stage_ran == 0);
}

void fail_system() { throw std::runtime_error("failure"); }

bool reports_error(auto& envs) {
    bool failed = false;
    require(
        this_thread::sync_wait(
            envs.template run<update>(execution::inline_scheduler{}, {}) |
            execution::upon_error([&](const std::exception_ptr&) noexcept {
                failed = true;
            })));
    return failed;
}

void test_error_is_consumed_only_by_a_successful_handler() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, { &unrelated, when_error<&fail_system> },
                         { &grandchild, after<&unrelated> }, &fail_system,
                         { &dependent, after<&fail_system> },
                         { &next_stage, when_stopped<&fail_system> }>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();
    require_false(reports_error(envs));
    require(dependents_ran == 0);
    require(unrelated_ran == 1);
    require(grandchildren_ran == 1);
    require(later_stage_ran == 0);
}

void test_a_skipped_system_does_not_trigger_handlers() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &ask_to_stop, { &dependent, after<&ask_to_stop> },
            { &grandchild, when_stopped<&dependent> },
            { &unrelated, when_error<&dependent> }>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();
    require(
        this_thread::sync_wait(
            envs.run<update>(execution::inline_scheduler{})));
    require(dependents_ran == 0);
    require(grandchildren_ran == 0);
    require(unrelated_ran == 0);
}

void test_any_stop_triggers_once() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &ask_to_stop, &ask_the_first_time,
            { &dependent, when_stopped<&ask_to_stop, &ask_the_first_time> },
            { &grandchild, when_stopped<&ask_the_first_time>,
              after<&ask_to_stop> }>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();
    for (int frame = 1; frame <= 2; ++frame) {
        require(
            this_thread::sync_wait(
                envs.run<update>(execution::inline_scheduler{})));
        require(dependents_ran == frame);
        require(grandchildren_ran == 0);
    }
}

void test_error_requires_a_handler_that_actually_runs() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &fail_system,
            { &dependent, when_error<&fail_system>, tick_rate<1> }>;
    run_envs_for<alloc_t, desc> envs;
    reset_counters();
    require_false(reports_error(envs));
    require(reports_error(envs));
    require(dependents_ran == 1);
}

void fail_handler() { throw std::logic_error("handler"); }

void test_failed_handler_reports_an_error() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &fail_system, { &fail_handler, when_error<&fail_system> }>;
    run_envs_for<alloc_t, desc> envs;
    require(reports_error(envs));
}

extern "C++" int test_ecs_params_stop_request() {
    test_a_skipped_system_does_not_trigger_handlers();
    test_any_stop_triggers_once();
    test_error_requires_a_handler_that_actually_runs();
    test_failed_handler_reports_an_error();
    test_stop_selects_only_its_handler();
    test_error_is_consumed_only_by_a_successful_handler();
    test_a_request_cancels_the_systems_depending_on_it();
    test_systems_not_depending_on_it_still_run();
    test_the_cancellation_reaches_indirect_dependents();
    test_later_stages_are_not_cancelled();
    test_a_request_does_not_outlive_its_run();
    test_systems_may_share_it_unordered();
    return neutron_test::result();
}
