#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <chrono>
    #include <condition_variable>
    #include <mutex>
    #include <optional>
    #include <thread>
    #include <utility>
#endif
#include "neutron/detail/execution/core.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron::internal {

/**
 * @brief A minimal timer: one thread that completes sleeps at their
 * deadlines.
 *
 * `sleep_until(deadline, token)` completes with `set_value()` on the timer
 * thread once the deadline passes, or soon after a stop is requested on the
 * token; inline in `start` if either already happened. It never completes
 * with `set_stopped()`: a waiting frame loop wakes up and decides itself.
 *
 * The sleeps form an intrusive list sorted by deadline: starting one does
 * not allocate, and the thread only wakes up for the earliest deadline. The
 * thread starts with the timer; every sleep must have completed before the
 * timer is destroyed.
 */
class timer_context {
public:
    using clock      = std::chrono::steady_clock;
    using time_point = clock::time_point;

private:
    struct _op_base {
        time_point deadline;
        void (*complete)(_op_base*) noexcept;
        // Guarded by the mutex.
        _op_base* next = nullptr;
        bool queued    = false;
        bool cancelled = false;
    };

    template <typename Receiver, bool Defer>
    class _operation : _op_base {
        struct _on_stop {
            _operation* op;
            void operator()() const noexcept { op->timer_->_cancel(op); }
        };

    public:
        using operation_state_concept = execution::operation_state_tag;

        _operation(
            timer_context* timer, time_point deadline,
            execution::inplace_stop_token token, Receiver receiver)
            : _op_base{ deadline, &_complete }, timer_(timer), token_(token),
              receiver_(std::move(receiver)) {}

        _operation(const _operation&)            = delete;
        _operation& operator=(const _operation&) = delete;

        void start() & noexcept {
            // The callback only flags the operation, so it may run inline
            // here; the timer thread or this function then completes it.
            callback_.emplace(token_, _on_stop{ this });
            if (!timer_->_push(this, Defer)) {
                _complete(this);
            }
        }

    private:
        static void _complete(_op_base* base) noexcept {
            auto* self = static_cast<_operation*>(base);
            self->callback_.reset();
            execution::set_value(std::move(self->receiver_));
        }

        timer_context* timer_;
        execution::inplace_stop_token token_;
        ATOM_NO_UNIQUE_ADDR Receiver receiver_;
        std::optional<execution::inplace_stop_callback<_on_stop>> callback_;
    };

    template <bool Defer>
    class _sender {
    public:
        using sender_concept = execution::sender_tag;
        using _signatures =
            execution::completion_signatures<execution::set_value_t()>;

        template <typename Env>
        auto get_completion_signatures(Env&&) const noexcept -> _signatures {
            return {};
        }

        template <typename Self, typename... Env>
        static consteval auto get_completion_signatures() noexcept
            -> _signatures {
            return {};
        }

        _sender(
            timer_context* timer, time_point deadline,
            execution::inplace_stop_token token) noexcept
            : timer_(timer), deadline_(deadline), token_(token) {}

        template <execution::receiver Receiver>
        auto connect(Receiver receiver) && {
            return _operation<Receiver, Defer>{ timer_, deadline_, token_,
                                                std::move(receiver) };
        }

    private:
        timer_context* timer_;
        time_point deadline_;
        execution::inplace_stop_token token_;
    };

public:
    timer_context()
        : thread_([this] {
              _run();
          }) {}

    timer_context(const timer_context&)            = delete;
    timer_context& operator=(const timer_context&) = delete;

    ~timer_context() {
        {
            std::scoped_lock guard{ mutex_ };
            stopping_ = true;
        }
        cv_.notify_one();
        thread_.join();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto sleep_until(
        time_point deadline, execution::inplace_stop_token token) noexcept
        -> _sender<false> {
        return _sender<false>{ this, deadline, token };
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto dispatch_at(
        time_point deadline, execution::inplace_stop_token token) noexcept
        -> _sender<true> {
        return _sender<true>{ this, deadline, token };
    }

private:
    // Returns false if the operation must complete right away.
    bool _push(_op_base* op, bool defer) noexcept {
        bool earliest = false;
        {
            std::scoped_lock guard{ mutex_ };
            if (op->cancelled || (!defer && op->deadline <= clock::now())) {
                return false;
            }
            auto** link = &pending_;
            while (*link != nullptr && (*link)->deadline <= op->deadline) {
                link = &(*link)->next;
            }
            op->next   = *link;
            *link      = op;
            op->queued = true;
            earliest   = pending_ == op;
        }
        // Otherwise the thread already waits for an earlier deadline.
        if (earliest) {
            cv_.notify_one();
        }
        return true;
    }

    void _cancel(_op_base* op) noexcept {
        {
            std::scoped_lock guard{ mutex_ };
            op->cancelled = true;
            // Not pushed yet (`_push` sees the flag), or already taken.
            if (!op->queued) {
                return;
            }
            auto** link = &pending_;
            while (*link != op) {
                link = &(*link)->next;
            }
            *link      = op->next;
            op->next   = cancelled_;
            cancelled_ = op;
        }
        cv_.notify_one();
    }

    void _run() noexcept {
        std::unique_lock lock{ mutex_ };
        for (;;) {
            // The cancelled ones, then the expired ones by deadline.
            _op_base* ready = std::exchange(cancelled_, nullptr);
            auto** tail     = &ready;
            while (*tail != nullptr) {
                tail = &(*tail)->next;
            }
            const auto now = clock::now();
            while (pending_ != nullptr && pending_->deadline <= now) {
                *tail    = pending_;
                tail     = &pending_->next;
                pending_ = pending_->next;
            }
            *tail = nullptr;

            if (ready != nullptr) {
                for (auto* op = ready; op != nullptr; op = op->next) {
                    op->queued = false;
                }
                lock.unlock();
                while (ready != nullptr) {
                    // Completing may destroy the operation.
                    auto* op = std::exchange(ready, ready->next);
                    op->complete(op);
                }
                lock.lock();
                continue;
            }
            if (stopping_) {
                return;
            }
            if (pending_ == nullptr) {
                cv_.wait(lock);
            } else {
                cv_.wait_until(lock, pending_->deadline);
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    _op_base* pending_   = nullptr; ///< Ascending deadlines.
    _op_base* cancelled_ = nullptr;
    bool stopping_       = false;
    std::thread thread_; ///< Last: it starts once the rest is initialized.
};

} // namespace neutron::internal
