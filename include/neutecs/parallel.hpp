#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/parallel/cpu_relax.hpp"
    #include "neutecs/detail/parallel/spin_mutex.hpp"
    #include "neutecs/detail/parallel/spinlock.hpp"
#endif

// IWYU pragma: end_exports
