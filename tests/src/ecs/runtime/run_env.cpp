#include "neutron/detail/utility/macros.hpp"
// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <array>
    #include <atomic>
    #include <chrono>
    #include <cstddef>
    #include <cstdint>
    #include <exception>
    #include <latch>
    #include <memory>
    #include <stdexcept>
    #include <thread>
    #include <tuple>
    #include <type_traits>
    #include <utility>
    #include <vector>
    #include <neutron/ecs.hpp>
    #include <neutron/metafn.hpp>
    #include "neutron/print.hpp"
#endif
#include "require.hpp"
#include "thread_pool.hpp"

using namespace neutron;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

// Only the per-frame stages are high frequency.
static_assert(!is_hifreq_stage(startup));
static_assert(!is_hifreq_stage(first));
static_assert(!is_hifreq_stage(stage::shutdown));
static_assert(is_hifreq_stage(events));
static_assert(is_hifreq_stage(render));

using alloc_t = std::allocator<std::byte>;

void tick(global<std::uint32_t&> glob) {
    auto& [count] = glob;
    ++count;
}

void println_ticks(global<std::uint32_t> glob) {
    auto& [count] = glob;
    println("ticks: {}", count);
}

constexpr auto main_world = world_desc | add_systems<preupdate, &tick> |
                            add_systems<stage::shutdown, &println_ticks>;

void idle() {}

void test_each_world_gets_a_run_env() {
    constexpr auto idvj_world = world_desc | add_systems<preupdate, &idle> |
                                execute<individual, tick_rate<128>>;

    using run_envs = run_envs_for<alloc_t, main_world, idvj_world>;
    static_assert(std::tuple_size_v<run_envs> == 2);
    static_assert(run_env<std::tuple_element_t<0, run_envs>>);
    static_assert(run_env<std::tuple_element_t<1, run_envs>>);
}

int executions = 0;

void count_execution() { ++executions; }

void test_run_returns_a_lazy_sender() {
    constexpr auto desc = world_desc | add_systems<update, &count_execution>;
    run_envs_for<alloc_t, desc> envs;
    auto sender =
        envs.run<update>(execution::inline_scheduler{}, _time_point_t{});
    static_assert(execution::sender<decltype(sender)>);
    require(executions == 0);

    auto result = this_thread::sync_wait(std::move(sender));

    require(result.has_value());
    require(executions == 1);
}

std::vector<int> order;
void root_task() { order.push_back(1); }
void middle_task() { order.push_back(2); }
void leaf_task() { order.push_back(3); }

void test_systems_run_in_dependency_order() {
    constexpr auto desc =
        world_desc | add_systems<
                         update, { &leaf_task, after<&middle_task> },
                         { &root_task, before<&middle_task, &middle_task> },
                         { &middle_task, after<&root_task> }>;
    constexpr auto graph =
        graph_builder<decltype(get_systems<update>(desc))>::build();
    // graph[i] lists the predecessors of system i; the repeated root ->
    // middle constraint yields a single edge.
    static_assert(graph[0].size() == 1);
    static_assert(graph[0][0] == 2);
    static_assert(graph[2].size() == 1);
    static_assert(graph[2][0] == 1);
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);

    this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {}));

    require(order == std::vector{ 1, 2, 3 });
}

void test_dependencies_may_reference_systems_of_other_fragments() {
    // A library provides the frame of a stage; users insert systems into it
    // from separate `add_systems` fragments.
    constexpr auto base =
        world_desc | add_systems<update, &root_task> |
        add_systems<update, { &leaf_task, after<&root_task> }>;
    constexpr auto desc =
        base |
        add_systems<
            update, { &middle_task, after<&root_task>, before<&leaf_task> }>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);
    order.clear();

    this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {}));

    require(order == std::vector{ 1, 2, 3 });
}

int fast_count    = 0;
int slow_count    = 0;
int pre_count     = 0;
int startup_count = 0;
void fast_task() { ++fast_count; }
void slow_task() { ++slow_count; }
void pre_task() { ++pre_count; }
void startup_task() { ++startup_count; }

void test_tick_rates_throttle_update_but_not_other_stages() {
    using namespace std::chrono_literals;
    constexpr auto desc = world_desc | execute<tick_rate<10>> |
                          add_systems<startup, &startup_task> |
                          add_systems<preupdate, &pre_task> |
                          add_systems<
                              update, { &fast_task, after<&slow_task> },
                              { &slow_task, tick_rate<2> }>;
    run_envs_for<alloc_t, desc> envs;
    auto scheduler = execution::inline_scheduler{};
    auto time      = _time_point_t{};
    // A sender that is never started runs nothing.
    [[maybe_unused]] auto abandoned = envs.run<update>(scheduler, time);
    require(fast_count == 0);
    require(slow_count == 0);

    this_thread::sync_wait(envs.run<preupdate>(scheduler, time));
    this_thread::sync_wait(envs.run<update>(scheduler, time));
    require(pre_count == 1);
    require(fast_count == 1);
    require(slow_count == 1);

    // 10 Hz world: 99 ms is too early, 100 ms is the next tick.
    this_thread::sync_wait(envs.run<update>(scheduler, time + 99ms));
    require(fast_count == 1);
    require(slow_count == 1);

    this_thread::sync_wait(envs.run<update>(scheduler, time + 100ms));
    require(fast_count == 2);
    require(slow_count == 1);

    // The 2 Hz system is due again after 500 ms.
    this_thread::sync_wait(envs.run<update>(scheduler, time + 500ms));
    require(fast_count == 3);
    require(slow_count == 2);

    // Startup is not throttled by the tick rate.
    this_thread::sync_wait(envs.run<startup>(scheduler, time));
    this_thread::sync_wait(envs.run<startup>(scheduler, time));
    require(startup_count == 2);
}

int local_count = 0;
void local_task(local<int> state) {
    auto& [count] = state;
    local_count   = ++count;
}

void test_local_and_global_parameters_persist_between_runs() {
    constexpr auto desc = world_desc | add_systems<update, &local_task, &tick>;
    run_envs_for<alloc_t, desc> envs;
    auto scheduler = execution::inline_scheduler{};

    this_thread::sync_wait(envs.run<update>(scheduler, {}));
    this_thread::sync_wait(envs.run<update>(scheduler, {}));

    require(local_count == 2);
    require(std::get<0>(global<std::uint32_t>{}) == 2);
}

struct test_resource {
    using resource_concept = resource_tag;
    int value              = 0;
};

int parameter_result = 0;

int startup_parameters(
    local<int> state, res<test_resource&> resources) noexcept {
    auto& [count]    = state;
    auto& [resource] = resources;
    parameter_result = ++count + ++resource.value;
    return parameter_result;
}

static_assert(system_spec_matches<
              &startup_parameters,
              static_cast<int (*)(local<int>, res<test_resource&>)>(
                  &startup_parameters)>());

void read_resource(res<const test_resource> resources) {
    auto& [resource] = resources;
    require(resource.value == 2);
}

void test_startup_systems_share_locals_and_resources_with_world() {
    constexpr auto desc = world_desc |
                          add_systems<startup, &startup_parameters> |
                          add_systems<stage::shutdown, &read_resource>;
    run_envs_for<alloc_t, desc> world;
    auto scheduler = execution::inline_scheduler{};

    this_thread::sync_wait(world.run<startup>(scheduler, {}));
    this_thread::sync_wait(world.run<startup>(scheduler, {}));

    // Second run: local 2 + resource 2.
    require(parameter_result == 4);
    // Shutdown runs read_resource, which checks the resource.
    this_thread::sync_wait(world.run<stage::shutdown>(scheduler, {}));
}

void test_run_with_no_worlds_or_several_worlds() {
    constexpr auto grouped = world_desc | execute<group<1>>;
    constexpr auto single  = world_desc | execute<individual>;
    constexpr auto last    = grouped | set_identifier<"last">;
    using first_world =
        basic_world<std::remove_cv_t<decltype(grouped)>, alloc_t>;
    using last_world = basic_world<std::remove_cv_t<decltype(last)>, alloc_t>;
    using single_world =
        basic_world<std::remove_cv_t<decltype(single)>, alloc_t>;
    using expected = run_envs<
        run_env_for_group<1, first_world, last_world>,
        run_env_for_individual<single_world>,
        run_env_for_group<0, basic_world<world_descriptor_t<>, alloc_t>>,
        run_env_for_individual<single_world>>;
    static_assert(
        std::is_same_v<
            run_envs_for<alloc_t, grouped, single, world_desc, last, single>,
            expected>);

    run_envs_for<alloc_t> empty;
    auto scheduler = execution::inline_scheduler{};
    require(this_thread::sync_wait(empty.run<update>(scheduler, {})));

    constexpr auto first  = world_desc | add_systems<update, &count_execution>;
    constexpr auto second = first | set_identifier<"second">;
    constexpr auto third  = first | execute<individual>;
    run_envs_for<alloc_t, first, second, third> envs;
    auto previous = executions;

    this_thread::sync_wait(envs.run<update>(scheduler, {}));
    require(executions == previous + 3);

    // No world has shutdown systems.
    this_thread::sync_wait(envs.run<stage::shutdown>(scheduler, {}));
    require(executions == previous + 3);
}

/// Systems that must run at the same time meet here: if they do not, the
/// test never ends (and times out).
std::latch* meeting = nullptr;

std::atomic<int> completions = 0;

template <int Index>
void parallel_task() {
    meeting->arrive_and_wait();
    ++completions;
}

void join_task() { require(completions == 2); }

void test_join_waits_for_individual_and_grouped_predecessors() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &parallel_task<0>,
            { &parallel_task<1>, individual, tick_rate<1> },
            { &join_task, after<&parallel_task<0>, &parallel_task<1>> }>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);
    std::latch both{ 2 };
    meeting = &both;

    require(this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {})));

    require(completions == 2);
}

void test_dynamic_tick_rates_can_be_changed_at_runtime() {
    using namespace std::chrono_literals;
    constexpr auto desc =
        world_desc | execute<dynamic_tick_rate> |
        add_systems<
            update, { &count_execution, dynamic_tick_rate, individual }>;
    run_envs_for<alloc_t, desc> envs;
    auto& world = std::get<0>(envs).params<0>();
    world.set_tick_rate(10);
    world.set_system_tick_rate<update, &count_execution>(2);
    require(world.get_tick_rate() == 10);
    auto scheduler = execution::inline_scheduler{};
    auto time      = _time_point_t{};
    auto previous  = executions;

    // The 2 Hz system rate wins over the 10 Hz world rate.
    this_thread::sync_wait(envs.run<update>(scheduler, time));
    this_thread::sync_wait(envs.run<update>(scheduler, time + 100ms));
    require(executions == previous + 1);

    this_thread::sync_wait(envs.run<update>(scheduler, time + 500ms));
    require(executions == previous + 2);

    // A rate of 0 removes the throttle.
    world.set_tick_rate(0);
    world.set_system_tick_rate<update, &count_execution>(0);
    this_thread::sync_wait(envs.run<update>(scheduler, time + 501ms));
    require(executions == previous + 3);
}

int error_successors = 0;
void throw_task() { throw std::runtime_error("task failure"); }
void error_successor() { ++error_successors; }

void test_error_skips_successors_and_reaches_the_receiver() {
    constexpr auto desc =
        world_desc | execute<tick_rate<1>> |
        add_systems<
            update, &throw_task, { &error_successor, after<&throw_task> }>;
    run_envs_for<alloc_t, desc> envs;
    bool received = false;
    auto sender   = envs.run<update>(execution::inline_scheduler{}, {}) |
                  execution::upon_error([&received](std::exception_ptr error) {
                      require(error != nullptr);
                      received = true;
                  });

    require(this_thread::sync_wait(std::move(sender)));

    require(received);
    require(error_successors == 0);
}

void test_error_handler_joins_parallel_sources_once() {
    static std::atomic<int> completed_sources{ 0 };
    static int handled_runs = 0;
    struct systems {
        static void first_source() {
            ++completed_sources;
            throw std::runtime_error("first");
        }
        static void second_source() {
            ++completed_sources;
            if (handled_runs % 2 == 0) {
                throw std::runtime_error("second");
            }
        }
        static void handle_sources() {
            ++handled_runs;
            require(completed_sources == 2 * handled_runs);
        }
    };
    constexpr auto fragment = add_systems<
        update,
        { &systems::handle_sources,
          when_error<&systems::first_source, &systems::second_source> }>;
    static_assert(!graph_builder<
                  std::remove_cv_t<decltype(fragment)>>::references_resolved());
    constexpr auto desc = world_desc |
                          add_systems<
                              update, &systems::first_source,
                              { &systems::second_source, individual }> |
                          fragment;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);
    constexpr int frames = 60;
    for (int frame = 1; frame <= frames; ++frame) {
        require(
            this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {})));
        require(handled_runs == frame);
    }
}

void test_stop_request_cancels_the_run() {
    constexpr auto desc = world_desc | execute<tick_rate<1>> |
                          add_systems<update, &count_execution>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(1);
    execution::inplace_stop_source source;
    source.request_stop();
    auto previous = executions;
    auto sender   = execution::write_env(
        envs.run<update>(pool.get_scheduler(), {}),
        execution::prop{ execution::get_stop_token, source.get_token() });

    require_false(this_thread::sync_wait(std::move(sender)));
    require(executions == previous);

    // The stop only affects that run.
    this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {}));
    require(executions == previous + 1);
}

// --- dependency graph executor ---

void graph_a() {}
void graph_b() {}
void graph_c() {}
void graph_d() {}

// a -> {b, c(individual)} -> d
constexpr auto graph_desc =
    world_desc | add_systems<
                     update, &graph_a, { &graph_b, after<&graph_a> },
                     { &graph_c, after<&graph_a>, individual },
                     { &graph_d, after<&graph_b, &graph_c> }>;
using graph_plan =
    internal::task_plan<decltype(get_systems<update>(graph_desc))>;

static_assert(graph_plan::preds == std::array<std::uint16_t, 4>{ 0, 1, 1, 2 });
static_assert(graph_plan::root_count == 1 && graph_plan::roots[0] == 0);
static_assert(
    graph_plan::succ_offsets == std::array<std::uint16_t, 5>{ 0, 2, 3, 4, 4 });
static_assert(graph_plan::succs == std::array<std::uint16_t, 4>{ 1, 2, 3, 3 });
// a is the only root and b the first inline successor of a: both always run
// inline. c is individual; d may be readied by c, whose first inline
// successor it is, or by b, likewise: it always runs inline too.
static_assert(graph_plan::slot_count == 1);
static_assert(graph_plan::slot_of[2] == 0);
static_assert(graph_plan::slot_of[0] == graph_plan::npos);
static_assert(graph_plan::slot_of[3] == graph_plan::npos);

/// Wraps the inline scheduler and counts the dispatches.
struct environment_scheduler {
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

    bool operator==(const environment_scheduler&) const noexcept = default;
};

int count_dispatches(auto& envs) {
    int count = 0;
    this_thread::sync_wait(
        envs.template run<update>(environment_scheduler{ &count }, {}));
    return count;
}

void test_only_forks_and_individual_systems_are_dispatched() {
    // One hop onto the scheduler, then the chain runs inline.
    constexpr auto chain =
        world_desc | add_systems<
                         update, &graph_a, { &graph_b, after<&graph_a> },
                         { &graph_c, after<&graph_b> }>;
    run_envs_for<alloc_t, chain> chain_envs;
    require(count_dispatches(chain_envs) == 1);

    // Fork: one successor runs inline, the other is dispatched.
    constexpr auto fork =
        world_desc | add_systems<
                         update, &graph_a, { &graph_b, after<&graph_a> },
                         { &graph_c, after<&graph_a> }>;
    run_envs_for<alloc_t, fork> fork_envs;
    require(count_dispatches(fork_envs) == 2);

    // An individual system is dispatched even when it could run inline.
    constexpr auto alone =
        world_desc |
        add_systems<
            update, &graph_a, { &graph_b, after<&graph_a>, individual }>;
    run_envs_for<alloc_t, alone> alone_envs;
    require(count_dispatches(alone_envs) == 2);

    run_envs_for<alloc_t, graph_desc> graph_envs;
    require(count_dispatches(graph_envs) == 2);
}

std::atomic<int> met = 0;
template <int Index>
void meeting_task() {
    meeting->arrive_and_wait();
    ++met;
}

void test_independent_systems_run_in_parallel() {
    // None of them is individual, yet all three run at the same time.
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &meeting_task<0>, &meeting_task<1>, &meeting_task<2>>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(3);
    std::latch all{ 3 };
    meeting = &all;
    met     = 0;

    require(this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {})));

    require(met == 3);
}

void test_worlds_of_a_group_run_a_stage_in_parallel() {
    constexpr auto first  = world_desc | add_systems<update, &meeting_task<0>>;
    constexpr auto second = world_desc | add_systems<update, &meeting_task<1>>;
    using envs_t          = run_envs_for<alloc_t, first, second>;
    // Both worlds are in group 0: one env.
    static_assert(std::tuple_size_v<envs_t> == 1);
    envs_t envs;
    thread_pool pool(2);
    std::latch both{ 2 };
    meeting = &both;
    met     = 0;

    require(this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {})));

    require(met == 2);
}

std::atomic<int> unrelated_runs = 0;
std::atomic<int> dependent_runs = 0;
void failing_root() { throw std::runtime_error("failure"); }
void unrelated_root() { ++unrelated_runs; }
void dependent_leaf() { ++dependent_runs; }
void unrelated_leaf() { ++unrelated_runs; }

void test_error_skips_only_dependent_systems() {
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &failing_root, &unrelated_root,
            { &dependent_leaf, after<&failing_root, &unrelated_root> },
            { &unrelated_leaf, after<&unrelated_root> }>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);
    bool received = false;
    auto sender   = envs.run<update>(pool.get_scheduler(), {}) |
                  execution::upon_error([&received](std::exception_ptr error) {
                      received = error != nullptr;
                  });

    require(this_thread::sync_wait(std::move(sender)));

    require(received);
    require(dependent_runs == 0);
    require(unrelated_runs == 2);
}

std::atomic<std::uint64_t> stress_sum = 0;
template <int Index>
void stress_task() {
    stress_sum.fetch_add(Index, std::memory_order_relaxed);
}

void test_many_runs_of_a_wide_graph() {
    // a -> 6 systems (2 individual) -> join, repeated on a pool.
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &stress_task<1>,
            { &stress_task<2>, after<&stress_task<1>> },
            { &stress_task<3>, after<&stress_task<1>> },
            { &stress_task<4>, after<&stress_task<1>>, individual },
            { &stress_task<5>, after<&stress_task<1>> },
            { &stress_task<6>, after<&stress_task<1>>, individual },
            { &stress_task<7>, after<&stress_task<1>> },
            { &stress_task<8>,
              after<
                  &stress_task<2>, &stress_task<3>, &stress_task<4>,
                  &stress_task<5>, &stress_task<6>, &stress_task<7>> }>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(4);
    constexpr int runs = 2000;
    stress_sum         = 0;

    for (int run = 0; run < runs; ++run) {
        require(
            this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {})));
    }

    require(stress_sum == std::uint64_t{ runs } * 36);
}

// --- data access ---

struct mark {
    using component_concept = component_tag;
    int value               = 0;
};

struct shared_counter {
    using resource_concept = resource_tag;
    int value              = 0;
};

void spawn_marks(command_list cmds) {
    cmds.spawn(mark{ 1 });
    cmds.spawn(mark{ 2 });
}

int marks_seen = 0;
void count_marks(query<with<const mark&>> marks) {
    marks_seen = 0;
    for (auto [m] : marks.get()) {
        marks_seen += m.value;
    }
}

void test_command_lists_apply_once_the_stage_is_over() {
    // Both systems may run at the same time: the command list writes into a
    // buffer of its own, so the query does not see the new entities yet.
    constexpr auto desc = world_desc |
                          add_systems<update, &spawn_marks, &count_marks> |
                          add_systems<postupdate, &count_marks>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);

    this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {}));
    require(marks_seen == 0);

    this_thread::sync_wait(envs.run<postupdate>(pool.get_scheduler(), {}));
    require(marks_seen == 3);
}

struct mark_holder {
    using component_concept = component_tag;
    int unused              = 0;
};

entity_t anchored{};
void spawn_anchor(commands cmds) { anchored = cmds.spawn(mark_holder{}); }
void attach_mark(command_list cmds) {
    cmds.add_components(anchored, mark{ 9 });
}
void detach_mark(command_list cmds) { cmds.remove_components<mark>(anchored); }

void test_command_lists_apply_in_the_order_the_systems_run() {
    // Declared before `attach_mark` but runs after it: run one by one, the
    // mark is attached, then detached.
    constexpr auto desc =
        world_desc | add_systems<startup, &spawn_anchor> |
        add_systems<
            update, { &detach_mark, after<&attach_mark> }, &attach_mark> |
        add_systems<postupdate, &count_marks>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);

    this_thread::sync_wait(envs.run<startup>(pool.get_scheduler(), {}));
    this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {}));
    this_thread::sync_wait(envs.run<postupdate>(pool.get_scheduler(), {}));

    require(marks_seen == 0);
}

// Parallel runs end in the state of a serial one. `commands` is ordered
// with everything; the command lists of `holder_on` and `holder_off` touch
// the same entity unordered, which `flushed_at` settles.
std::vector<entity_t> marked;
void spawn_marked(commands cmds) {
    marked.clear();
    for (int i = 0; i < 8; ++i) {
        marked.push_back(cmds.spawn(mark{ i }));
    }
}
void kill_marked(commands cmds, local<int> frame) {
    auto& [index] = frame;
    cmds.kill(marked[index++]);
}
void spawn_more(command_list cmds) { cmds.spawn(mark{ 100 }); }
void double_marks(query<with<mark&>> marks) {
    for (auto [m] : marks.get()) {
        m.value *= 2;
    }
}
void holder_on(command_list cmds, local<int> frame) {
    auto& [index] = frame;
    cmds.add_components(marked[7 - index++], mark_holder{});
}
void holder_off(command_list cmds, local<int> frame) {
    auto& [index] = frame;
    cmds.remove_components<mark_holder>(marked[7 - index++]);
}
int mark_sum     = 0;
int holder_count = 0;
void summarize(
    query<with<const mark&>> marks, query<with<const mark_holder&>> holders) {
    mark_sum = holder_count = 0;
    for (auto [m] : marks.get()) {
        mark_sum += m.value;
    }
    for (auto [h] : holders.get()) {
        static_cast<void>(h);
        ++holder_count;
    }
}

template <typename Scheduler>
std::pair<int, int> run_mixed_frames(Scheduler scheduler) {
    constexpr auto desc =
        world_desc | add_systems<startup, &spawn_marked> |
        add_systems<
            update, &kill_marked, { &spawn_more, after<&kill_marked> },
            { &double_marks, after<&kill_marked> },
            { &holder_on, after<&kill_marked> },
            { &holder_off, after<&kill_marked> }> |
        add_systems<postupdate, &summarize>;
    run_envs_for<alloc_t, desc> envs;
    this_thread::sync_wait(envs.run<startup>(scheduler, {}));
    for (int frame = 0; frame < 3; ++frame) {
        this_thread::sync_wait(envs.run<update>(scheduler, {}));
    }
    this_thread::sync_wait(envs.run<postupdate>(scheduler, {}));
    return { mark_sum, holder_count };
}

void test_parallel_runs_end_like_a_serial_run() {
    const auto serial = run_mixed_frames(execution::inline_scheduler{});
    // 3 killed (0, 1, 2), the rest doubled 3 times; the spawned 100s are
    // doubled by the frames after theirs.
    require(serial.first == (3 + 4 + 5 + 6 + 7) * 8 + 100 * 4 + 100 * 2 + 100);
    thread_pool pool(4);
    for (int run = 0; run < 200; ++run) {
        require(run_mixed_frames(pool.get_scheduler()) == serial);
    }
}

// commands -> command_list -> commands on the same entity.
entity_t target{};
void spawn_target(commands cmds) { target = cmds.spawn(mark{ 1 }); }
void remove_now(commands cmds) { cmds.remove_components<mark>(target); }
void add_two_later(command_list cmds) {
    cmds.add_components(target, mark{ 2 });
}
void add_three_now(commands cmds) { cmds.add_components(target, mark{ 3 }); }

constexpr auto interleaved =
    world_desc | add_systems<startup, &spawn_target> |
    add_systems<
        update, &remove_now, { &add_two_later, after<&remove_now> },
        { &add_three_now, after<&add_two_later> }> |
    add_systems<postupdate, &count_marks>;

// The command list of `add_two_later` is applied right before `add_three_now`.
using interleaved_plan =
    internal::task_plan<decltype(get_systems<update>(interleaved))>;
static_assert(interleaved_plan::flush_point[1] == 2);
static_assert(interleaved_plan::flushed_at<2>().size() == 1);
static_assert(interleaved_plan::flushed_at<3>().size() == 0);

template <typename Scheduler>
int run_interleaved(Scheduler scheduler) {
    run_envs_for<alloc_t, interleaved> envs;
    this_thread::sync_wait(envs.run<startup>(scheduler, {}));
    this_thread::sync_wait(envs.run<update>(scheduler, {}));
    this_thread::sync_wait(envs.run<postupdate>(scheduler, {}));
    return marks_seen;
}

void test_command_lists_apply_before_the_next_commands() {
    // One by one: remove, add 2, add 3 (already there): the 2 stays.
    require(run_interleaved(execution::inline_scheduler{}) == 2);
    thread_pool pool(4);
    for (int run = 0; run < 50; ++run) {
        require(run_interleaved(pool.get_scheduler()) == 2);
    }
}

int holders_seen = 0;
void count_holders(query<with<const mark_holder&>> holders) {
    holders_seen = 0;
    for (auto [h] : holders.get()) {
        static_cast<void>(h);
        ++holders_seen;
    }
}
void hold_target(command_list cmds) {
    cmds.add_components(target, mark_holder{});
}
void kill_target(commands cmds) { cmds.kill(target); }
void kill_target_later(command_list cmds) { cmds.kill(target); }

void test_commands_for_dead_entities_are_skipped() {
    // Applied before the kill: nothing is left of the entity.
    constexpr auto then_kill =
        world_desc | add_systems<startup, &spawn_target> |
        add_systems<
            update, &hold_target, { &kill_target, after<&hold_target> }> |
        add_systems<postupdate, &count_holders>;
    run_envs_for<alloc_t, then_kill> envs;
    auto scheduler = execution::inline_scheduler{};
    this_thread::sync_wait(envs.run<startup>(scheduler, {}));
    this_thread::sync_wait(envs.run<update>(scheduler, {}));
    this_thread::sync_wait(envs.run<postupdate>(scheduler, {}));
    require(holders_seen == 0);
    require_false(std::get<0>(envs).get<0>().is_alive(target));

    // Killed by one command list, then targeted by another (applied in
    // topological order): the later commands are skipped.
    constexpr auto kill_first =
        world_desc | add_systems<startup, &spawn_target> |
        add_systems<
            update, &kill_target_later,
            { &hold_target, after<&kill_target_later> }> |
        add_systems<postupdate, &count_holders>;
    run_envs_for<alloc_t, kill_first> later;
    this_thread::sync_wait(later.run<startup>(scheduler, {}));
    this_thread::sync_wait(later.run<update>(scheduler, {}));
    this_thread::sync_wait(later.run<postupdate>(scheduler, {}));
    require(holders_seen == 0);
    require_false(std::get<0>(later).get<0>().is_alive(target));
}

void spawn_now(commands cmds) { cmds.spawn(mark{ 5 }); }

void test_commands_are_seen_by_the_systems_after_them() {
    constexpr auto desc =
        world_desc |
        add_systems<update, &spawn_now, { &count_marks, after<&spawn_now> }>;
    run_envs_for<alloc_t, desc> envs;
    thread_pool pool(2);
    marks_seen = 0;

    this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {}));

    require(marks_seen == 5);
}

void write_counter(res<shared_counter&> counter) {
    auto& [value] = counter;
    ++value.value;
}
void read_counter(res<const shared_counter>) {}
void read_counter_too(res<shared_counter>) {}
void read_counter_unordered(res<shared_counter>) {}

// `T&` writes; `T`, `const T` and `const T&` read.
static_assert(
    std::same_as<
        std::tuple_element_t<0, res<shared_counter>>, const shared_counter&>);
static_assert(std::same_as<
              std::tuple_element_t<0, res<const shared_counter>>,
              const shared_counter&>);
static_assert(std::same_as<
              std::tuple_element_t<0, res<shared_counter&>>, shared_counter&>);
static_assert(std::same_as<std::tuple_element_t<0, global<int>>, const int&>);
static_assert(std::same_as<std::tuple_element_t<0, global<int&>>, int&>);
void read_ticks(global<const std::uint32_t>) {}
void bump(global<std::atomic<int>&> value) {
    auto& [counter] = value;
    ++counter;
}
void bump_too(global<std::atomic<int>&> value) {
    auto& [counter] = value;
    ++counter;
}

void test_accesses_without_conflicts_are_accepted() {
    // Ordered writers, shared readers, concurrent-safe writers.
    constexpr auto desc =
        world_desc |
        add_systems<
            update, &write_counter, { &read_counter, after<&write_counter> },
            { &read_counter_too, after<&write_counter> }, &bump, &bump_too>;
    // Readers only: nothing to order.
    constexpr auto readers =
        world_desc |
        add_systems<
            update, &read_counter, &read_counter_too, &read_counter_unordered>;
    run_envs_for<alloc_t, desc> envs;
    run_envs_for<alloc_t, readers> reader_envs;
    thread_pool pool(2);

    require(this_thread::sync_wait(envs.run<update>(pool.get_scheduler(), {})));
    require(
        this_thread::sync_wait(
            reader_envs.run<update>(pool.get_scheduler(), {})));

    // Worlds of different run_envs may share a global they read, or one of a
    // concurrent-safe type.
    constexpr auto lhs =
        world_desc | add_systems<update, &write_counter, &read_ticks, &bump>;
    constexpr auto rhs = world_desc | add_systems<update, &read_ticks> |
                         add_systems<postupdate, &bump_too> |
                         execute<individual>;
    run_envs_for<alloc_t, lhs, rhs> separate;
    require(
        this_thread::sync_wait(separate.run<update>(pool.get_scheduler(), {})));
}

extern "C++" int test_ecs_runtime_run_env() {
    test_each_world_gets_a_run_env();
    test_run_returns_a_lazy_sender();
    test_systems_run_in_dependency_order();
    test_dependencies_may_reference_systems_of_other_fragments();
    test_tick_rates_throttle_update_but_not_other_stages();
    test_local_and_global_parameters_persist_between_runs();
    test_startup_systems_share_locals_and_resources_with_world();
    test_run_with_no_worlds_or_several_worlds();
    test_join_waits_for_individual_and_grouped_predecessors();
    test_dynamic_tick_rates_can_be_changed_at_runtime();
    test_error_skips_successors_and_reaches_the_receiver();
    test_error_handler_joins_parallel_sources_once();
    test_stop_request_cancels_the_run();
    test_only_forks_and_individual_systems_are_dispatched();
    test_independent_systems_run_in_parallel();
    test_worlds_of_a_group_run_a_stage_in_parallel();
    test_error_skips_only_dependent_systems();
    test_many_runs_of_a_wide_graph();
    test_command_lists_apply_once_the_stage_is_over();
    test_command_lists_apply_in_the_order_the_systems_run();
    test_parallel_runs_end_like_a_serial_run();
    test_command_lists_apply_before_the_next_commands();
    test_commands_for_dead_entities_are_skipped();
    test_commands_are_seen_by_the_systems_after_them();
    test_accesses_without_conflicts_are_accepted();
    return neutron_test::result();
}
