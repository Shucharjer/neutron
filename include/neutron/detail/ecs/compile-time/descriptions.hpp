#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutron/macros.hpp"
#else
    #include "neutron/detail/ecs/compile-time/descriptions/add_systems.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/enable_features.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/execute.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/set_identifier.hpp"
#endif

// IWYU pragma: end_exports
