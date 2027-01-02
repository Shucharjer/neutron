#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/ranges/adaptor_closure.hpp"
    #include "neutecs/detail/ranges/closure.hpp"
    #include "neutecs/detail/ranges/concepts.hpp"
    #include "neutecs/detail/ranges/to.hpp"
    #include "neutecs/detail/ranges/views.hpp"
#endif

// IWYU pragma: end_exports
