#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/ecs/compile-time.hpp"
    #include "neutecs/detail/ecs/concepts.hpp"
    #include "neutecs/detail/ecs/core.hpp"
    #include "neutecs/detail/ecs/fwd.hpp"
    #include "neutecs/detail/ecs/params.hpp"
    #include "neutecs/detail/ecs/runtime.hpp"
    #include "neutecs/detail/ecs/utility.hpp"
#endif

// IWYU pragma: end_exports
