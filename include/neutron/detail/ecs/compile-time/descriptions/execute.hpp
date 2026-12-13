#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutron/macros.hpp"
#else
    #include "neutron/detail/ecs/compile-time/descriptions/execute/execute.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/execute/group.hpp"
#endif

// IWYU pragma: end_exports
