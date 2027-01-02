#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/algorithm/branchless_lower_bound.hpp"
    #include "neutecs/detail/algorithm/inplace_merge.hpp"
#endif

// IWYU pragma: end_exports
