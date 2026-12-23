#include "neutron/detail/utility/macros.hpp"
// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <array>
    #include <atomic>
    #include <chrono>
    #include <thread>
    #include <neutron/detail/ecs/runtime/timer.hpp>
    #include <neutron/execution.hpp>
#endif
#include "require.hpp"

using namespace std::chrono_literals;
using namespace neutron;
using internal::timer_context;
using timer_clock = timer_context::clock;

/// Records which sleep completed, in which order and on which thread.
struct sleep_log {
    std::atomic<int> completed = 0;
    std::array<int, 2> order{};
    std::array<std::thread::id, 2> threads{};

    /// Blocks until `count` sleeps completed; never returns otherwise.
    void wait_for(int count) {
        for (int seen = completed.load(); seen < count;
             seen     = completed.load()) {
            completed.wait(seen);
        }
    }
};

struct log_receiver {
    using receiver_concept = execution::receiver_tag;
    sleep_log* records;
    int id;

    auto get_env() const noexcept { return execution::env<>{}; }

    void set_value() && noexcept {
        const auto index      = records->completed.load();
        records->order[index] = id;
        records->threads[id]  = std::this_thread::get_id();
        records->completed.fetch_add(1);
        records->completed.notify_all();
    }
};

void test_a_passed_deadline_completes_inline() {
    timer_context timer;
    sleep_log records;
    auto op = execution::connect(
        timer.sleep_until(timer_clock::now() - 1s, {}),
        log_receiver{ &records, 0 });

    execution::start(op);

    require(records.completed == 1);
    require(records.threads[0] == std::this_thread::get_id());
}

void test_dispatch_defers_a_passed_deadline() {
    timer_context timer;
    sleep_log records;
    auto op = execution::connect(
        timer.dispatch_at(timer_clock::now() - 1s, {}),
        log_receiver{ &records, 0 });

    execution::start(op);
    records.wait_for(1);

    require(records.threads[0] != std::this_thread::get_id());
}

void test_a_sleep_completes_on_the_timer_thread_after_its_deadline() {
    timer_context timer;
    sleep_log records;
    const auto deadline = timer_clock::now() + 1ms;
    auto op             = execution::connect(
        timer.sleep_until(deadline, {}), log_receiver{ &records, 0 });

    execution::start(op);
    records.wait_for(1);

    require(timer_clock::now() >= deadline);
    require(records.threads[0] != std::this_thread::get_id());
}

void test_sleeps_complete_in_deadline_order() {
    timer_context timer;
    sleep_log records;
    // Wide enough for both sleeps to start before either deadline.
    const auto now = timer_clock::now();
    auto later     = execution::connect(
        timer.sleep_until(now + 100ms, {}), log_receiver{ &records, 0 });
    auto sooner = execution::connect(
        timer.sleep_until(now + 50ms, {}), log_receiver{ &records, 1 });

    execution::start(later);
    execution::start(sooner);
    records.wait_for(2);

    require(records.order[0] == 1);
    require(records.order[1] == 0);
}

void test_a_stop_request_ends_a_sleep() {
    timer_context timer;
    sleep_log records;
    execution::inplace_stop_source source;
    auto op = execution::connect(
        timer.sleep_until((timer_clock::time_point::max)(), source.get_token()),
        log_receiver{ &records, 0 });
    execution::start(op);
    require(records.completed == 0);

    source.request_stop();
    records.wait_for(1);

    require(records.completed == 1);
}

void test_a_sleep_that_is_already_stopped_completes_inline() {
    timer_context timer;
    sleep_log records;
    execution::inplace_stop_source source;
    source.request_stop();
    auto op = execution::connect(
        timer.sleep_until((timer_clock::time_point::max)(), source.get_token()),
        log_receiver{ &records, 0 });

    execution::start(op);

    require(records.completed == 1);
    require(records.threads[0] == std::this_thread::get_id());
}

void test_stopping_one_sleep_leaves_the_others() {
    timer_context timer;
    sleep_log records;
    execution::inplace_stop_source source;
    const auto now = timer_clock::now();
    auto kept      = execution::connect(
        timer.sleep_until(now + 1ms, {}), log_receiver{ &records, 0 });
    auto stopped = execution::connect(
        timer.sleep_until((timer_clock::time_point::max)(), source.get_token()),
        log_receiver{ &records, 1 });
    execution::start(stopped);
    execution::start(kept);

    records.wait_for(1);
    require(records.order[0] == 0);
    source.request_stop();
    records.wait_for(2);

    require(records.order[1] == 1);
}

extern "C++" int test_ecs_runtime_timer() {
    test_a_passed_deadline_completes_inline();
    test_dispatch_defers_a_passed_deadline();
    test_a_sleep_completes_on_the_timer_thread_after_its_deadline();
    test_sleeps_complete_in_deadline_order();
    test_a_stop_request_ends_a_sleep();
    test_a_sleep_that_is_already_stopped_completes_inline();
    test_stopping_one_sleep_leaves_the_others();
    return neutron_test::result();
}
