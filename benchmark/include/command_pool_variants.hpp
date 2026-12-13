#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <neutron/detail/lockfree/inplace_mpmc_queue.hpp>

namespace command_pool_benchmark {

inline constexpr std::size_t block_size = 4UL * 1024UL * 1024UL;
inline constexpr std::size_t capacity   = 512;

template <bool Padded, bool Split, bool Isolated = true>
class lifo_pool {
    struct empty {};
    struct alignas(Padded ? neutron::hdi_size : alignof(void*)) node {
        [[no_unique_address]] std::conditional_t<Split, empty, std::byte*>
            data{};
        std::atomic<node*> next{ nullptr };
    };
    struct alignas(Isolated ? neutron::hdi_size : alignof(std::uint64_t)) head {
        std::atomic<std::uint64_t> value{ 0 };
    };
    static constexpr std::uint64_t index_mask = 1023;
    static constexpr std::uint64_t version    = 1024;

    std::byte*& _data(node* n) noexcept {
        if constexpr (Split) {
            return data_[n - nodes_.data()];
        } else {
            return n->data;
        }
    }
    node* _decode(std::uint64_t value) noexcept {
        auto index = value & index_mask;
        return index == 0 ? nullptr : &nodes_[index - 1];
    }
    std::uint64_t _encode(node* n) noexcept {
        return n == nullptr ? 0
                            : static_cast<std::uint64_t>(n - nodes_.data()) + 1;
    }
    node* _pop(head& h) noexcept {
        auto old = h.value.load(std::memory_order_acquire);
        while (auto* n = _decode(old)) {
            auto next    = n->next.load(std::memory_order_relaxed);
            auto desired = ((old + version) & ~index_mask) | _encode(next);
            if (h.value.compare_exchange_weak(
                    old, desired, std::memory_order_acquire,
                    std::memory_order_acquire)) {
                return n;
            }
        }
        return nullptr;
    }
    void _push(head& h, node* n) noexcept {
        auto old = h.value.load(std::memory_order_relaxed);
        do {
            n->next.store(_decode(old), std::memory_order_relaxed);
        } while (!h.value.compare_exchange_weak(
            old, ((old + version) & ~index_mask) | _encode(n),
            std::memory_order_release, std::memory_order_relaxed));
    }

public:
    lifo_pool(const lifo_pool&)            = delete;
    lifo_pool& operator=(const lifo_pool&) = delete;
    lifo_pool(lifo_pool&&)                 = delete;
    lifo_pool& operator=(lifo_pool&&)      = delete;
    lifo_pool() {
        for (std::size_t i = 0; i < capacity - 1; ++i) {
            nodes_[i].next.store(&nodes_[i + 1], std::memory_order_relaxed);
        }
        empty_.value.store(1, std::memory_order_relaxed);
    }
    ~lifo_pool() {
        while (auto* n = _pop(full_)) {
            alloc_.deallocate(_data(n), block_size);
        }
    }
    std::byte* acquire() {
        if (auto* n = _pop(full_)) {
            auto* result = _data(n);
            _push(empty_, n);
            return result;
        }
        return alloc_.allocate(block_size);
    }
    void release(std::byte* p) noexcept {
        if (auto* n = _pop(empty_)) {
            _data(n) = p;
            _push(full_, n);
        } else {
            alloc_.deallocate(p, block_size);
        }
    }

private:
    head full_;
    head empty_;
    alignas(neutron::hdi_size) std::array<node, capacity> nodes_{};
    [[no_unique_address]] std::conditional_t<
        Split, std::array<std::byte*, capacity>, empty> data_{};
    std::allocator<std::byte> alloc_;
};

class fifo_pool {
public:
    fifo_pool(const fifo_pool&)            = delete;
    fifo_pool& operator=(const fifo_pool&) = delete;
    fifo_pool(fifo_pool&&)                 = delete;
    fifo_pool& operator=(fifo_pool&&)      = delete;
    fifo_pool()                            = default;
    ~fifo_pool() {
        std::byte* p = nullptr;
        while (free_.try_pop(p)) {
            alloc_.deallocate(p, block_size);
        }
    }
    std::byte* acquire() {
        std::byte* p = nullptr;
        return free_.try_pop(p) ? p : alloc_.allocate(block_size);
    }
    void release(std::byte* p) noexcept {
        if (!free_.try_push(p)) {
            alloc_.deallocate(p, block_size);
        }
    }

private:
    neutron::inplace_mpmc_queue<std::byte*, capacity> free_;
    std::allocator<std::byte> alloc_;
};
} // namespace command_pool_benchmark
