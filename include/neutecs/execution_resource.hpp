#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/execution_resource/affinity.hpp"
    #include "neutecs/detail/execution_resource/affinity_thread.hpp"
    #include "neutecs/detail/execution_resource/hybrid_thread_pool.hpp"
    #include "neutecs/detail/execution_resource/normthread.hpp"
    #include "neutecs/detail/execution_resource/task_base.hpp"
#endif

// IWYU pragma: end_exports
