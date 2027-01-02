#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <algorithm>
    #include <atomic>
    #include <chrono>
    #include <cstddef>
    #include <cstdint>
    #include <exception>
    #include <mutex>
    #include <numeric>
    #include <set>
    #include <stdexcept>
    #include <thread>
    #include <utility>
    #include <vector>
    #include <neutecs/execution.hpp>
    #include <neutecs/execution_resource.hpp>
#endif
#include "require.hpp"

namespace ex = neutecs::execution;
using neutecs::hybrid_thread_pool;
using neutecs::this_thread::sync_wait;

namespace {

void test_scheduler_concepts_and_queries() {
    hybrid_thread_pool pool;
    auto any_sch  = pool.get_scheduler();
    auto perf_sch = pool.get_performance_scheduler();
    auto eff_sch  = pool.get_efficiency_scheduler();

    static_assert(ex::scheduler<decltype(any_sch)>);
    static_assert(ex::sender<decltype(ex::schedule(any_sch))>);

    require(any_sch.get_core_type() == hybrid_thread_pool::core_type::any);
    require(
        perf_sch.get_core_type() == hybrid_thread_pool::core_type::performance);
    require(
        eff_sch.get_core_type() == hybrid_thread_pool::core_type::efficiency);
    require(any_sch == pool.get_scheduler());
    require(any_sch != perf_sch);

    auto mutable_sch = any_sch;
    mutable_sch.set_request_core_type(
        hybrid_thread_pool::core_type::performance);
    require(mutable_sch == perf_sch);

    require(
        ex::get_forward_progress_guarantee(any_sch) ==
        ex::forward_progress_guarantee::parallel);

    const auto total = pool.num_p_cores() + pool.num_e_cores();
    require(total >= 1);
    require(pool.available_parallelism() == total);
    require(
        pool.available_parallelism(
            hybrid_thread_pool::core_type::performance) >= 1);
    require(
        pool.available_parallelism(hybrid_thread_pool::core_type::efficiency) >=
        1);
}

void test_schedule_executes_on_worker_threads() {
    hybrid_thread_pool pool;
    const auto main_id = std::this_thread::get_id();

    for (auto kind : { hybrid_thread_pool::core_type::any,
                       hybrid_thread_pool::core_type::performance,
                       hybrid_thread_pool::core_type::efficiency }) {
        auto sch    = pool.get_scheduler(kind);
        auto sndr   = ex::schedule(sch) | ex::then([] {
                        return std::this_thread::get_id();
                    });
        auto result = sync_wait(std::move(sndr));
        require_or_return(result.has_value(), );
        auto [worker_id] = *result;
        require(worker_id != main_id);
    }
}

void test_concurrent_submissions_and_idle_wakeup() {
    hybrid_thread_pool pool;
    constexpr std::size_t submitters = 4;
    constexpr std::size_t per_thread = 128;
    std::atomic<std::size_t> completed{ 0 };

    std::vector<std::thread> clients;
    clients.reserve(submitters);
    for (std::size_t s = 0; s < submitters; ++s) {
        clients.emplace_back([&, s] {
            const auto kind =
                static_cast<hybrid_thread_pool::core_type>(s % 3U);
            auto sch = pool.get_scheduler(kind);
            for (std::size_t i = 0; i < per_thread; ++i) {
                auto res = sync_wait(ex::schedule(sch) | ex::then([&] {
                                         completed.fetch_add(
                                             1, std::memory_order_relaxed);
                                     }));
                require(res.has_value());
            }
        });
    }

    for (auto& t : clients) {
        t.join();
    }

    require(completed.load() == submitters * per_thread);
}

struct stopped_receiver {
    using receiver_concept = ex::receiver_tag;

    struct env {
        ex::inplace_stop_token token;

        auto query(ex::get_stop_token_t) const noexcept
            -> ex::inplace_stop_token {
            return token;
        }
    };

    ex::inplace_stop_token token;
    bool* stopped = nullptr;
    bool* valued  = nullptr;

    auto get_env() const noexcept -> env { return { token }; }

    void set_value() && noexcept { *valued = true; }

    template <typename Error>
    void set_error(Error&&) && noexcept {}

    void set_stopped() && noexcept { *stopped = true; }
};

void test_stop_token_cancels_before_enqueue() {
    hybrid_thread_pool pool;
    ex::inplace_stop_source source;
    source.request_stop();

    bool stopped = false;
    bool valued  = false;

    auto op = ex::connect(
        ex::schedule(pool.get_scheduler()),
        stopped_receiver{ source.get_token(), &stopped, &valued });
    ex::start(op);

    require(stopped);
    require_false(valued);
}

void test_stop_rejects_new_tasks_and_can_restart() {
    hybrid_thread_pool pool;
    pool.stop();

    bool caught = false;
    try {
        (void)sync_wait(ex::schedule(pool.get_scheduler()));
    } catch (const std::runtime_error&) {
        caught = true;
    }
    require(caught);

    // Restarting via run() makes the pool accept work again.
    pool.run();
    auto res = sync_wait(ex::schedule(pool.get_scheduler()) | ex::then([] {
                             return 99;
                         }));
    require_or_return(res.has_value(), );
    auto [val] = *res;
    require(val == 99);
}

void test_bulk_parallel_and_value_forwarding() {
    hybrid_thread_pool pool;
    constexpr std::size_t count = 4096;
    std::vector<std::size_t> output(count, 0);

    auto sndr =
        ex::just(std::size_t{ 10 }, std::size_t{ 3 }) |
        ex::continues_on(pool.get_scheduler()) |
        ex::bulk(
            ex::par, count,
            [&output](std::size_t idx, std::size_t base, std::size_t mult) {
                output[idx] = base + idx * mult;
            });

    auto res = sync_wait(std::move(sndr));
    require_or_return(res.has_value(), );
    auto [base, mult] = *res;
    require(base == 10);
    require(mult == 3);

    for (std::size_t i = 0; i < count; ++i) {
        require(output[i] == 10 + i * 3);
    }
}

void test_bulk_runs_in_parallel_across_workers() {
    hybrid_thread_pool pool;
    const auto workers = pool.available_parallelism();
    if (workers < 2) {
        return;
    }

    constexpr std::size_t count = 64;
    std::mutex mtx;
    std::set<std::thread::id> thread_ids;
    std::atomic<std::uint32_t> arrived{ 0 };

    auto sndr = ex::schedule(pool.get_scheduler()) |
                ex::bulk(ex::par, count, [&](std::size_t) {
                    {
                        std::lock_guard lock(mtx);
                        thread_ids.insert(std::this_thread::get_id());
                    }
                    arrived.fetch_add(1, std::memory_order_release);
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                });

    auto res = sync_wait(std::move(sndr));
    require(res.has_value());
    require(arrived.load() == count);
    require(thread_ids.size() >= 2);
}

void test_bulk_seq_policy_runs_on_single_thread() {
    hybrid_thread_pool pool;
    constexpr std::size_t count = 256;
    std::vector<std::size_t> order;
    order.reserve(count);
    std::set<std::thread::id> thread_ids;

    auto sndr = ex::schedule(pool.get_scheduler()) |
                ex::bulk(ex::seq, count, [&](std::size_t i) {
                    order.push_back(i);
                    thread_ids.insert(std::this_thread::get_id());
                });

    auto res = sync_wait(std::move(sndr));
    require(res.has_value());
    require(thread_ids.size() == 1);
    require(order.size() == count);
    for (std::size_t i = 0; i < count; ++i) {
        require(order[i] == i);
    }
}

void test_bulk_zero_shape() {
    hybrid_thread_pool pool;
    std::atomic<int> calls{ 0 };

    auto sndr = ex::just(42) | ex::continues_on(pool.get_scheduler()) |
                ex::bulk(ex::par, 0, [&](int, int&) {
                    calls.fetch_add(1, std::memory_order_relaxed);
                });

    auto res = sync_wait(std::move(sndr));
    require_or_return(res.has_value(), );
    auto [val] = *res;
    require(val == 42);
    require(calls.load() == 0);
}

void test_bulk_exception_propagation() {
    hybrid_thread_pool pool;
    bool caught = false;

    auto sndr = ex::schedule(pool.get_scheduler()) |
                ex::bulk(ex::par, 128, [](int idx) {
                    if (idx == 37 || idx == 91) {
                        throw std::runtime_error("bulk failure");
                    }
                });

    try {
        (void)sync_wait(std::move(sndr));
    } catch (const std::runtime_error&) {
        caught = true;
    }

    require(caught);
}

void test_bulk_chunked_and_unchunked() {
    hybrid_thread_pool pool;
    constexpr std::size_t count = 1024;

    // bulk_chunked: each index in [0, count) must be covered exactly once.
    {
        std::vector<std::atomic<std::uint32_t>> hits(count);
        for (auto& h : hits) {
            h.store(0, std::memory_order_relaxed);
        }

        auto sndr =
            ex::schedule(pool.get_performance_scheduler()) |
            ex::bulk_chunked(
                ex::par, count, [&](std::size_t begin, std::size_t end) {
                    require(begin < end);
                    for (std::size_t i = begin; i < end; ++i) {
                        hits[i].fetch_add(1, std::memory_order_relaxed);
                    }
                });

        auto res = sync_wait(std::move(sndr));
        require(res.has_value());
        for (std::size_t i = 0; i < count; ++i) {
            require(hits[i].load(std::memory_order_relaxed) == 1);
        }
    }

    // bulk_unchunked: each index invoked individually.
    {
        std::vector<std::atomic<std::uint32_t>> hits(count);
        for (auto& h : hits) {
            h.store(0, std::memory_order_relaxed);
        }

        auto sndr =
            ex::schedule(pool.get_efficiency_scheduler()) |
            ex::bulk_unchunked(ex::par_unseq, count, [&](std::size_t i) {
                hits[i].fetch_add(1, std::memory_order_relaxed);
            });

        auto res = sync_wait(std::move(sndr));
        require(res.has_value());
        for (std::size_t i = 0; i < count; ++i) {
            require(hits[i].load(std::memory_order_relaxed) == 1);
        }
    }
}

void test_chained_bulk_operations() {
    hybrid_thread_pool pool;
    constexpr std::size_t count = 512;
    std::vector<int> data(count, 0);

    auto sndr = ex::schedule(pool.get_scheduler()) |
                ex::bulk(
                    ex::par, count,
                    [&](std::size_t i) {
                        data[i] = static_cast<int>(i);
                    }) |
                ex::bulk(ex::par, count, [&](std::size_t i) {
                    data[i] *= 2;
                });

    auto res = sync_wait(std::move(sndr));
    require(res.has_value());
    for (std::size_t i = 0; i < count; ++i) {
        require(data[i] == static_cast<int>(i * 2));
    }
}

} // namespace

extern "C++" int test_execution_resource_hybrid_thread_pool() {
    test_scheduler_concepts_and_queries();
    test_schedule_executes_on_worker_threads();
    test_concurrent_submissions_and_idle_wakeup();
    test_stop_token_cancels_before_enqueue();
    test_stop_rejects_new_tasks_and_can_restart();
    test_bulk_parallel_and_value_forwarding();
    test_bulk_runs_in_parallel_across_workers();
    test_bulk_seq_policy_runs_on_single_thread();
    test_bulk_zero_shape();
    test_bulk_exception_propagation();
    test_bulk_chunked_and_unchunked();
    test_chained_bulk_operations();
    return neutecs_test::result();
}
