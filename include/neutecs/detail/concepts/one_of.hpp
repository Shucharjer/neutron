// IWYU pragma: private, include <neutecs/concepts.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename Ty, typename... Args>
concept one_of = (std::same_as<Ty, Args> || ...);
}
