#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
#endif
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <std::size_t I>
struct group_t {
    static constexpr std::size_t id = I;
};
ATOM_EXPORT template <std::size_t I>
inline constexpr group_t<I> group;

} // namespace neutron
