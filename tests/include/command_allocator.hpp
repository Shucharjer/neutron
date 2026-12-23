#pragma once
#ifndef ATOM_USES_MODULES
    #include <atomic>
    #include <cstddef>
    #include <memory>
    #include <new>
#endif

extern "C++" {
namespace neutron_test {

struct command_allocation_state {
    std::atomic<int> blocks{ 0 };
    std::atomic<int> initial{ 0 };
    std::atomic<int> outstanding{ 0 };
    std::atomic<int> fail_after{ -1 };
};

template <typename T>
struct command_allocator {
    using value_type = T;
    command_allocation_state* state{};

    command_allocator() = default;
    explicit command_allocator(command_allocation_state* s) : state(s) {}
    template <typename U>
    command_allocator(const command_allocator<U>& other) noexcept
        : state(other.state) {}

    T* allocate(std::size_t n) {
        if (state && state->fail_after.load() >= 0 &&
            state->fail_after.fetch_sub(1) == 0) {
            throw std::bad_alloc{};
        }
        auto* p = std::allocator<T>{}.allocate(n);
        if (state) {
            ++state->outstanding;
            if (sizeof(T) * n == 4UL * 1024UL * 1024UL) {
                ++state->blocks;
            }
            if (sizeof(T) * n == 1024) {
                ++state->initial;
            }
        }
        return p;
    }
    void deallocate(T* p, std::size_t n) noexcept {
        if (state) {
            --state->outstanding;
        }
        std::allocator<T>{}.deallocate(p, n);
    }
    template <typename U>
    bool operator==(const command_allocator<U>& other) const noexcept {
        return state == other.state;
    }
};
} // namespace neutron_test
}
