#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/ecs/compile-time/descriptions/add_systems/add_systems.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/add_systems/graph_builder.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/add_systems/requirement.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/add_systems/requires.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/add_systems/system_graph.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/add_systems/system_spec.hpp"
#endif

// IWYU pragma: end_exports
