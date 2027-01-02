// IWYU pragma: private, include <neutecs/utility.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename Ty, typename... Args>
consteval auto make_array(Args&&... args) {
    return std::array<Ty, sizeof...(Args)>{ Ty{ std::forward<Args>(args) }... };
}

} // namespace neutecs

ATOM_EXPORT using neutecs::make_array;
