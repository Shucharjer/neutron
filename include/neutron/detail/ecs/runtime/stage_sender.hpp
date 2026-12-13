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

/**
 * @brief A scheduler the caller already runs on.
 *
 * A stage started with it runs its first systems inline, instead of hopping
 * onto the scheduler first; the other systems are scheduled on `scheduler`.
 */
template <execution::scheduler Scheduler>
struct resident_scheduler {
    using scheduler_concept = execution::scheduler_tag;

    Scheduler scheduler;

    auto schedule() { return execution::schedule(scheduler); }

    auto query(execution::get_forward_progress_guarantee_t) const noexcept {
        return execution::get_forward_progress_guarantee(scheduler);
    }

    bool operator==(const resident_scheduler&) const = default;
};

template <typename Scheduler>
constexpr bool _is_resident = false;

template <typename Scheduler>
constexpr bool _is_resident<resident_scheduler<Scheduler>> = true;

/**
 * @brief The scheduler of one of several stages started one after another
 * on the same thread (`when_all`): only the last one may start inline, the
 * others would hold it up.
 */
template <bool Last, typename Scheduler>
auto _started_together(const Scheduler& scheduler) noexcept {
    if constexpr (!Last && _is_resident<Scheduler>) {
        return scheduler.scheduler;
    } else {
        return scheduler;
    }
}

template <typename Tasks, typename World, typename Scheduler, typename Receiver>
class _stage_operation;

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
 * Starting the operation hops onto the scheduler once, unless it is a
 * `resident_scheduler`. A system that is not due (`tick_rate`) is not
 * dispatched, and a stage none of whose systems is due completes right away.
 * Otherwise the operation completes on the thread that finishes the last
 * system: with `set_value()`, with
 * `set_error(std::exception_ptr)` carrying the first exception thrown by a
 * system (the systems depending on it are skipped, the others still run),
 * or with `set_stopped()` if a stop was requested before any system ran.
 * Once the systems are running, the stage is not interrupted.
 *
 * The operation state holds everything, so running a stage does not
 * allocate.
 */
template <typename Tasks, typename World, typename Scheduler>
class stage_sender {
    using _signatures = execution::completion_signatures<
        execution::set_value_t(), execution::set_error_t(std::exception_ptr),
        execution::set_stopped_t()>;

public:
    using sender_concept = execution::sender_tag;

    using buffers_t = Tasks::template buffers_t<World>;

    stage_sender(
        Tasks& tasks, World& world, buffers_t buffers, Scheduler scheduler,
        _time_point_t time) noexcept
        : tasks_(&tasks), world_(&world), buffers_(buffers),
          scheduler_(std::move(scheduler)), time_(time) {}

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
        return _stage_operation<Tasks, World, Scheduler, Receiver>{
            *tasks_,  *world_,
            buffers_, std::move(scheduler_),
            time_,    std::move(receiver)
        };
    }

private:
    Tasks* tasks_;
    World* world_;
    buffers_t buffers_;
    Scheduler scheduler_;
    _time_point_t time_;
};

template <typename Tasks, typename World, typename Scheduler, typename Receiver>
class _stage_operation {
    using plan = Tasks::plan;

    static constexpr std::size_t count = plan::count;
    static constexpr auto npos         = plan::npos;

    // Low 16 bits: unfinished predecessors. High bits: how many of them
    // failed or were skipped; a system with any is skipped too.
    static constexpr std::uint32_t pending_mask = 0xFFFF;
    static constexpr std::uint32_t poisoned     = pending_mask + 1;

    // Runs system I, unless it is skipped; what happens before it (applying
    // command lists, see `stage_tasks::before`) happens either way.
    using buffers_t = Tasks::template buffers_t<World>;
    // The result tells whether the system cancelled the ones depending on it.
    using invoker_t = bool (*)(Tasks&, World&, buffers_t&, _time_point_t, bool);
    using due_t     = bool (*)(const Tasks&, _time_point_t) noexcept;
    static constexpr auto invokers = []<std::size_t... Is>(
                                         std::index_sequence<Is...>) {
        return std::array<invoker_t, count>{ +[](Tasks& tasks, World& world,
                                                 buffers_t& buffers,
                                                 _time_point_t time,
                                                 bool skip) -> bool {
            Tasks::template before<Is>(world, buffers);
            if (skip) {
                return false;
            }
            const bool cancel = tasks.template invoke<Is>(world, buffers, time);
            Tasks::template after<Is>(world);
            return cancel;
        }... };
    }(std::make_index_sequence<count>());

    static constexpr auto dues =
        []<std::size_t... Is>(std::index_sequence<Is...>) {
            return std::array<due_t, count>{ +[](const Tasks& tasks,
                                                 _time_point_t time) noexcept {
                return tasks.template due<Is>(time);
            }... };
        }(std::make_index_sequence<count>());

    static constexpr bool resident = _is_resident<Scheduler>;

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
    using _node_op_t  = decltype(execution::connect(
        std::declval<_schedule_t>(), std::declval<_node_receiver>()));

    struct _no_start_op {};
    using _start_storage_t =
        std::conditional_t<resident, _no_start_op, _op_storage<_start_op_t>>;

public:
    using operation_state_concept = execution::operation_state_tag;

    _stage_operation(
        Tasks& tasks, World& world, buffers_t buffers, Scheduler&& scheduler,
        _time_point_t time, Receiver&& receiver)
        : tasks_(&tasks), world_(&world), scheduler_(std::move(scheduler)),
          time_(time), receiver_(std::move(receiver)), buffers_(buffers) {
        for (std::size_t task = 0; task < count; ++task) {
            pending_[task].store(plan::preds[task], std::memory_order_relaxed);
        }
        remaining_.store(count, std::memory_order_relaxed);
    }

    _stage_operation(const _stage_operation&)            = delete;
    _stage_operation& operator=(const _stage_operation&) = delete;

    ~_stage_operation() {
        if constexpr (!resident) {
            if (start_live_) {
                start_op_.value.~_start_op_t();
            }
        }
        for (std::size_t slot = 0; slot < plan::slot_count; ++slot) {
            if (live_[slot]) {
                slots_[slot].value.~_node_op_t();
            }
        }
    }

    void start() & noexcept {
        if (execution::get_stop_token(execution::get_env(receiver_))
                .stop_requested()) {
            execution::set_stopped(std::move(receiver_));
            return;
        }
        if constexpr (plan::all_throttled) {
            if (!tasks_->any_due(time_)) {
                execution::set_value(std::move(receiver_));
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

    template <typename Error>
    static std::exception_ptr _as_exception_ptr(Error&& error) noexcept {
        if constexpr (
            std::same_as<std::remove_cvref_t<Error>, std::exception_ptr>) {
            return std::forward<Error>(error);
        } else {
            return std::make_exception_ptr(std::forward<Error>(error));
        }
    }

    void _record(std::exception_ptr error) noexcept {
        if (!failed_.exchange(true, std::memory_order_acq_rel)) {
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
        if constexpr (count == 0) {
            _complete();
        } else {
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
            ::new (static_cast<void*>(std::addressof(slots_[slot].value)))
                _node_op_t(
                    execution::connect(
                        execution::schedule(scheduler_),
                        _node_receiver{ this, node, skip }));
        }
        ATOM_CATCH(...) {
            _record(std::current_exception());
            _run(node, true);
            return;
        }
        live_[slot] = true;
        execution::start(slots_[slot].value);
    }

    // Runs `node`, then keeps running the inline tail it makes ready.
    void _run(std::uint16_t node, bool skip) noexcept {
        for (;;) {
            bool cancelled = false;
            ATOM_TRY {
                cancelled =
                    invokers[node](*tasks_, *world_, buffers_, time_, skip);
            }
            ATOM_CATCH(...) {
                _record(std::current_exception());
                skip = true;
            }
            // A system that asked to stop cancels the ones depending on it
            // like a failure does, but no error is recorded.
            const std::uint32_t delta = (skip || cancelled)
                                            ? poisoned - 1
                                            : static_cast<std::uint32_t>(-1);
            std::uint16_t tail        = npos;
            bool tail_skip            = false;
            for (auto edge = plan::succ_offsets[node];
                 edge != plan::succ_offsets[node + 1]; ++edge) {
                const auto succ = plan::succs[edge];
                const auto prev =
                    pending_[succ].fetch_add(delta, std::memory_order_acq_rel);
                if ((prev & pending_mask) == 1) {
                    const bool succ_skip =
                        ((prev + delta) & ~pending_mask) != 0;
                    if (!plan::individual[succ] && tail == npos) {
                        tail      = succ;
                        tail_skip = succ_skip;
                    } else {
                        _dispatch(succ, succ_skip);
                    }
                }
            }
            // With a tail left, `node` cannot be the last one to finish.
            if (remaining_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                _complete();
                return;
            }
            if (tail == npos) {
                return;
            }
            node = tail;
            skip = tail_skip;
        }
    }

    void _complete() noexcept {
        ATOM_TRY { Tasks::finish(*world_, buffers_); }
        ATOM_CATCH(...) { _record(std::current_exception()); }
        if (failed_.load(std::memory_order_acquire)) {
            execution::set_error(std::move(receiver_), std::move(error_));
        } else {
            execution::set_value(std::move(receiver_));
        }
    }

    Tasks* tasks_;
    World* world_;
    ATOM_NO_UNIQUE_ADDR Scheduler scheduler_;
    _time_point_t time_;
    ATOM_NO_UNIQUE_ADDR Receiver receiver_;
    std::array<std::atomic<std::uint32_t>, count> pending_;
    std::atomic<std::size_t> remaining_;
    std::atomic<bool> failed_{ false };
    std::exception_ptr error_;
    buffers_t buffers_{};
    bool start_live_ = false;
    ATOM_NO_UNIQUE_ADDR _start_storage_t start_op_;
    std::array<bool, plan::slot_count> live_{};
    std::array<_op_storage<_node_op_t>, plan::slot_count> slots_;
};

} // namespace internal
} // namespace neutron
