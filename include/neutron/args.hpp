#pragma once

// IWYU pragma: begin_exports
#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutron/macros.hpp"
#else
    #include "neutron/detail/args/arg.hpp"
    #include "neutron/detail/args/options.hpp"
#endif
// IWYU pragma: end_exports
