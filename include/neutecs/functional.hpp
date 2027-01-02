#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/functional/delegate.hpp"
    #include "neutecs/detail/functional/dispatcher.hpp"
    #include "neutecs/detail/functional/sink.hpp"
#endif

// IWYU pragma: end_exports
