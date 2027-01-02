#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/concepts/allocator.hpp"
    #include "neutecs/detail/concepts/awaitable.hpp"
    #include "neutecs/detail/concepts/deduped.hpp"
    #include "neutecs/detail/concepts/excluding.hpp"
    #include "neutecs/detail/concepts/fixed_array.hpp"
    #include "neutecs/detail/concepts/instance_of.hpp"
    #include "neutecs/detail/concepts/list_like.hpp"
    #include "neutecs/detail/concepts/map_like.hpp"
    #include "neutecs/detail/concepts/movable_value.hpp"
    #include "neutecs/detail/concepts/nonempty.hpp"
    #include "neutecs/detail/concepts/nothrow_conditional_movable.hpp"
    #include "neutecs/detail/concepts/one_of.hpp"
    #include "neutecs/detail/concepts/pair.hpp"
    #include "neutecs/detail/concepts/same.hpp"
    #include "neutecs/detail/concepts/tag_invoke.hpp"
    #include "neutecs/detail/concepts/tagged.hpp"
    #include "neutecs/detail/concepts/trivially_relocatible.hpp"
    #include "neutecs/detail/concepts/tuple_like.hpp"
    #include "neutecs/detail/concepts/value.hpp"
#endif

// IWYU pragma: end_exports
