#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <atomic>
    #include <chrono>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <exception>
    #include <memory>
    #include <new>
    #include <stdexcept>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/execution/core.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/// @brief One time point per frame, from a monotonic clock.
using _time_point_t = std::chrono::steady_clock::time_point;

namespace internal {

/// @brief Storage for an operation state that is constructed in place, at
/// most once, and destroyed by the owner.
template <typename T>
union _op_storage {
    _op_storage() noexcept {}
    _op_storage(const _op_storage&)            = delete;
    _op_storage& operator=(const _op_storage&) = delete;
    ~_op_storage() {}

    T value;
};

/// @brief Only the last child of a group may reuse the current execution
/// context.
template <execution::scheduler Scheduler, bool Resident = false>
struct stage_context {
    using scheduler_type           = Scheduler;
    static constexpr bool resident = Resident;
    ATOM_NO_UNIQUE_ADDR Scheduler scheduler;

    template <bool Last>
    auto for_child() const noexcept {
        return stage_context<Scheduler, Resident && Last>{ scheduler };
    }
};

template <execution::scheduler Scheduler>
stage_context(Scheduler) -> stage_context<Scheduler>;

template <typename Source>
concept stage_source = requires(Source source) { stage_context{ source }; };

template <typename Tasks, typename World, typename Context, typename Receiver>
class _stage_operation;

template <typename Error>
std::exception_ptr _as_exception_ptr(Error&& error) noexcept {
    if constexpr (
        std::same_as<std::remove_cvref_t<Error>, std::exception_ptr>) {
        return std::forward<Error>(error);
    } else {
        return std::make_exception_ptr(std::forward<Error>(error));
    }
}

enum class _system_result : std::uint8_t {
    success,
    not_due,
    stopped,
    error,
    skipped
};

/**
 * @brief Runs the systems of one stage of one world.
 *
 * The dependency graph is computed at compile time (`task_plan`). At run
 * time each system has a counter of unfinished predecessors; whoever
 * finishes the last predecessor of a system makes it ready. Of the systems
 * a finished system makes ready, individual ones are dispatched with
 * `schedule(scheduler)`, the first other one runs inline on the same thread
 * and the rest are dispatched. No system ever waits for another, so any
 * scheduler works, whatever its forward progress guarantee.
 *
 * Starting the operation hops onto the scheduler once, unless the caller
 * is already on it. A system that is not due (`tick_rate`) is not
 * dispatched, and a stage none of whose systems is due completes right away.
 * Otherwise the operation completes on the thread that finishes the last
 * system: with `set_value()`, with
 * `set_error(std::exception_ptr)` carrying an unhandled exception,
 * or with `set_stopped()` if a stop was requested before any system ran.
 * Once the systems are running, the stage is not interrupted.
 *
 * The operation state holds everything, so running a stage does not
 * allocate.
 */
template <typename Tasks, typename World, typename Context>
class stage_sender {
    using _signatures = execution::completion_signatures<
        execution::set_value_t(), execution::set_error_t(std::exception_ptr),
        execution::set_stopped_t()>;

public:
    using sender_concept = execution::sender_tag;

    using buffers_t = Tasks::template buffers_t<World>;

    stage_sender(
        Tasks& tasks, World& world, buffers_t buffers, Context context,
        _time_point_t time, bool enabled) noexcept
        : tasks_(&tasks), world_(&world), buffers_(buffers),
          context_(std::move(context)), time_(time), enabled_(enabled) {}

    // stdexec queries completion signatures through a member function that
    // takes the environment as an argument.
    template <typename Env>
    auto get_completion_signatures(Env&&) const noexcept -> _signatures {
        return {};
    }

    // beman queries them through a static member template evaluated as a
    // constant expression; both spellings can coexist.
    template <typename Self, typename... Env>
    static consteval auto get_completion_signatures() noexcept -> _signatures {
        return {};
    }

    template <execution::receiver Receiver>
    auto connect(Receiver receiver) && {
        return _stage_operation<Tasks, World, Context, Receiver>{
            *tasks_,  *world_,
            buffers_, std::move(context_.scheduler),
            time_,    std::move(receiver),
            enabled_
        };
    }

private:
    Tasks* tasks_;
    World* world_;
    buffers_t buffers_;
    ATOM_NO_UNIQUE_ADDR Context context_;
    _time_point_t time_;
    bool enabled_;
};

template <typename Tasks, typename World, typename Context, typename Receiver>
class _stage_operation {
    using plan      = Tasks::plan;
    using Scheduler = Context::scheduler_type;

    static constexpr std::size_t count = plan::count;
    static constexpr bool serial       = plan::slot_count == 0;
    static constexpr auto npos         = plan::npos;

    /// @brief Low bits count unfinished predecessors, high bits count
    /// stopped, failed or skipped predecessors.
    static constexpr std::uint32_t pending_mask = 0xFFFF;
    static constexpr std::uint32_t poisoned     = pending_mask + 1;

    // Runs system I, unless it is skipped; what happens before it (applying
    // command lists, see `stage_tasks::before`) happens either way.
    using buffers_t = Tasks::template buffers_t<World>;
    using result    = _system_result;
    using invoker_t =
        result (*)(Tasks&, World&, buffers_t&, _time_point_t, bool);
    using due_t = bool (*)(const Tasks&, _time_point_t) noexcept;
    static constexpr auto invokers =
        []<std::size_t... Is>(std::index_sequence<Is...>) {
            return std::array<invoker_t, count>{
                +[](Tasks& tasks, World& world, buffers_t& buffers,
                    _time_point_t time, bool skip) -> result {
                    Tasks::template before<Is>(world, buffers);
                    if (skip) {
                        return result::skipped;
                    }
                    const auto outcome =
                        tasks.template invoke<Is>(world, buffers, time);
                    Tasks::template after<Is>(world);
                    return outcome;
                }...
            };
        }(std::make_index_sequence<count>());

    static constexpr auto dues =
        []<std::size_t... Is>(std::index_sequence<Is...>) {
            return std::array<due_t, count>{ +[](const Tasks& tasks,
                                                 _time_point_t time) noexcept {
                return tasks.template due<Is>(time);
            }... };
        }(std::make_index_sequence<count>());

    static constexpr bool resident = Context::resident;

    // Hops onto the scheduler. A stop request is only honoured before the
    // stage starts: several stages started together (the worlds of a group)
    // must not cancel each other once one of them fails.
    struct _start_receiver {
        using receiver_concept = execution::receiver_tag;

        _stage_operation* op;

        auto get_env() const noexcept { return execution::env<>{}; }

        void set_value() && noexcept { op->_run_roots(); }

        template <typename Error>
        void set_error(Error&& error) && noexcept {
            op->_record(_as_exception_ptr(std::forward<Error>(error)));
            op->_complete();
        }

        void set_stopped() && noexcept {
            execution::set_stopped(std::move(op->receiver_));
        }
    };

    // Runs a dispatched system. Its environment has no stop token: a stage
    // that has begun always runs to the end.
    struct _node_receiver {
        using receiver_concept = execution::receiver_tag;

        _stage_operation* op;
        std::uint16_t node;
        bool skip;

        auto get_env() const noexcept { return execution::env<>{}; }

        void set_value() && noexcept { op->_run(node, skip); }

        template <typename Error>
        void set_error(Error&& error) && noexcept {
            op->_record(_as_exception_ptr(std::forward<Error>(error)));
            op->_run(node, true);
        }

        void set_stopped() && noexcept {
            op->_record(
                std::make_exception_ptr(
                    std::runtime_error(
                        "a system was cancelled by its scheduler")));
            op->_run(node, true);
        }
    };

    using _schedule_t =
        decltype(execution::schedule(std::declval<Scheduler&>()));
    using _start_op_t = decltype(execution::connect(
        std::declval<_schedule_t>(), std::declval<_start_receiver>()));

    struct _no_start_op {};
    using _start_storage_t =
        std::conditional_t<resident, _no_start_op, _op_storage<_start_op_t>>;

public:
    using operation_state_concept = execution::operation_state_tag;

    _stage_operation(
        Tasks& tasks, World& world, buffers_t buffers, Scheduler&& scheduler,
        _time_point_t time, Receiver&& receiver, bool enabled)
        : tasks_(&tasks), world_(&world), scheduler_(std::move(scheduler)),
          time_(time), receiver_(std::move(receiver)), buffers_(buffers),
          enabled_(enabled) {}

    _stage_operation(const _stage_operation&)            = delete;
    _stage_operation& operator=(const _stage_operation&) = delete;

    ~_stage_operation() {
        if constexpr (!resident) {
            if (start_live_) {
                start_op_.value.~_start_op_t();
            }
        }
    }

    void start() & noexcept {
        if constexpr (Tasks::world_throttled) {
            if (!enabled_) {
                execution::set_value(std::move(receiver_));
                return;
            }
        }
        if (execution::get_stop_token(execution::get_env(receiver_))
                .stop_requested()) {
            execution::set_stopped(std::move(receiver_));
            return;
        }
        if constexpr (plan::all_throttled) {
            if (!tasks_->any_due(time_)) {
                _succeed();
                return;
            }
        }
        if constexpr (resident) {
            _run_roots();
        } else {
            _hop();
        }
    }

private:
    void _hop() noexcept {
        ATOM_TRY {
            ::new (static_cast<void*>(std::addressof(start_op_.value)))
                _start_op_t(
                    execution::connect(
                        execution::schedule(scheduler_),
                        _start_receiver{ this }));
        }
        ATOM_CATCH(...) {
            _record(std::current_exception());
            _complete();
            return;
        }
        start_live_ = true;
        execution::start(start_op_.value);
    }

    void _record(std::exception_ptr error) noexcept {
        if constexpr (serial) {
            if (!error_) {
                error_ = std::move(error);
            }
        } else if (!parallel_.failed.exchange(
                       true, std::memory_order_relaxed)) {
            error_ = std::move(error);
        }
    }

    void _run_roots() noexcept {
        ATOM_TRY { Tasks::prepare(*world_); }
        ATOM_CATCH(...) {
            _record(std::current_exception());
            _complete();
            return;
        }
        if constexpr (serial) {
            bool blocked = false;
            for (auto node : plan::graph::topological_order) {
                blocked = _blocked(_invoke(node, _skip(node, blocked)));
            }
            _resolve_errors();
            _complete();
        } else {
            for (std::size_t task = 0; task < count; ++task) {
                parallel_.pending[task].store(
                    plan::preds[task], std::memory_order_relaxed);
            }
            parallel_.remaining.store(count, std::memory_order_relaxed);
            // The first non-individual root runs inline. Nothing else
            // touches `this` once every root has been dispatched.
            std::uint16_t tail = npos;
            for (std::size_t k = 0; k < plan::root_count; ++k) {
                const auto root = plan::roots[k];
                if (!plan::individual[root] && tail == npos) {
                    tail = root;
                } else {
                    _dispatch(root, false);
                }
            }
            if (tail != npos) {
                _run(tail, false);
            }
        }
    }

    void _dispatch(std::uint16_t node, bool skip) noexcept {
        if constexpr (plan::any_throttled) {
            // Nothing to run: the bookkeeping is done inline.
            if (!skip && plan::throttled[node] && !dues[node](*tasks_, time_)) {
                _run(node, false);
                return;
            }
        }
        const auto slot = plan::slot_of[node];
        ATOM_TRY {
            ::new (
                static_cast<void*>(std::addressof(parallel_.slots[slot].value)))
                _parallel_state::_node_op_t(
                    execution::connect(
                        execution::schedule(scheduler_),
                        _node_receiver{ this, node, skip }));
        }
        ATOM_CATCH(...) {
            _record(std::current_exception());
            _run(node, true);
            return;
        }
        parallel_.live[slot] = true;
        execution::start(parallel_.slots[slot].value);
    }

    static constexpr bool _blocked(result outcome) noexcept {
        return outcome != result::success && outcome != result::not_due;
    }

    /// @brief The last predecessor sees all outcomes. Conditional edges
    /// supply alternatives and do not count as ordinary blockers.
    bool _skip(std::uint16_t node, std::uint32_t blocked) const noexcept {
        if constexpr (plan::triggers.size != 0) {
            const auto begin = plan::triggers.offsets[node];
            const auto end   = plan::triggers.offsets[node + 1];
            bool matched     = false;
            for (auto index = begin; index < end; ++index) {
                const auto& edge   = plan::triggers.edges[index];
                const auto outcome = outcomes_[edge.source];
                blocked -= _blocked(outcome);
                matched |= (edge.stopped && outcome == result::stopped) ||
                           (edge.error && outcome == result::error);
            }
            return blocked != 0 || (begin != end && !matched);
        }
        return blocked != 0;
    }

    void _system_error(std::uint16_t node, std::exception_ptr error) noexcept {
        if constexpr (plan::triggers.errors != 0) {
            const auto slot = plan::triggers.error_slot[node];
            if (slot != npos) {
                errors_[slot] = std::move(error);
                return;
            }
        }
        _record(std::move(error));
    }

    /// @brief Resolve deferred errors once all handlers have completed.
    void _resolve_errors() noexcept {
        if constexpr (plan::triggers.errors != 0) {
            for (std::size_t index = 0; index < plan::triggers.size; ++index) {
                const auto& edge = plan::triggers.edges[index];
                if (edge.error && outcomes_[edge.handler] == result::success) {
                    errors_[plan::triggers.error_slot[edge.source]] = nullptr;
                }
            }
            for (auto& error : errors_) {
                if (error) {
                    _record(std::move(error));
                    break;
                }
            }
        }
    }

    result _invoke(std::uint16_t node, bool skip) noexcept {
        result outcome;
        ATOM_TRY {
            outcome = invokers[node](*tasks_, *world_, buffers_, time_, skip);
        }
        ATOM_CATCH(...) {
            _system_error(node, std::current_exception());
            outcome = result::error;
        }
        if constexpr (plan::triggers.size != 0) {
            outcomes_[node] = outcome;
        }

        return outcome;
    }

    /// @brief Retire the entire inline chain together to publish its results.
    void _run(std::uint16_t node, bool skip) noexcept {
        std::size_t completed = 0;
        for (;;) {
            const auto outcome = _invoke(node, skip);
            ++completed;
            const std::uint32_t delta = _blocked(outcome)
                                            ? poisoned - 1
                                            : static_cast<std::uint32_t>(-1);
            std::uint16_t tail        = npos;
            bool tail_skip            = false;
            for (auto edge = plan::succ_offsets[node];
                 edge != plan::succ_offsets[node + 1]; ++edge) {
                const auto succ = plan::succs[edge];
                const auto prev = parallel_.pending[succ].fetch_add(
                    delta, std::memory_order_acq_rel);
                if ((prev & pending_mask) == 1) {
                    const bool succ_skip = _skip(succ, (prev + delta) >> 16);
                    if (!plan::individual[succ] && tail == npos) {
                        tail      = succ;
                        tail_skip = succ_skip;
                    } else {
                        _dispatch(succ, succ_skip);
                    }
                }
            }
            if (tail == npos) {
                if (parallel_.remaining.fetch_sub(
                        completed, std::memory_order_acq_rel) == completed) {
                    _resolve_errors();
                    _complete();
                }
                return;
            }
            node = tail;
            skip = tail_skip;
        }
    }

    void _succeed() noexcept {
        tasks_->clock.complete(time_);
        execution::set_value(std::move(receiver_));
    }

    void _complete() noexcept {
        ATOM_TRY { Tasks::finish(*world_, buffers_); }
        ATOM_CATCH(...) { _record(std::current_exception()); }
        if (error_) {
            execution::set_error(std::move(receiver_), std::move(error_));
        } else {
            _succeed();
        }
    }

    Tasks* tasks_;
    World* world_;
    ATOM_NO_UNIQUE_ADDR Scheduler scheduler_;
    _time_point_t time_;
    ATOM_NO_UNIQUE_ADDR Receiver receiver_;
    struct _serial_state {};
    struct _parallel_state {
        using _node_op_t = decltype(execution::connect(
            std::declval<_schedule_t>(), std::declval<_node_receiver>()));

        std::array<std::atomic<std::uint32_t>, count> pending;
        std::atomic<std::size_t> remaining;
        std::atomic<bool> failed{ false };
        std::array<bool, plan::slot_count> live{};
        std::array<_op_storage<_node_op_t>, plan::slot_count> slots;

        ~_parallel_state() {
            for (std::size_t slot = 0; slot < plan::slot_count; ++slot) {
                if (live[slot]) {
                    slots[slot].value.~_node_op_t();
                }
            }
        }
    };
    using _state = std::conditional_t<serial, _serial_state, _parallel_state>;
    ATOM_NO_UNIQUE_ADDR _state parallel_;
    std::exception_ptr error_;
    struct _empty_outcomes {};
    struct _empty_errors {};
    ATOM_NO_UNIQUE_ADDR std::conditional_t<
        plan::triggers.size != 0, std::array<result, count>, _empty_outcomes>
        outcomes_;
    ATOM_NO_UNIQUE_ADDR std::conditional_t<
        plan::triggers.errors != 0,
        std::array<std::exception_ptr, plan::triggers.errors>, _empty_errors>
        errors_;
    buffers_t buffers_{};
    bool enabled_;
    bool start_live_ = false;
    ATOM_NO_UNIQUE_ADDR _start_storage_t start_op_;
};

} // namespace internal
} // namespace neutron
