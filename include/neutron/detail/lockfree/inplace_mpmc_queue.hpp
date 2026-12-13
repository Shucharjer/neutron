#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <atomic>
    #include <bit>
    #include <concepts>
    #include <cstddef>
    #include <limits>
    #include <memory>
    #include <thread>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutron/detail/utility/completion_guard.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @brief A bounded multi-producer, multi-consumer queue with inline storage.
 *
 * All Size slots are usable. Values need not be default-constructible or
 * movable to be constructed and discarded in place. Construction and
 * destruction of the queue require exclusive access.
 *
 * Slot ownership uses atomic counters without a mutex. A suspended owner can
 * delay other operations, so the queue does not guarantee lock-free progress.
 * The try operations may fail while the next slot is owned by another thread,
 * even if a later slot is ready. Counters must not lap a suspended operation.
 *
 * @tparam Size A power-of-two capacity of at least two.
 */
ATOM_EXPORT template <typename T, std::size_t Size>
requires(
    Size >= 2 && std::has_single_bit(Size) &&
    Size <= std::numeric_limits<std::size_t>::max() / 2 &&
    std::is_nothrow_destructible_v<T>)
class inplace_mpmc_queue {
    static constexpr std::size_t mask = Size - 1;

    /// @brief Publication state and uninitialized storage for one element.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    struct alignas(hdi_size) alignas(T) _slot {
        std::atomic<std::size_t> sequence{ 0 };
        std::atomic<bool> engaged{ false };
        alignas(T) std::array<std::byte, sizeof(T)> bytes;

        T* address() noexcept { return reinterpret_cast<T*>(bytes.data()); }
        T* value() noexcept { return std::launder(address()); }
    };

public:
    using value_type = T;
    using size_type  = std::size_t;

    inplace_mpmc_queue() noexcept {
        for (size_type index = 0; index != Size; ++index) {
            slots_.data()[index].sequence.store(
                index, std::memory_order_relaxed);
        }
    }

    inplace_mpmc_queue(const inplace_mpmc_queue&)            = delete;
    inplace_mpmc_queue& operator=(const inplace_mpmc_queue&) = delete;
    inplace_mpmc_queue(inplace_mpmc_queue&&)                 = delete;
    inplace_mpmc_queue& operator=(inplace_mpmc_queue&&)      = delete;

    ~inplace_mpmc_queue() noexcept {
        while (try_pop()) {}
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    static constexpr size_type capacity() noexcept { return Size; }

    /**
     * @brief Reports whether the next value is unavailable, skipping cancelled
     * constructions. This is only a snapshot and does not reserve a value.
     */
    ATOM_ATTRS(ATOM_NODISCARD) bool empty() const noexcept {
        auto position = dequeue_pos_.load(std::memory_order_relaxed);
        for (size_type count = 0; count != Size; ++count, ++position) {
            const auto& slot = slots_.data()[position & mask];
            if (slot.sequence.load(std::memory_order_acquire) != position + 1) {
                return true;
            }
            if (slot.engaged.load(std::memory_order_relaxed)) {
                return false;
            }
        }
        return true;
    }

    /**
     * @brief Tries to construct a value in a free slot without waiting for it.
     *
     * A false result leaves the arguments untouched. A throwing constructor
     * cancels its reservation; consumers skip it without accessing a value.
     */
    template <typename... Args>
    requires std::constructible_from<T, Args...>
    ATOM_ATTRS(ATOM_NODISCARD)
    bool try_push(Args&&... args) noexcept(
        std::is_nothrow_constructible_v<T, Args...>) {
        size_type position = 0;
        auto* slot         = _claim(enqueue_pos_, 0, position);
        if (slot == nullptr) {
            if (!_discard_cancelled()) {
                return false;
            }
            slot = _claim(enqueue_pos_, 0, position);
            if (slot == nullptr) {
                return false;
            }
        }
        auto guard =
            make_exception_guard<std::is_nothrow_constructible_v<T, Args...>>(
                [&]() noexcept {
                    slot->engaged.store(false, std::memory_order_relaxed);
                    slot->sequence.store(
                        position + 1, std::memory_order_release);
                    _discard_cancelled();
                });
        std::construct_at(slot->address(), std::forward<Args>(args)...);
        slot->engaged.store(true, std::memory_order_relaxed);
        slot->sequence.store(position + 1, std::memory_order_release);
        guard.dismiss();
        return true;
    }

    /// @brief Waits for a free slot, constructs a value and returns true.
    template <typename... Args>
    requires std::constructible_from<T, Args...>
    bool push(Args&&... args) noexcept(
        std::is_nothrow_constructible_v<T, Args...>) {
        // NOLINTNEXTLINE(bugprone-use-after-move)
        while (!try_push(std::forward<Args>(args)...)) {
            std::this_thread::yield();
        }
        return true;
    }

    /**
     * @brief Tries to move-assign the next value into result and remove it.
     *
     * A false result leaves result untouched. If assignment throws, the
     * claimed value is destroyed and its slot is released.
     */
    ATOM_ATTRS(ATOM_NODISCARD)
    bool try_pop(T& result) noexcept(std::is_nothrow_move_assignable_v<T>)
    requires std::is_move_assignable_v<T>
    {
        return _try_pop(
            [&](T& value) noexcept(std::is_nothrow_move_assignable_v<T>) {
                result = std::move(value);
            });
    }

    /// @brief Tries to destroy the next value without moving it.
    ATOM_ATTRS(ATOM_NODISCARD) bool try_pop() noexcept {
        return _try_pop([](T&) noexcept {
        });
    }

    /// @brief Waits for an available value and destroys it.
    void pop() noexcept {
        while (!try_pop()) {
            std::this_thread::yield();
        }
    }

private:
    _slot* _claim(
        std::atomic<size_type>& cursor, size_type offset,
        size_type& position) noexcept {
        position = cursor.load(std::memory_order_relaxed);
        while (true) {
            auto& slot          = slots_.data()[position & mask];
            const auto sequence = slot.sequence.load(std::memory_order_acquire);
            const auto difference = sequence - (position + offset);
            if (difference == 0) {
                if (cursor.compare_exchange_weak(
                        position, position + 1, std::memory_order_relaxed)) {
                    return &slot;
                }
            } else if (difference > std::numeric_limits<size_type>::max() / 2) {
                return nullptr;
            } else {
                position = cursor.load(std::memory_order_relaxed);
            }
        }
    }

    bool _discard_cancelled() noexcept {
        bool discarded = false;
        auto position  = dequeue_pos_.load(std::memory_order_relaxed);
        while (true) {
            auto& slot = slots_.data()[position & mask];
            if (slot.sequence.load(std::memory_order_acquire) != position + 1 ||
                slot.engaged.load(std::memory_order_relaxed)) {
                return discarded;
            }
            if (dequeue_pos_.compare_exchange_weak(
                    position, position + 1, std::memory_order_relaxed)) {
                slot.sequence.store(position + Size, std::memory_order_release);
                discarded = true;
                ++position;
            }
        }
    }

    template <typename Consumer>
    bool _try_pop(Consumer consume) noexcept(
        std::is_nothrow_invocable_v<Consumer, T&>) {
        while (true) {
            size_type position = 0;
            auto* slot         = _claim(dequeue_pos_, 1, position);
            if (slot == nullptr) {
                return false;
            }
            if (!slot->engaged.load(std::memory_order_relaxed)) {
                slot->sequence.store(
                    position + Size, std::memory_order_release);
                continue;
            }
            auto guard = make_completion_guard([&]() noexcept {
                std::destroy_at(slot->value());
                slot->sequence.store(
                    position + Size, std::memory_order_release);
            });
            consume(*slot->value());
            return true;
        }
    }

    alignas(hdi_size) std::atomic<size_type> enqueue_pos_{ 0 };
    alignas(hdi_size) std::atomic<size_type> dequeue_pos_{ 0 };
    std::array<_slot, Size> slots_;
};

} // namespace neutron
