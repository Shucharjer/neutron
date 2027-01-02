// IWYU pragma: private, include <neutecs/concepts.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename T, typename... Others>
concept same = (std::same_as<T, Others> && ...);
}
