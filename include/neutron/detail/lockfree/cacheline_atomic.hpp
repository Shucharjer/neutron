#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <atomic>
#endif
#include "neutron/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutron/detail/memory/align.hpp"

namespace neutron {

ATOM_EXPORT template <typename T, std::size_t N = 0, typename Cache = T>
struct alignas(hdi_size) cacheline_atomic : public std::atomic<T> {
    mutable Cache cache[N]; // NOLINT

private:
    static constexpr std::size_t used_size =
        sizeof(std::atomic<T>) + (sizeof(Cache) * N);

    // NOLINTNEXTLINE
    std::byte _[align_up(used_size, hdi_size) - used_size];
};

} // namespace neutron
