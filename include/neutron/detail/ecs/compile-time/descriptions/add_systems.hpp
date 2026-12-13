#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutron/macros.hpp"
#else
    #include "neutron/detail/ecs/compile-time/descriptions/add_systems/add_systems.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/add_systems/graph_builder.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/add_systems/requirement.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/add_systems/requires.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/add_systems/system_graph.hpp"
    #include "neutron/detail/ecs/compile-time/descriptions/add_systems/system_spec.hpp"
#endif

// IWYU pragma: end_exports
