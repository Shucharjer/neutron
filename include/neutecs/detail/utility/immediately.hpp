// IWYU pragma: private, include <neutecs/utility.hpp>
#pragma once
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT struct immediately_t {};

ATOM_EXPORT constexpr inline immediately_t immediately{};

} // namespace neutecs
