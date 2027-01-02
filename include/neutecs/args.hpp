#pragma once

// IWYU pragma: begin_exports
#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/args/arg.hpp"
    #include "neutecs/detail/args/options.hpp"
#endif
// IWYU pragma: end_exports
