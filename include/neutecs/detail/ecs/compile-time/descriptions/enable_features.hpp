#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/ecs/compile-time/descriptions/enable_features/enable_events.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/enable_features/enable_render.hpp"
    #include "neutecs/detail/ecs/compile-time/descriptions/enable_features/enabled_features.hpp"
#endif

// IWYU pragma: end_exports
