#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <coroutine>
    #include <exception>
    #include <memory>
    #include <new>
    #include <stdexcept>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/runtime/stage_sender.hpp"

#if ATOM_EXECUTION_HAS_TASK
namespace neutron::internal {

/**
 * @brief Completes on `Scheduler`, or on `Fallback` if the scheduler
 * completed inline; an error or a stop of either completes with
 * an exception.
 *
 * Resume directly on the completing thread, even if `start` has not yet
 * returned. A generic sender awaiter may resume on the caller instead.
 * Only completion on the same stack needs the fallback to bound recursion.
 */
template <typename Scheduler, typename Fallback>
class _frame_hop {
    class _awaiter {
        inline static thread_local _awaiter* starting_ = nullptr;

        // Completes the frame loop, unless the hop (`OfFallback` false)
        // completed inline.
        template <bool OfFallback>
        struct _receiver {
            using receiver_concept = execution::receiver_tag;
            _awaiter* op;

            auto get_env() const noexcept { return execution::env<>{}; }

            void set_value() && noexcept {
                if constexpr (!OfFallback) {
                    if (starting_ == op) {
                        starting_ = nullptr;
                        return;
                    }
                }
                op->continuation_.resume();
            }

            template <typename Error>
            void set_error(Error&& error) && noexcept {
                op->error_ = _as_exception_ptr(std::forward<Error>(error));
                op->continuation_.resume();
            }

            void set_stopped() && noexcept {
                std::move(*this).set_error(
                    std::runtime_error(
                        "a frame loop was cancelled by its scheduler"));
            }
        };

        using _hop_op_t      = decltype(execution::connect(
            execution::schedule(std::declval<Scheduler&>()),
            std::declval<_receiver<false>>()));
        using _fallback_op_t = decltype(execution::connect(
            execution::schedule(std::declval<Fallback&>()),
            std::declval<_receiver<true>>()));

    public:
        _awaiter(Scheduler scheduler, Fallback fallback)
            : hop_(
                  execution::connect(
                      execution::schedule(scheduler),
                      _receiver<false>{ this })),
              fallback_(std::move(fallback)) {}

        _awaiter(const _awaiter&)            = delete;
        _awaiter& operator=(const _awaiter&) = delete;

        ~_awaiter() {
            if (fallback_live_) {
                fallback_op_.value.~_fallback_op_t();
            }
        }

        static constexpr bool await_ready() noexcept { return false; }

        void await_suspend(std::coroutine_handle<> continuation) {
            continuation_  = continuation;
            auto* previous = std::exchange(starting_, this);
            execution::start(hop_);
            if (std::exchange(starting_, previous) != nullptr) {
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

        void await_resume() {
            if (error_) {
                std::rethrow_exception(error_);
            }
        }

    private:
        std::coroutine_handle<> continuation_;
        std::exception_ptr error_;
        _hop_op_t hop_;
        Fallback fallback_;
        bool fallback_live_ = false;
        _op_storage<_fallback_op_t> fallback_op_;
    };

public:
    using sender_concept = execution::sender_tag;

    _frame_hop(Scheduler scheduler, Fallback fallback) noexcept
        : scheduler_(std::move(scheduler)), fallback_(std::move(fallback)) {}

    template <typename Promise>
    auto as_awaitable(Promise&) && {
        return _awaiter{ std::move(scheduler_), std::move(fallback_) };
    }

private:
    Scheduler scheduler_;
    Fallback fallback_;
};

} // namespace neutron::internal
#endif
