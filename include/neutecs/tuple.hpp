#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/tuple/first.hpp"
    #include "neutecs/detail/tuple/last.hpp"
    #include "neutecs/detail/tuple/rmcvref_first.hpp"
    #include "neutecs/detail/tuple/rmcvref_last.hpp"
    #include "neutecs/detail/tuple/shared_tuple.hpp"
#endif

// IWYU pragma: end_exports
