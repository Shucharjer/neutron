#include "neutecs/detail/utility/macros.hpp"
// With modules, an implementation unit of neutecs that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <atomic>
    #include <chrono>
    #include <cstdint>
    #include <stdexcept>
    #include <string_view>
    #include <thread>
    #include <utility>
    #include <vector>
    #include <neutecs/detail/ecs/runtime/runtime.hpp>
    #include <neutecs/ecs.hpp>
    #include <neutecs/execution.hpp>
#endif
#include "command_allocator.hpp"
#include "require.hpp"
#include "thread_pool.hpp"

using namespace std::chrono_literals;
using namespace neutecs;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

static_assert(scheduler_provider<thread_pool>);

namespace {
constexpr auto events_world = world_desc | execute<individual> | enable_events;
constexpr auto render_world = world_desc | enable_render;
template <auto... Worlds>
constexpr bool frame_timer = internal::_needs_frame_timer(
    std::type_identity<run_envs_for<std::allocator<std::byte>, Worlds...>>{});
static_assert(!frame_timer<events_world, render_world>);
static_assert(frame_timer<events_world, world_desc>);
static_assert(frame_timer<world_desc | enable_events | execute<tick_rate<60>>>);
} // namespace

// A system cannot stop the runtime, only the payload decides: the tests ask
// it through this flag.
std::atomic<bool> run_done = false;
void end_run() { run_done = true; }

/// Records the hooks; stops after `frames` render frames.
struct payload {
    std::thread::id main = std::this_thread::get_id();
    int frames           = 0;
    int polls            = 0;
    int begins           = 0;
    int ends             = 0;
    bool off_main        = false;

    void check_thread() {
        off_main = off_main || std::this_thread::get_id() != main;
    }

    bool poll_events() {
        check_thread();
        ++polls;
        return false;
    }

    bool is_running() {
        check_thread();
        return !run_done.load() && (frames == 0 || ends < frames);
    }

    void render_begin() {
        check_thread();
        ++begins;
    }

    void render_end() {
        check_thread();
        ++ends;
    }
};

namespace {
using counted_allocator = neutecs_test::command_allocator<std::byte>;
void record_and_stop(basic_command_list<counted_allocator>) { end_run(); }

void test_runtime_resolves_command_buffers() {
    constexpr auto dynamic =
        world_desc |
        add_systems<startup, { &record_and_stop, invoke_parallel<> }>;
    constexpr auto fixed =
        world_desc |
        add_systems<startup, { &record_and_stop, invoke_parallel<4> }>;
    using alloc = neutecs_test::command_allocator<std::byte>;
    execution::inline_scheduler scheduler;
    neutecs_test::command_allocation_state allocations;
    payload hooks;
    run_done = false;
    auto rt  = make_runtime<fixed>(scheduler, &hooks, alloc{ &allocations });
    require(rt.run() == 0);
    require(allocations.initial == 4);
    require(allocations.outstanding == 0);

    allocations.initial  = 0;
    run_done             = false;
    auto dynamic_runtime = make_runtime<dynamic>(
        execution::inline_scheduler{}, &hooks, alloc{ &allocations });
    require(dynamic_runtime.run() == 0);
    require(allocations.initial == 1);
    require(allocations.outstanding == 0);
}
} // namespace

// --- one world, stopped by a system ---

std::vector<int> lifecycle;
void on_prestartup() { lifecycle.push_back(0); }
void on_startup() { lifecycle.push_back(1); }
void on_first() { lifecycle.push_back(2); }
void on_update(local<int> frames) {
    auto& [count] = frames;
    lifecycle.push_back(3);
    if (++count == 100) {
        end_run();
    }
}
void on_postupdate() { lifecycle.push_back(4); }
void on_last() { lifecycle.push_back(5); }
void on_shutdown() { lifecycle.push_back(6); }

void test_a_world_runs_its_stages_in_order_until_stopped() {
    constexpr auto desc =
        world_desc | enable_events | add_systems<prestartup, &on_prestartup> |
        add_systems<startup, &on_startup> | add_systems<first, &on_first> |
        add_systems<update, &on_update> |
        add_systems<postupdate, &on_postupdate> | add_systems<last, &on_last> |
        add_systems<stage::shutdown, &on_shutdown>;
    thread_pool pool(2);
    payload hooks;
    auto rt  = make_runtime<desc>(pool, &hooks);
    run_done = false;

    require(rt.run() == 0);

    // The frame that ended the run still finishes.
    std::vector<int> expected{ 0, 1, 2 };
    for (int frame = 0; frame < 100; ++frame) {
        expected.push_back(3);
        expected.push_back(4);
    }
    expected.push_back(5);
    expected.push_back(6);
    require(lifecycle == expected);
    require_false(hooks.off_main);
}

// --- payload hooks ---

std::atomic<int> render_runs     = 0;
std::atomic<bool> render_on_main = false;
std::thread::id main_thread;
void render_pass() {
    ++render_runs;
    if (std::this_thread::get_id() == main_thread) {
        render_on_main = true;
    }
}
void events_pass() {}

void test_hooks_run_on_the_main_thread_around_frames() {
    constexpr auto desc = world_desc | enable_events | enable_render |
                          add_systems<events, &events_pass> |
                          add_systems<render, &render_pass>;
    thread_pool pool(2);
    payload hooks;
    hooks.frames = 50;
    run_done     = false;
    main_thread  = std::this_thread::get_id();
    auto rt      = make_runtime<desc>(pool, &hooks);

    rt.run();

    require(hooks.begins == 50);
    require(hooks.ends == 50);
    require(render_runs == 50);
    // One poll per frame, and the one that saw `is_running()` turn false
    // does not poll.
    require(hooks.polls == 50);
    require_false(hooks.off_main);
    // Systems run on the pool, not on the thread of the hooks.
    require_false(render_on_main.load());
}

// --- run_envs are not synchronized ---

constexpr int frames_ahead   = 100;
std::atomic<int> fast_frames = 0;
std::atomic<int> slow_frames = 0;
void fast_frame() {
    ++fast_frames;
    fast_frames.notify_all();
}
// Holds its frame loop until the other one is `frames_ahead` frames ahead: if
// the loops were synchronized, the test would never end (and time out).
void slow_frame() {
    ++slow_frames;
    for (int seen = fast_frames.load(); seen < frames_ahead;
         seen     = fast_frames.load()) {
        fast_frames.wait(seen);
    }
    end_run();
}

void test_run_envs_advance_independently() {
    constexpr auto fast =
        world_desc | add_systems<update, &fast_frame> | execute<individual>;
    constexpr auto slow =
        world_desc | add_systems<update, &slow_frame> | execute<individual>;
    thread_pool pool(2);
    payload hooks;
    auto rt  = make_runtime<fast, slow>(pool, &hooks);
    run_done = false;

    rt.run();

    // The payload is polled every millisecond: more frames may run.
    require(slow_frames >= 1);
    require(fast_frames >= frames_ahead);
}

// --- worlds of a group advance together ---

void count_a(global<std::atomic<int>&> frames) {
    auto& [count] = frames;
    ++count;
}
void count_b(global<std::atomic<int>&> frames) {
    auto& [count] = frames;
    if (++count >= 200) {
        end_run();
    }
}
std::atomic<int> a_stages = 0;
std::atomic<int> b_stages = 0;
void stage_a() { ++a_stages; }
void stage_b() { ++b_stages; }

void test_worlds_of_a_group_run_every_frame_together() {
    // `std::atomic` is concurrent_safe: both worlds may write it.
    constexpr auto a = world_desc | add_systems<update, &count_a> |
                       add_systems<postupdate, &stage_a>;
    constexpr auto b = world_desc | add_systems<update, &count_b> |
                       add_systems<postupdate, &stage_b>;
    thread_pool pool(4);
    payload hooks;
    auto rt = make_runtime<a, b>(pool, &hooks);
    // `global<std::atomic<int>&>` is process-wide and also used by run_env.
    std::get<0>(global<std::atomic<int>&>{})
        .store(0, std::memory_order_relaxed);
    a_stages.store(0, std::memory_order_relaxed);
    b_stages.store(0, std::memory_order_relaxed);
    run_done = false;

    rt.run();

    require(a_stages == b_stages);
    require(a_stages >= 100);
}

// --- a failure stops everything and is rethrown ---

std::atomic<int> failing_frames   = 0;
std::atomic<int> after_failure    = 0;
std::atomic<int> failing_shutdown = 0;
std::atomic<int> other_shutdown   = 0;
void fail_at_frame_3() {
    if (++failing_frames == 3) {
        throw std::runtime_error("frame 3");
    }
}
void after_failing() { ++after_failure; }
void failing_world_shutdown() { ++failing_shutdown; }
void other_frame() {}
void other_world_shutdown() { ++other_shutdown; }

void test_a_failure_stops_every_loop_and_is_rethrown() {
    constexpr auto failing =
        world_desc | execute<individual> |
        add_systems<update, &fail_at_frame_3> |
        add_systems<postupdate, &after_failing> |
        add_systems<stage::shutdown, &failing_world_shutdown>;
    constexpr auto other = world_desc | add_systems<update, &other_frame> |
                           add_systems<stage::shutdown, &other_world_shutdown>;
    thread_pool pool(2);
    payload hooks;
    auto rt     = make_runtime<failing, other>(pool, &hooks);
    bool thrown = false;
    run_done    = false;

    try {
        rt.run();
    } catch (const std::runtime_error& error) {
        thrown = std::string_view{ error.what() } == "frame 3";
    }

    require(thrown);
    require(failing_frames == 3);
    // The stages after the failing one are skipped, shutdown is not.
    require(after_failure == 2);
    require(failing_shutdown == 1);
    require(other_shutdown == 1);
}

// --- an inline scheduler does not grow the stack ---

struct inline_provider {
    static auto get_scheduler() noexcept {
        return execution::inline_scheduler{};
    }
};

void inline_frame(local<int> frames) {
    auto& [count] = frames;
    if (++count == 200000) {
        end_run();
    }
}

void test_many_frames_on_an_inline_scheduler() {
    constexpr auto desc =
        world_desc | enable_events | add_systems<update, &inline_frame>;
    inline_provider provider;
    payload hooks;
    auto rt  = make_runtime<desc>(provider, &hooks);
    run_done = false;

    require(rt.run() == 0);
}

// --- run() ---

int prestartup_runs = 0;
void count_prestartup() { ++prestartup_runs; }
void stop_at_once() { end_run(); }

constexpr auto stopping_world = world_desc |
                                add_systems<prestartup, &count_prestartup> |
                                add_systems<update, &stop_at_once>;

template <typename Runtime>
concept externally_stoppable = requires(Runtime& rt) { rt.request_stop(); };

void test_payload_can_decline_the_first_frame() {
    thread_pool pool(1);
    payload hooks;
    auto rt = make_runtime<stopping_world | enable_events>(pool, &hooks);
    static_assert(!externally_stoppable<decltype(rt)>);
    prestartup_runs = 0;
    run_done        = true;

    require(rt.run() == 0);

    require(prestartup_runs == 1);
    require(hooks.polls == 0);
}

void test_run_may_only_be_called_once() {
    thread_pool pool(1);
    payload hooks;
    auto rt         = make_runtime<stopping_world>(pool, &hooks);
    prestartup_runs = 0;
    run_done        = false;
    require(rt.run() == 0);
    bool rejected = false;

    try {
        static_cast<void>(rt.run());
    } catch (const std::logic_error&) {
        rejected = true;
    }

    require(rejected);
    require(prestartup_runs == 1);
}

// --- one hop per frame ---

/// Counts the hops onto the inline scheduler.
struct runtime_scheduler {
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

    bool operator==(const runtime_scheduler&) const noexcept = default;
};

struct counting_provider {
    int count = 0;
    auto get_scheduler() noexcept { return runtime_scheduler{ &count }; }
};

constexpr int counted_frames = 10;
void chain_a() {}
void chain_b() {}
void chain_c(local<int> frames) {
    auto& [count] = frames;
    if (++count == counted_frames) {
        end_run();
    }
}

void test_a_frame_hops_onto_the_scheduler_once() {
    constexpr auto desc = world_desc | enable_events |
                          add_systems<startup, &chain_a> |
                          add_systems<
                              update, &chain_a, { &chain_b, after<&chain_a> },
                              { &chain_c, after<&chain_b> }>;
    counting_provider provider;
    payload hooks;
    auto rt  = make_runtime<desc>(provider, &hooks);
    run_done = false;

    require(rt.run() == 0);

    // `startup` hops itself; each frame hops once, then its stages start
    // inline, and the chain runs inline.
    require(provider.count == 1 + counted_frames);
}

namespace {
struct fault_scheduler {
    using scheduler_concept     = execution::scheduler_tag;
    using sender_concept        = execution::sender_tag;
    using completion_signatures = execution::completion_signatures<
        execution::set_value_t(), execution::set_stopped_t()>;
    int* calls;
    int stop_at;
    int throw_at;
    int connect_at;
    template <typename Self, typename... Env>
    static consteval auto get_completion_signatures() noexcept
        -> completion_signatures {
        return {};
    }

    auto schedule() const {
        if (++*calls == throw_at) {
            throw std::runtime_error("schedule");
        }
        return *this;
    }
    auto get_env() const noexcept { return *this; }
    auto query(execution::get_completion_scheduler_t<execution::set_value_t>)
        const noexcept {
        return *this;
    }
    static auto query(execution::get_forward_progress_guarantee_t) noexcept {
        return execution::forward_progress_guarantee::weakly_parallel;
    }
    bool operator==(const fault_scheduler&) const = default;
    template <typename Receiver>
    struct operation {
        using operation_state_concept = execution::operation_state_tag;
        bool stop;
        Receiver receiver;
        void start() & noexcept {
            if (stop) {
                execution::set_stopped(std::move(receiver));
            } else {
                execution::set_value(std::move(receiver));
            }
        }
    };
    template <typename Receiver>
    auto connect(Receiver receiver) const {
        if (*calls == connect_at) {
            throw std::runtime_error("connect");
        }
        return operation<Receiver>{ *calls == stop_at, std::move(receiver) };
    }
};

void test_scheduler_failure_cleanup() {
    static int lasts     = 0;
    static int shutdowns = 0;
    struct systems {
        static void finish() { ++lasts; }
        static void close() { ++shutdowns; }
    };
    static constexpr auto desc = world_desc | enable_events | enable_render |
                                 add_systems<render, &chain_a> |
                                 add_systems<last, &systems::finish> |
                                 add_systems<stage::shutdown, &systems::close>;
    auto check = [](int stop_at, int throw_at, int connect_at) {
        payload hooks;
        hooks.frames = 1;
        run_done     = false;
        lasts = shutdowns = 0;
        int calls         = 0;
        auto rt           = make_runtime<desc>(
            fault_scheduler{ &calls, stop_at, throw_at, connect_at }, &hooks);
        bool threw = false;
        ATOM_TRY { rt.run(); }
        ATOM_CATCH(const std::runtime_error&) { threw = true; }
        require(threw);
        require(hooks.begins == hooks.ends);
        require(lasts == (stop_at == 3 ? 0 : 1));
        require(shutdowns == 1);
    };
    check(2, 0, 0);
    check(3, 0, 0);
    check(0, 1, 0);
    check(0, 0, 1);
}

struct joining_scheduler {
    using scheduler_concept = execution::scheduler_tag;
    using sender_concept    = execution::sender_tag;
    using completion_signatures =
        execution::completion_signatures<execution::set_value_t()>;

    template <typename Self, typename... Env>
    static consteval auto get_completion_signatures() noexcept
        -> completion_signatures {
        return {};
    }

    auto schedule() const noexcept { return *this; }
    auto get_env() const noexcept { return *this; }
    auto query(execution::get_completion_scheduler_t<execution::set_value_t>)
        const noexcept {
        return *this;
    }
    static constexpr auto
        query(execution::get_forward_progress_guarantee_t) noexcept {
        return execution::forward_progress_guarantee::parallel;
    }
    bool operator==(const joining_scheduler&) const noexcept = default;

    template <typename Receiver>
    struct operation {
        using operation_state_concept = execution::operation_state_tag;
        Receiver receiver;

        void start() & noexcept {
            std::thread([this] {
                execution::set_value(std::move(receiver));
            }).join();
        }
    };

    template <typename Receiver>
    auto connect(Receiver receiver) const {
        return operation<Receiver>{ std::move(receiver) };
    }
};

internal::_frame_loop check_worker_completion() {
    const auto caller = std::this_thread::get_id();
    co_await internal::_frame_hop{ joining_scheduler{},
                                   execution::inline_scheduler{} };
    require(std::this_thread::get_id() != caller);
}
} // namespace

extern "C++" int test_ecs_runtime_runtime() {
    require(this_thread::sync_wait(check_worker_completion()));
    test_scheduler_failure_cleanup();
    test_runtime_resolves_command_buffers();
    test_a_world_runs_its_stages_in_order_until_stopped();
    test_hooks_run_on_the_main_thread_around_frames();
    test_run_envs_advance_independently();
    test_worlds_of_a_group_run_every_frame_together();
    test_a_failure_stops_every_loop_and_is_rethrown();
    test_many_frames_on_an_inline_scheduler();
    test_payload_can_decline_the_first_frame();
    test_run_may_only_be_called_once();
    test_a_frame_hops_onto_the_scheduler_once();
    return neutecs_test::result();
}
