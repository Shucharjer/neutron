#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/ecs/compile-time/descriptions/execute/execute.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/execute/group.hpp"
#endif

// IWYU pragma: end_exports
