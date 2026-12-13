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

ATOM_EXPORT template <typename Sp>
concept parallelism_scheduler_provider =
    scheduler_provider<Sp> && requires(const Sp& sp) {
        { sp.available_parallelism() } noexcept -> std::unsigned_integral;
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

/**
 * @brief Completes on `Scheduler`, or on `Fallback` if the scheduler
 * completed inline; an error or a stop of either completes with
 * `set_error(std::exception_ptr)`.
 *
 * A frame loop awaits it once per frame. Awaiting a sender that completes
 * inline resumes the coroutine on the same stack, so a loop over an inline
 * scheduler would grow the stack every frame; going through the fallback (a
 * run loop) bounds it.
 */
template <typename Scheduler, typename Fallback>
class _frame_hop {
    template <typename Receiver>
    class _operation {
        enum : int {
            starting,
            inline_done,
            started
        };

        // Completes the frame loop, unless the hop (`OfFallback` false)
        // completed inline.
        template <bool OfFallback>
        struct _receiver {
            using receiver_concept = execution::receiver_tag;
            _operation* op;

            auto get_env() const noexcept { return execution::env<>{}; }

            void set_value() && noexcept {
                if constexpr (!OfFallback) {
                    int expected = starting;
                    if (op->state_.compare_exchange_strong(
                            expected, inline_done, std::memory_order_acq_rel)) {
                        return;
                    }
                }
                execution::set_value(std::move(op->receiver_));
            }

            template <typename Error>
            void set_error(Error&& error) && noexcept {
                if constexpr (std::same_as<
                                  std::remove_cvref_t<Error>,
                                  std::exception_ptr>) {
                    execution::set_error(
                        std::move(op->receiver_), std::forward<Error>(error));
                } else {
                    execution::set_error(
                        std::move(op->receiver_),
                        std::make_exception_ptr(std::forward<Error>(error)));
                }
            }

            void set_stopped() && noexcept {
                execution::set_error(
                    std::move(op->receiver_),
                    std::make_exception_ptr(
                        std::runtime_error(
                            "a frame loop was cancelled by its scheduler")));
            }
        };

        using _hop_op_t      = decltype(execution::connect(
            execution::schedule(std::declval<Scheduler&>()),
            std::declval<_receiver<false>>()));
        using _fallback_op_t = decltype(execution::connect(
            execution::schedule(std::declval<Fallback&>()),
            std::declval<_receiver<true>>()));

    public:
        using operation_state_concept = execution::operation_state_tag;

        _operation(Scheduler scheduler, Fallback fallback, Receiver receiver)
            : receiver_(std::move(receiver)),
              hop_(
                  execution::connect(
                      execution::schedule(scheduler),
                      _receiver<false>{ this })),
              fallback_(std::move(fallback)) {}

        _operation(const _operation&)            = delete;
        _operation& operator=(const _operation&) = delete;

        ~_operation() {
            if (fallback_live_) {
                fallback_op_.value.~_fallback_op_t();
            }
        }

        void start() & noexcept {
            execution::start(hop_);
            int expected = starting;
            if (state_.compare_exchange_strong(
                    expected, started, std::memory_order_acq_rel)) {
                return;
            }
            ::new (static_cast<void*>(std::addressof(fallback_op_.value)))
                _fallback_op_t(
                    execution::connect(
                        execution::schedule(fallback_),
                        _receiver<true>{ this }));
            fallback_live_ = true;
            execution::start(fallback_op_.value);
        }

    private:
        Receiver receiver_;
        std::atomic<int> state_{ starting };
        _hop_op_t hop_;
        Fallback fallback_;
        bool fallback_live_ = false;
        _op_storage<_fallback_op_t> fallback_op_;
    };

public:
    using sender_concept = execution::sender_tag;
    using _signatures    = execution::completion_signatures<
           execution::set_value_t(), execution::set_error_t(std::exception_ptr)>;

    _frame_hop(Scheduler scheduler, Fallback fallback) noexcept
        : scheduler_(std::move(scheduler)), fallback_(std::move(fallback)) {}

    template <typename Env>
    auto get_completion_signatures(Env&&) const noexcept -> _signatures {
        return {};
    }

    template <typename Self, typename... Env>
    static consteval auto get_completion_signatures() noexcept -> _signatures {
        return {};
    }

    template <execution::receiver Receiver>
    auto connect(Receiver receiver) && {
        return _operation<Receiver>{ std::move(scheduler_),
                                     std::move(fallback_),
                                     std::move(receiver) };
    }

private:
    Scheduler scheduler_;
    Fallback fallback_;
};

template <typename Env>
struct _env_traits {
    static constexpr std::size_t worlds = std::tuple_size_v<Env>;

    template <std::size_t... Is>
    static consteval bool _any_events(std::index_sequence<Is...>) noexcept {
        return (
            false || ... ||
            get_enabled_events(
                typename std::tuple_element_t<Is, Env>::descriptor_type{}));
    }

    template <std::size_t... Is>
    static consteval bool _any_render(std::index_sequence<Is...>) noexcept {
        return (
            false || ... ||
            get_enabled_render(
                typename std::tuple_element_t<Is, Env>::descriptor_type{}));
    }

    template <std::size_t... Is>
    static consteval bool _any_throttled(std::index_sequence<Is...>) noexcept {
        return (
            false || ... ||
            (get_forward_tick_rate(
                 typename std::tuple_element_t<Is, Env>::descriptor_type{}) !=
             0.0));
    }

    static constexpr bool events =
        _any_events(std::make_index_sequence<worlds>());
    static constexpr bool render =
        _any_render(std::make_index_sequence<worlds>());
    /// @brief Whether a world of the env has a tick rate.
    static constexpr bool throttled =
        _any_throttled(std::make_index_sequence<worlds>());
};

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
 * Stopping: `payload.is_running()` returning false, a system using
 * `stop_request`, `request_stop()`, or a system throwing. Each frame loop
 * then finishes its frame and runs `last` and `shutdown`. `run()` rethrows
 * the first exception, after every loop has ended.
 */
ATOM_EXPORT template <
    scheduler_provider Sp, run_payload Payload, typename Alloc, auto... Worlds>
class runtime {
    static_assert(
        internal::_features_are_unique<Worlds...>(),
        "at most one world may enable_events and at most one enable_render");

    using _run_envs_t  = run_envs_for<Alloc, Worlds...>;
    using _scheduler_t = decltype(std::declval<Sp&>().get_scheduler());
    using _resident_t  = internal::resident_scheduler<_scheduler_t>;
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
        (false || ... || (get_forward_tick_rate(Worlds) != 0.0));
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

        void set_stopped() && noexcept { rt->_loop_ended(); }
    };

    using _op_t = decltype(execution::connect(
        std::declval<_frame_loop>(), std::declval<_done_receiver>()));

public:
    template <typename Al = Alloc>
    constexpr runtime(Sp& sp, Payload* payload, const Al& alloc = {})
        : alloc_(alloc), payload_(payload), sp_(sp) {}

    runtime(const runtime&)            = delete;
    runtime& operator=(const runtime&) = delete;

    /// @brief Asks every frame loop to stop; thread-safe. Before `run()`,
    /// `run()` then returns right away.
    void request_stop() noexcept { stop_.request_stop(); }

    /**
     * @brief Runs the worlds until a stop is requested and every frame loop
     * has run `shutdown`; returns right away, running nothing, if a stop was
     * requested before. Must be called on the thread the payload hooks
     * belong to, and only once: a runtime that has stopped stays stopped.
     *
     * @throws std::logic_error if `run()` was called before.
     */
    int run() {
        if (ran_) {
            throw std::logic_error("runtime::run() may only be called once");
        }
        ran_ = true;
        if (stop_.stop_requested()) {
            return 0;
        }

        const std::size_t parallelism = [&] {
            if constexpr (
                (false || ... ||
                 internal::dynamic_command_buffers<
                     std::remove_cvref_t<decltype(Worlds)>>) &&
                parallelism_scheduler_provider<Sp>) {
                return (std::max)(std::size_t{ 1 },
                                  static_cast<std::size_t>(
                                      sp_.available_parallelism()));
            } else {
                return std::size_t{ 1 };
            }
        }();
        _run_envs_t envs{ alloc_, parallelism };

        execution::run_loop loop;
        std::conditional_t<_needs_timer, _timer_t, _no_timer> timer;
        loop_ = &loop;
        if constexpr (_needs_timer) {
            timer_ = &timer;
        }
        active_.store(
            _env_count + (_has_events_env ? 0 : 1), std::memory_order_relaxed);

        const auto scheduler = sp_.get_scheduler();
        const auto main      = loop.get_scheduler();
        // The operations are built in place: they can be neither copied nor
        // moved.
        auto ops = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            if constexpr (_has_events_env) {
                return std::array<_op_t, _env_count>{ execution::connect(
                    _env_loop(std::get<Is>(envs), scheduler, main),
                    _done_receiver{ this })... };
            } else {
                // `is_running()` has no frame to be checked in: poll it.
                return std::array<_op_t, _env_count + 1>{
                    execution::connect(
                        _env_loop(std::get<Is>(envs), scheduler, main),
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

    /// @brief Records an error of `sender`, and flags it in `failed`.
    template <execution::sender Sender>
    auto _recorded(Sender&& sender, bool& failed) {
        return std::forward<Sender>(sender) |
               execution::upon_error(
                   [this, &failed](std::exception_ptr error) noexcept {
                       failed = true;
                       _record(std::move(error));
                   });
    }

    void _loop_ended() noexcept {
        if (active_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            loop_->finish();
        }
    }

    /// @brief Runs `fn` on the main thread; an exception is recorded.
    template <typename Fn>
    auto _on_main(_main_t main, Fn fn, bool& failed) {
        return _recorded(
            execution::schedule(main) | execution::then(std::move(fn)), failed);
    }

    /// @brief Moves onto the scheduler; a failure is recorded.
    auto _hop(_scheduler_t scheduler, _main_t main, bool& failed) {
        return _recorded(internal::_frame_hop{ scheduler, main }, failed);
    }

    /// @brief Runs a stage of every world of `env`; an exception is recorded.
    template <stage Stage, typename Env, typename Scheduler>
    auto _stage(
        Env& env, Scheduler scheduler, _time_point_t time, bool& failed) {
        return _recorded(env.template run<Stage>(scheduler, time), failed);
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
            const bool unthrottled =
                std::ranges::any_of(intervals, [](duration interval) {
                    return interval.count() == 0.0;
                });
            return unthrottled ? duration::zero()
                               : (std::ranges::min)(intervals);
        }(std::make_index_sequence<std::tuple_size_v<Env>>());
    }

    template <typename Env>
    _frame_loop _env_loop(Env& env, _scheduler_t scheduler, _main_t main) {
        using enum stage;
        using traits = internal::_env_traits<Env>;

        bool failed      = false;
        auto time        = _clock_t::now();
        const auto token = stop_.get_token();
        // Once the frame loop is on the scheduler, a stage starts inline.
        const _resident_t resident{ scheduler };

        // Each of these stages hops onto the scheduler itself.
        co_await _stage<prestartup>(env, scheduler, time, failed);
        if (!failed) {
            co_await _stage<startup>(env, scheduler, time, failed);
        }
        if (!failed) {
            co_await _stage<poststartup>(env, scheduler, time, failed);
        }
        if (!failed) {
            co_await _stage<first>(env, scheduler, time, failed);
        }

        while (!failed && !token.stop_requested()) {
            if constexpr (traits::events) {
                bool skip = false;
                co_await _on_main(
                    main,
                    [this, &skip] {
                        if (!payload_->is_running()) {
                            stop_.request_stop();
                        } else {
                            skip = payload_->poll_events();
                        }
                    },
                    failed);
                if (failed || token.stop_requested()) {
                    break;
                }
                if (skip) {
                    continue;
                }
            }
            co_await _hop(scheduler, main, failed);
            if (failed) {
                break;
            }

            time = _clock_t::now();
            co_await _stage<events>(env, resident, time, failed);
            if (!failed) {
                co_await _stage<preupdate>(env, resident, time, failed);
            }
            if (!failed) {
                co_await _stage<update>(env, resident, time, failed);
            }
            if (!failed) {
                co_await _stage<postupdate>(env, resident, time, failed);
            }
            if constexpr (traits::render) {
                bool began = false;
                if (!failed) {
                    co_await _on_main(
                        main,
                        [this, &began] {
                            payload_->render_begin();
                            began = true;
                        },
                        failed);
                }
                if (!failed) {
                    // Hops off the main thread itself.
                    co_await _stage<render>(env, scheduler, time, failed);
                }
                if (began) {
                    // Paired with render_begin even if the stage failed.
                    bool end_failed = false;
                    co_await _on_main(
                        main,
                        [this] {
                            payload_->render_end();
                        },
                        end_failed);
                    failed = failed || end_failed;
                }
            }
            if (failed) {
                break;
            }

            if constexpr (traits::throttled) {
                const auto interval = _frame_interval(env);
                if (interval.count() != 0.0) {
                    co_await timer_->sleep_until(
                        time + std::chrono::duration_cast<_clock_t::duration>(
                                   interval),
                        token);
                }
            }
        }

        // Every loop ends with `last` and `shutdown`, even after a failure.
        stop_.request_stop();
        time              = _clock_t::now();
        bool last_failed  = false;
        bool final_failed = false;
        co_await _stage<last>(env, scheduler, time, last_failed);
        co_await _stage<shutdown>(env, scheduler, time, final_failed);
    }

    // Without an events world, `is_running()` has no frame to be checked in.
    _frame_loop _poll_loop(_main_t main) {
        bool failed      = false;
        const auto token = stop_.get_token();
        while (!failed && !token.stop_requested()) {
            co_await timer_->sleep_until(
                _clock_t::now() + _poll_interval, token);
            if (token.stop_requested()) {
                break;
            }
            co_await _on_main(
                main,
                [this] {
                    if (!payload_->is_running()) {
                        stop_.request_stop();
                    }
                },
                failed);
        }
    }

    ATOM_NO_UNIQUE_ADDR Alloc alloc_;
    Payload* payload_;
    Sp& sp_; // NOLINT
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
    scheduler_provider Sp, run_payload Payload, typename Alloc, auto... Worlds>
class runtime {
    static_assert(
        sizeof(Sp) == 0,
        "neutron::runtime needs execution::task and execution::inline_scheduler "
        "(stdexec, beman.execution, or a standard library with __cpp_lib_task)");
};

#endif

ATOM_EXPORT template <
    auto... Worlds, scheduler_provider Sp, run_payload Payload,
    typename Alloc = std::allocator<std::byte>>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto make_runtime(Sp& sp, Payload* payload, const Alloc& alloc = {}) {
    return runtime<Sp, Payload, Alloc, Worlds...>(sp, payload, alloc);
}

} // namespace neutron
