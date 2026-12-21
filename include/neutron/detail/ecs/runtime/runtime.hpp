// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <atomic>
    #include <chrono>
    #include <concepts>
    #include <cstddef>
    #include <exception>
    #include <memory>
    #include <stdexcept>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/core/world_accessor.hpp"
#include "neutron/detail/ecs/runtime/frame_hop.hpp"
#include "neutron/detail/ecs/runtime/run_env.hpp"
#include "neutron/detail/ecs/runtime/timer.hpp"
#include "neutron/detail/execution/core.hpp" // IWYU pragma: keep
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

// NOTE: the CPO `get_scheduler` requires const qualifier, but sometimes the
// scheduler provider like `stdexec::run_loop` or `exec::static_thread_pool`
// do not satify.

ATOM_EXPORT template <typename Sp>
concept scheduler_provider = requires(Sp& sp) {
    // { execution::get_start_scheduler(sp) } -> execution::scheduler;
    { sp.get_scheduler() } -> execution::scheduler;
};

/**
 * @brief Hooks of the application, all called on the thread running
 * `runtime::run()`.
 *
 * - `is_running()`: false asks the runtime to stop.
 * - `poll_events()`: before each frame of the env holding the
 *   `enable_events` world; true skips that frame.
 * - `render_begin()` / `render_end()`: around the render stage of the env
 *   holding the `enable_render` world.
 */
ATOM_EXPORT template <typename Payload>
concept run_payload = requires(Payload& payload) {
    { payload.poll_events() } -> std::same_as<bool>;
    { payload.is_running() } -> std::same_as<bool>;
    payload.render_begin();
    payload.render_end();
};

// `runtime` runs its frame loops as `execution::task`s.
#if ATOM_EXECUTION_HAS_TASK

namespace internal {

// The frame loops resume where the awaited work completes; they hop to a
// thread explicitly when they need one.
struct _frame_loop_context {
    using start_scheduler_type = execution::inline_scheduler; // stdexec
    using scheduler_type       = execution::inline_scheduler; // P3552, beman
};

using _frame_loop = execution::task<void, _frame_loop_context>;

template <typename Env>
struct _env_traits {
private:
    template <typename Query>
    static consteval bool _any(Query query) {
        return [query]<std::size_t... Is>(std::index_sequence<Is...>) {
            return (
                query(
                    typename std::tuple_element_t<
                        Is, Env>::descriptor_type{}) ||
                ...);
        }(std::make_index_sequence<std::tuple_size_v<Env>>{});
    }

public:
    static constexpr bool events    = _any([](auto desc) {
        return get_enabled_events(desc);
    });
    static constexpr bool render    = _any([](auto desc) {
        return get_enabled_render(desc);
    });
    static constexpr bool throttled = !_any([](auto desc) {
        return get_forward_tick_rate(desc) == 0.0;
    });

    static constexpr bool redispatch(std::size_t environments) noexcept {
        return environments > 1 && !events && !render;
    }
};

template <typename... Envs>
consteval bool _needs_frame_timer(std::type_identity<run_envs<Envs...>>) {
    return (
        (_env_traits<Envs>::throttled ||
         _env_traits<Envs>::redispatch(sizeof...(Envs))) ||
        ...);
}

template <auto... Worlds>
consteval bool _features_are_unique() noexcept {
    return (0 + ... + (get_enabled_events(Worlds) ? 1 : 0)) <= 1 &&
           (0 + ... + (get_enabled_render(Worlds) ? 1 : 0)) <= 1;
}

} // namespace internal

/**
 * @brief Runs a set of worlds.
 *
 * Every run_env (an individual world, or all the worlds of one group) has a
 * frame loop of its own, a coroutine started on its own: run_envs are not
 * synchronized with each other and exchange data only through `global<>`,
 * which is checked at compile time for each pair of their high-frequency
 * stages. Within a run_env, each stage of all its worlds completes before the
 * next stage starts; within a stage, systems run as their dependencies allow
 * (`stage_sender`).
 *
 * A frame loop runs `prestartup` to `first` once, then frames of `events`
 * to `render` until a stop is requested, then `last` and `shutdown` once.
 * A frame hops onto the scheduler once, then runs its stages one after
 * another from there, back on the thread of `run()` only for the payload
 * hooks. A world `tick_rate` spaces the frames of its run_env (frames are
 * not caught up); with several worlds, the smallest interval wins, and none
 * if one world is not throttled.
 *
 * Only the payload hooks run on the thread calling `run()`, which otherwise
 * sleeps. A frame loop that holds neither the events nor the render world
 * never touches it. Without an events world, `is_running()` is polled
 * every millisecond instead.
 *
 * Only `payload.is_running()` returning false ends normal execution.
 * A failure also stops all frame loops. Each loop runs `last` and `shutdown`
 * before `run()` rethrows the first exception, if any.
 */
ATOM_EXPORT template <
    execution::scheduler Scheduler, run_payload Payload, typename Alloc,
    auto... Worlds>
class runtime {
    static_assert(
        internal::_features_are_unique<Worlds...>(),
        "at most one world may enable_events and at most one enable_render");

    using _run_envs_t = run_envs_for<Alloc, Worlds...>;
    using _resident_t = internal::stage_context<Scheduler, true>;
    using _main_t =
        decltype(std::declval<execution::run_loop&>().get_scheduler());
    using _clock_t    = _time_point_t::clock;
    using _frame_loop = internal::_frame_loop;
    using _timer_t    = internal::timer_context;

    static_assert(
        internal::check_runtime_conflicts(std::type_identity<_run_envs_t>{}));

    static constexpr std::size_t _env_count = std::tuple_size_v<_run_envs_t>;
    static constexpr bool _has_events_env =
        (false || ... || get_enabled_events(Worlds));
    // The timer serves the poll loop and the tick rates of the worlds.
    static constexpr bool _needs_timer =
        !_has_events_env ||
        internal::_needs_frame_timer(std::type_identity<_run_envs_t>{});
    static constexpr auto _poll_interval = std::chrono::milliseconds{ 1 };

    struct _no_timer {};

    struct _done_receiver {
        using receiver_concept = execution::receiver_tag;
        runtime* rt;

        auto get_env() const noexcept { return execution::env<>{}; }

        void set_value() && noexcept { rt->_loop_ended(); }

        void set_error(std::exception_ptr error) && noexcept {
            rt->_record(std::move(error));
            rt->_loop_ended();
        }

        void set_stopped() && noexcept {
            rt->stop_.request_stop();
            rt->_loop_ended();
        }
    };

    using _op_t = decltype(execution::connect(
        std::declval<_frame_loop>(), std::declval<_done_receiver>()));

public:
    template <typename Al = Alloc>
    constexpr runtime(
        Scheduler scheduler, Payload* payload, const Al& alloc = {})
        : alloc_(alloc), payload_(payload), scheduler_(std::move(scheduler)) {}

    template <scheduler_provider Sp, typename Al = Alloc>
    requires(!execution::scheduler<Sp>)
    constexpr runtime(Sp& sp, Payload* payload, const Al& alloc = {})
        : runtime(sp.get_scheduler(), payload, alloc) {}

    runtime(const runtime&)            = delete;
    runtime& operator=(const runtime&) = delete;

    /**
     * @brief Runs the worlds through `shutdown`. Must be called only once,
     * on the thread the payload hooks belong to.
     *
     * @throws std::logic_error if `run()` was called before.
     */
    int run() {
        if (ran_) {
            throw std::logic_error("runtime::run() may only be called once");
        }
        ran_ = true;

        _run_envs_t envs{ alloc_ };

        execution::run_loop loop;
        std::conditional_t<_needs_timer, _timer_t, _no_timer> timer;
        loop_ = &loop;
        if constexpr (_needs_timer) {
            timer_ = &timer;
        }
        active_.store(
            _env_count + (_has_events_env ? 0 : 1), std::memory_order_relaxed);

        const auto main = loop.get_scheduler();
        // The operations are built in place: they can be neither copied nor
        // moved.
        auto ops = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            if constexpr (_has_events_env) {
                return std::array<_op_t, _env_count>{ execution::connect(
                    _env_loop(std::get<Is>(envs), main),
                    _done_receiver{ this })... };
            } else {
                // `is_running()` has no frame to be checked in: poll it.
                return std::array<_op_t, _env_count + 1>{
                    execution::connect(
                        _env_loop(std::get<Is>(envs), main),
                        _done_receiver{ this })...,
                    execution::connect(_poll_loop(main), _done_receiver{ this })
                };
            }
        }(std::make_index_sequence<_env_count>());

        for (auto& op : ops) {
            execution::start(op);
        }
        loop.run();

        if (failed_.load(std::memory_order_acquire)) {
            std::rethrow_exception(error_);
        }
        return 0;
    }

private:
    // Keeps the first error. It is read once every frame loop has ended,
    // which `active_` orders after this write.
    void _record(std::exception_ptr error) noexcept {
        if (!failed_.exchange(true, std::memory_order_acq_rel)) {
            error_ = std::move(error);
        }
        stop_.request_stop();
    }

    void _loop_ended() noexcept {
        if (active_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            loop_->finish();
        }
    }

    template <execution::sender Sender>
    static auto _checked(Sender&& sender) {
        return std::forward<Sender>(sender) | execution::upon_stopped([] {
                   throw std::runtime_error(
                       "a runtime operation was cancelled by its scheduler");
               });
    }

    template <typename Fn>
    static auto _on_main(_main_t main, Fn fn) {
        return _checked(
            execution::schedule(main) | execution::then(std::move(fn)));
    }

    /// @brief The interval between the frames of `env`: the smallest
    /// interval of its worlds, zero if one of them is not throttled.
    template <typename Env>
    static auto _frame_interval(Env& env) noexcept {
        using duration = std::chrono::duration<double>;
        return [&]<std::size_t... Ws>(std::index_sequence<Ws...>) {
            const std::array<duration, sizeof...(Ws)> intervals{
                env.template params<Ws>().get_tick_interval()...
            };
            return (std::ranges::min)(intervals);
        }(std::make_index_sequence<std::tuple_size_v<Env>>());
    }

    template <typename Env>
    _frame_loop _env_loop(Env& env, _main_t main) {
        using enum stage;
        using traits = internal::_env_traits<Env>;

        auto time        = _clock_t::now();
        const auto token = stop_.get_token();
        const _resident_t resident{ scheduler_ };

        ATOM_TRY {
            co_await _checked(env.template run<prestartup>(scheduler_, time));
            co_await _checked(env.template run<startup>(scheduler_, time));
            co_await _checked(env.template run<poststartup>(scheduler_, time));
            co_await _checked(env.template run<first>(scheduler_, time));

            while (!token.stop_requested()) {
                if constexpr (traits::events) {
                    bool skip = false;
                    co_await _on_main(main, [this, &skip] {
                        if (!payload_->is_running()) {
                            stop_.request_stop();
                        } else {
                            skip = payload_->poll_events();
                        }
                    });
                    if (token.stop_requested()) {
                        break;
                    }
                    if (skip) {
                        continue;
                    }
                }

                co_await internal::_frame_hop{ scheduler_, main };
                time = _clock_t::now();
                co_await _checked(env.template run<events>(resident, time));
                co_await _checked(env.template run<preupdate>(resident, time));
                co_await _checked(env.template run<update>(resident, time));
                co_await _checked(env.template run<postupdate>(resident, time));

                if constexpr (traits::render) {
                    co_await _on_main(main, [this] {
                        payload_->render_begin();
                    });
                    ATOM_TRY {
                        co_await _checked(
                            env.template run<render>(scheduler_, time));
                    }
                    ATOM_CATCH(...) { _record(std::current_exception()); }
                    co_await _on_main(main, [this] {
                        payload_->render_end();
                    });
                }

                constexpr bool redispatch = traits::redispatch(_env_count);
                if constexpr (redispatch || traits::throttled) {
                    const auto interval = _frame_interval(env);
                    const auto deadline =
                        time + std::chrono::duration_cast<_clock_t::duration>(
                                   interval);
                    if constexpr (redispatch) {
                        co_await timer_->dispatch_at(deadline, token);
                    } else if (interval.count() != 0.0) {
                        co_await timer_->sleep_until(deadline, token);
                    }
                }
            }
        }
        ATOM_CATCH(...) { _record(std::current_exception()); }

        stop_.request_stop();
        time = _clock_t::now();
        ATOM_TRY {
            co_await _checked(env.template run<last>(scheduler_, time));
        }
        ATOM_CATCH(...) { _record(std::current_exception()); }
        ATOM_TRY {
            co_await _checked(env.template run<shutdown>(scheduler_, time));
        }
        ATOM_CATCH(...) { _record(std::current_exception()); }
    }

    _frame_loop _poll_loop(_main_t main) {
        const auto token = stop_.get_token();
        while (!token.stop_requested()) {
            co_await timer_->sleep_until(
                _clock_t::now() + _poll_interval, token);
            if (token.stop_requested()) {
                break;
            }
            co_await _on_main(main, [this] {
                if (!payload_->is_running()) {
                    stop_.request_stop();
                }
            });
        }
    }

    ATOM_NO_UNIQUE_ADDR Alloc alloc_;
    Payload* payload_;
    ATOM_NO_UNIQUE_ADDR Scheduler scheduler_;
    execution::inplace_stop_source stop_;
    std::atomic<bool> failed_{ false };
    std::exception_ptr error_;
    std::atomic<std::size_t> active_{ 0 };
    execution::run_loop* loop_ = nullptr;
    _timer_t* timer_           = nullptr;
    bool ran_                  = false;
};

#else

ATOM_EXPORT template <
    execution::scheduler Scheduler, run_payload Payload, typename Alloc,
    auto... Worlds>
class runtime {
    static_assert(
        sizeof(Scheduler) == 0,
        "neutron::runtime needs execution::task and execution::inline_scheduler "
        "(stdexec, beman.execution, or a standard library with __cpp_lib_task)");
};

#endif

ATOM_EXPORT template <
    auto... Worlds, scheduler_provider Sp, run_payload Payload,
    typename Alloc = std::allocator<std::byte>>
requires(!execution::scheduler<Sp>)
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto make_runtime(Sp& sp, Payload* payload, const Alloc& alloc = {}) {
    using scheduler = std::remove_cvref_t<decltype(sp.get_scheduler())>;
    return runtime<scheduler, Payload, Alloc, Worlds...>(sp, payload, alloc);
}

ATOM_EXPORT template <
    auto... Worlds, execution::scheduler Scheduler, run_payload Payload,
    typename Alloc = std::allocator<std::byte>>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto make_runtime(
    Scheduler scheduler, Payload* payload, const Alloc& alloc = {}) {
    return runtime<Scheduler, Payload, Alloc, Worlds...>(
        std::move(scheduler), payload, alloc);
}

} // namespace neutron
