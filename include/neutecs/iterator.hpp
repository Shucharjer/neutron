#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/iterator/concepts.hpp"
    #include "neutecs/detail/iterator/iter_wrapper.hpp"
    #include "neutecs/detail/iterator/phony_input_iterator.hpp"
#endif

// IWYU pragma: end_exports
