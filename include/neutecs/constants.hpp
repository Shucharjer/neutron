#pragma once

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else

    #include "neutecs/detail/utility/macros.hpp"

namespace neutecs::constants {

namespace integral {} // namespace integral

namespace floating {

ATOM_EXPORT inline constexpr auto _1_2   = 0.5F;
ATOM_EXPORT inline constexpr auto _1_2_d = 0.5;

} // namespace floating

} // namespace neutecs::constants

#endif
