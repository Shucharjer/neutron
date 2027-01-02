#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <type_traits>
#endif
#include "neutecs/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutecs/detail/memory/align.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename T>
struct padded;

template <typename T>
requires std::is_empty_v<T>
struct padded<T> : T {
private:
    std::byte _[hdi_size]; // NOLINT
};

template <typename T>
requires(!std::is_empty_v<T>)
struct padded<T> : T {
private:
    std::byte _[align_up(sizeof(T), hdi_size) - sizeof(T)]; // NOLINT
};

} // namespace neutecs
