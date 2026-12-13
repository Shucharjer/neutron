#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
#endif
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename T>
inline constexpr bool as_system_requirement = false;

template <typename T>
concept system_requirement = as_system_requirement<T>;

} // namespace neutron
