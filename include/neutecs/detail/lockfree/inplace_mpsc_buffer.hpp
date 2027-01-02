#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <atomic>
    #include <cstddef>
#endif
#include "neutecs/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutecs/detail/parallel/cpu_relax.hpp"

namespace neutecs {

template <typename T, std::size_t Size>
class inplace_mpsc_buffer {
public:
    static constexpr std::size_t align = (std::max)(alignof(T), hdi_size);

    // NOLINTNEXTLINE
    class alignas(align) node_t {
    public:
        template <typename... Args>
        T* construct(Args&&... args) noexcept(
            std::is_nothrow_constructible_v<T, Args...>) {
            return ::new (bytes_) T(std::forward<Args>(args)...);
        }

        T* element() noexcept { return reinterpret_cast<T*>(bytes_); }
        const T* element() const noexcept {
            return reinterpret_cast<const T*>(bytes_);
        }

        void mark_ready(bool flag) noexcept {
            ready_.store(flag, std::memory_order_release);
        }

        ATOM_ATTRS(ATOM_NODISCARD) bool is_ready() noexcept {
            return ready_.load(std::memory_order_acquire);
        }

        void destroy() noexcept { std::destroy_at(element()); }

    private:
        std::atomic_bool ready_;
        std::byte bytes_[sizeof(T)]; // NOLINT
    };

    ATOM_ATTRS(ATOM_NODISCARD) node_t* allocate() noexcept {
        auto w = write_.fetch_add(1, std::memory_order_acq_rel);
        auto r = read_cache_.load(std::memory_order_acquire);
        if (w - r >= Size) [[unlikely]] {
            r = read_.load(std::memory_order_acquire);
            if (w - r >= Size) [[unlikely]] {
                _wait(w);
            }
        }
        return nodes_ + w;
    }

    friend class consume_proxy;
    class consume_proxy {
    public:
        node_t* peek(inplace_mpsc_buffer& buffer) noexcept {
            if ((buffer.nodes_ + pos_)->is_ready()) {
                return std::addressof(buffer.nodes_[pos_]);
            }
            return nullptr;
        }

        void next(inplace_mpsc_buffer& buffer) noexcept {
            buffer.nodes_[pos_].destroy();
            buffer.nodes_[pos_++].mark_ready(false);
            buffer.read_.store(pos_, std::memory_order_release);
        }

    private:
        std::uint_fast64_t pos_;
    };

private:
    ATOM_ATTRS(ATOM_NOINLINE) void _wait(std::uint_fast64_t w) const noexcept {
        cpu_relax();
        auto r = read_.load(std::memory_order_acquire);
        while (w - r >= Size) {
            cpu_relax();
            r = read_.load(std::memory_order_acquire);
        }
        read_cache_.store(r, std::memory_order_release);
    }

    alignas(hdi_size) std::atomic_uint_fast64_t read_;
    alignas(hdi_size) std::atomic_uint_fast64_t write_;
    mutable std::atomic_uint_fast64_t read_cache_;
    node_t nodes_[Size]; // NOLINT
};

} // namespace neutecs
