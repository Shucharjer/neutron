// IWYU pragma: private, include <neutecs/utility.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstdint>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

#ifndef UTILS_LONG_ID
ATOM_EXPORT using id_t = std::uint32_t;
#else
ATOM_EXPORT using id_t = std::uint64_t;
#endif

} // namespace neutecs

ATOM_EXPORT using neutecs::id_t;
