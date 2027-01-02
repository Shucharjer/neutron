#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/memory/align.hpp"
    #include "neutecs/detail/memory/allocate_guard.hpp"
    #include "neutecs/detail/memory/freeable_bytes.hpp"
    #include "neutecs/detail/memory/inplace.hpp"
    #include "neutecs/detail/memory/object_pool.hpp"
    #include "neutecs/detail/memory/padded.hpp"
    #include "neutecs/detail/memory/raw_memory.hpp"
    #include "neutecs/detail/memory/rebind_alloc.hpp"
    #include "neutecs/detail/memory/uninitialized_move_if_noexcept.hpp"
    #include "neutecs/detail/memory/unique_storage.hpp"
    #include "neutecs/detail/memory/using_allocator.hpp"
#endif

// IWYU pragma: end_exports
