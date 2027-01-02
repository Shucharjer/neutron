// IWYU pragma: private, include <neutecs/reflection.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstdint>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT using hash_t      = std::uint32_t;
ATOM_EXPORT using long_hash_t = std::uint64_t;

} // namespace neutecs
