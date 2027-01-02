#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
    #include <type_traits>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename Ty>
concept movable_value = std::move_constructible<Ty> &&
                        std::constructible_from<std::decay_t<Ty>, Ty>;
}
