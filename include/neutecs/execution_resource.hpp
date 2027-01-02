#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/execution_resource/affinity_thread.hpp"
    #include "neutecs/detail/execution_resource/normthread.hpp"
#endif

// IWYU pragma: end_exports
