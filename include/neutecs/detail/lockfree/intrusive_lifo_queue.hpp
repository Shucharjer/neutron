// IWYU pragma: private, include <neutecs/lockfree.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <atomic>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
#endif
#include "neutecs/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutecs/detail/parallel/cpu_relax.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <auto Next, std::size_t Stealing = 8>
class intrusive_lifo_queue;

/**
 * @brief An intrusive, multi-producer multi-consumer LIFO queue.
 *
 * Producers push nodes onto the back (LIFO top) via @c push_back(). Consumers
 * pop the most recent node via @c pop_back() in O(1), or steal the oldest node
 * via @c pop_front() in amortized O(1) using an internal reversed front stack.
 *
 * Uses the low alignment bit of the atomic top pointer to guard node link
 * traversal, eliminating use-after-free and ABA hazards without external
 * memory reclamation or dynamic allocation.
 *
 * @tparam Node The intrusive node type. Must have alignment of at least 2.
 * @tparam Next Pointer-to-member of the @c std::atomic<Node*> link field.
 * @tparam Stealing Batch hint for work-stealing consumers.
 */
template <typename Node, std::atomic<Node*> Node::* Next, std::size_t Stealing>
class intrusive_lifo_queue<Next, Stealing> {
    static_assert(
        alignof(Node) >= 2,
        "intrusive_lifo_queue requires node alignment of at least 2 bytes");

    static constexpr std::uintptr_t lock_bit = 1;

public:
    static constexpr std::size_t stealing = Stealing;

    intrusive_lifo_queue() noexcept = default;

    intrusive_lifo_queue(const intrusive_lifo_queue&)            = delete;
    intrusive_lifo_queue& operator=(const intrusive_lifo_queue&) = delete;
    intrusive_lifo_queue(intrusive_lifo_queue&&)                 = delete;
    intrusive_lifo_queue& operator=(intrusive_lifo_queue&&)      = delete;
    ~intrusive_lifo_queue() noexcept                             = default;

    /**
     * @brief Checks whether the queue currently appears empty.
     *
     * This is a lock-free snapshot and may race with concurrent operations.
     */
    ATOM_ATTRS(ATOM_NODISCARD) bool empty() const noexcept {
        return (back_.load(std::memory_order_acquire) & ~lock_bit) == 0 &&
               front_.load(std::memory_order_acquire) == nullptr;
    }

    /**
     * @brief Pushes @p node onto the LIFO top of the queue.
     *
     * @param node Non-null pointer to an unlinked node.
     * @return @c true if the queue was empty prior to this push.
     */
    auto push_back(Node* node) noexcept -> bool {
        ATOM_ASSERT(node != nullptr);
        const auto addr = reinterpret_cast<std::uintptr_t>(node);
        ATOM_ASSERT((addr & lock_bit) == 0);

        std::uintptr_t top = back_.load(std::memory_order_relaxed);
        for (;;) {
            if ((top & lock_bit) != 0) {
                cpu_relax();
                top = back_.load(std::memory_order_relaxed);
                continue;
            }
            (node->*Next).store(_to_ptr(top), std::memory_order_relaxed);
            if (back_.compare_exchange_weak(
                    top, addr, std::memory_order_release,
                    std::memory_order_relaxed)) {
                return top == 0 &&
                       front_.load(std::memory_order_relaxed) == nullptr;
            }
        }
    }

    /**
     * @brief Pops the most recently pushed node (LIFO order).
     *
     * @return Pointer to the popped node, or @c nullptr if the queue is empty.
     */
    auto pop_back() noexcept -> Node* {
        std::uintptr_t top = back_.load(std::memory_order_acquire);
        if (top == 0 && front_.load(std::memory_order_acquire) == nullptr) {
            return nullptr;
        }

        top = _lock_back(top);
        if (top != 0) {
            auto* node = _to_ptr(top);
            Node* next = (node->*Next).load(std::memory_order_relaxed);
            _unlock_back(next);
            (node->*Next).store(nullptr, std::memory_order_relaxed);
            return node;
        }

        Node* front = front_.load(std::memory_order_relaxed);
        if (front == nullptr) {
            _unlock_back(nullptr);
            return nullptr;
        }

        Node* reversed = _reverse_list(front);
        front_.store(nullptr, std::memory_order_relaxed);
        Node* next = (reversed->*Next).load(std::memory_order_relaxed);
        _unlock_back(next);
        (reversed->*Next).store(nullptr, std::memory_order_relaxed);
        return reversed;
    }

    /**
     * @brief Pops the oldest node (FIFO steal order).
     *
     * @return Pointer to the popped node, or @c nullptr if the queue is empty.
     */
    auto pop_front() noexcept -> Node* {
        if (front_.load(std::memory_order_acquire) == nullptr &&
            back_.load(std::memory_order_acquire) == 0) {
            return nullptr;
        }

        const std::uintptr_t top =
            _lock_back(back_.load(std::memory_order_acquire));

        Node* front = front_.load(std::memory_order_relaxed);
        if (front != nullptr) {
            Node* next = (front->*Next).load(std::memory_order_relaxed);
            front_.store(next, std::memory_order_relaxed);
            _unlock_back(_to_ptr(top));
            (front->*Next).store(nullptr, std::memory_order_relaxed);
            return front;
        }

        if (top == 0) {
            _unlock_back(nullptr);
            return nullptr;
        }

        Node* reversed = _reverse_list(_to_ptr(top));
        Node* next     = (reversed->*Next).load(std::memory_order_relaxed);
        front_.store(next, std::memory_order_relaxed);
        _unlock_back(nullptr);
        (reversed->*Next).store(nullptr, std::memory_order_relaxed);
        return reversed;
    }

private:
    static auto _to_ptr(std::uintptr_t addr) noexcept -> Node* {
        // NOLINTNEXTLINE(performance-no-int-to-ptr)
        return reinterpret_cast<Node*>(addr);
    }

    auto _lock_back(std::uintptr_t top) noexcept -> std::uintptr_t {
        for (;;) {
            if ((top & lock_bit) != 0) {
                cpu_relax();
                top = back_.load(std::memory_order_acquire);
                continue;
            }
            if (back_.compare_exchange_weak(
                    top, top | lock_bit, std::memory_order_acquire,
                    std::memory_order_acquire)) {
                return top;
            }
        }
    }

    void _unlock_back(Node* next) noexcept {
        back_.store(
            reinterpret_cast<std::uintptr_t>(next), std::memory_order_release);
    }

    static auto _reverse_list(Node* head) noexcept -> Node* {
        Node* prev = nullptr;
        while (head != nullptr) {
            Node* next = (head->*Next).load(std::memory_order_relaxed);
            (head->*Next).store(prev, std::memory_order_relaxed);
            prev = head;
            head = next;
        }
        return prev;
    }

    alignas(hdi_size) std::atomic<std::uintptr_t> back_{ 0 };
    alignas(hdi_size) std::atomic<Node*> front_{ nullptr };
};

} // namespace neutecs
